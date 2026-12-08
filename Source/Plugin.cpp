#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

// ==============================================================================
// Pure C++ 512-Point Radix-2 FFT
// ==============================================================================
struct SimpleFFT512
{
    static constexpr int N = 512;

    static void computeMagnitudes(const float* timeDomain, float* outMagDb)
    {
        std::array<std::complex<float>, N> data;
        for (int i = 0; i < N; ++i)
        {
            const float win = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * i / (N - 1)));
            data[i] = { timeDomain[i] * win, 0.0f };
        }

        for (int i = 1, j = 0; i < N; ++i)
        {
            int bit = N >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(data[i], data[j]);
        }

        for (int len = 2; len <= N; len <<= 1)
        {
            const float ang = -2.0f * juce::MathConstants<float>::pi / len;
            const std::complex<float> wlen(std::cos(ang), std::sin(ang));
            for (int i = 0; i < N; i += len)
            {
                std::complex<float> w(1.0f, 0.0f);
                for (int j = 0; j < len / 2; ++j)
                {
                    auto u = data[i + j];
                    auto v = data[i + j + len / 2] * w;
                    data[i + j] = u + v;
                    data[i + j + len / 2] = u - v;
                    w *= wlen;
                }
            }
        }

        for (int i = 0; i < N / 2; ++i)
        {
            const float mag = std::abs(data[i]) / (N * 0.25f);
            outMagDb[i] = juce::jlimit(-72.0f, 6.0f, 20.0f * std::log10(std::max(1e-6f, mag)));
        }
    }
};

// ==============================================================================
// Pure C++ Biquad Filter
// ==============================================================================
struct BiquadFilter
{
    enum Type { LowCut = 0, LowShelf, Bell, HighShelf, HighCut };

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1[2] = { 0.0, 0.0 };
    double z2[2] = { 0.0, 0.0 };

    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

    void update(int type, double sampleRate, double freq, double q, double gainDb)
    {
        if (sampleRate <= 0.0) return;
        freq = juce::jlimit(20.0, sampleRate * 0.45, freq);
        q = juce::jlimit(0.1, 18.0, q);

        const double w0 = 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
        const double cosW0 = std::cos(w0);
        const double sinW0 = std::sin(w0);
        const double alpha = sinW0 / (2.0 * q);
        const double A = std::pow(10.0, gainDb / 40.0);

        double a0 = 1.0;
        switch (type)
        {
            case LowCut:
                b0 = (1.0 + cosW0) * 0.5; b1 = -(1.0 + cosW0); b2 = (1.0 + cosW0) * 0.5;
                a0 = 1.0 + alpha; a1 = -2.0 * cosW0; a2 = 1.0 - alpha; break;
            case HighCut:
                b0 = (1.0 - cosW0) * 0.5; b1 = 1.0 - cosW0; b2 = (1.0 - cosW0) * 0.5;
                a0 = 1.0 + alpha; a1 = -2.0 * cosW0; a2 = 1.0 - alpha; break;
            case LowShelf:
            {
                const double beta = 2.0 * std::sqrt(A) * alpha;
                b0 = A * ((A + 1.0) - (A - 1.0) * cosW0 + beta);
                b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosW0);
                b2 = A * ((A + 1.0) - (A - 1.0) * cosW0 - beta);
                a0 = (A + 1.0) + (A - 1.0) * cosW0 + beta;
                a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosW0);
                a2 = (A + 1.0) + (A - 1.0) * cosW0 - beta;
                break;
            }
            case HighShelf:
            {
                const double beta = 2.0 * std::sqrt(A) * alpha;
                b0 = A * ((A + 1.0) + (A - 1.0) * cosW0 + beta);
                b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosW0);
                b2 = A * ((A + 1.0) + (A - 1.0) * cosW0 - beta);
                a0 = (A + 1.0) - (A - 1.0) * cosW0 + beta;
                a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosW0);
                a2 = (A + 1.0) - (A - 1.0) * cosW0 - beta;
                break;
            }
            default: // Bell
                b0 = 1.0 + alpha * A; b1 = -2.0 * cosW0; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cosW0; a2 = 1.0 - alpha / A; break;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }

    inline float process(int ch, float in)
    {
        const double x = static_cast<double>(in);
        const double y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return static_cast<float>(y);
    }

    double getMagnitudeDb(double freq, double sampleRate) const
    {
        if (sampleRate <= 0.0) return 0.0;
        const double w = 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
        const double cosW = std::cos(w), cos2W = std::cos(2.0 * w);
        const double num = b0 * b0 + b1 * b1 + b2 * b2 + 2.0 * (b0 * b1 + b1 * b2) * cosW + 2.0 * b0 * b2 * cos2W;
        const double den = 1.0 + a1 * a1 + a2 * a2 + 2.0 * (a1 + a1 * a2) * cosW + 2.0 * a2 * cos2W;
        return 20.0 * std::log10(std::max(1e-6, std::sqrt(std::max(1e-12, num / std::max(1e-12, den)))));
    }
};

// ==============================================================================
// Audio Processor
// ==============================================================================
class PhoneVerbAudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int ShaperPoints = 64;

    PhoneVerbAudioProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts(*this, nullptr, "PARAMS", createParameters())
    {
        scopeL.fill(0.0f);
        scopeR.fill(0.0f);
        loadShaperPreset(0);
    }

    void loadShaperPreset(int mode)
    {
        for (int i = 0; i < ShaperPoints; ++i)
        {
            const float ph = static_cast<float>(i) / static_cast<float>(ShaperPoints - 1);
            float val = 1.0f;
            if (mode == 0) val = std::pow(ph, 0.55f); // Sidechain Pump
            else if (mode == 1) val = (std::fmod(ph * 4.0f, 1.0f) < 0.5f) ? 1.0f : 0.05f; // Trance Gate
            else if (mode == 2) val = (std::fmod(ph * 2.0f, 1.0f) < 0.65f) ? 1.0f : 0.0f; // 1/8 Chop
            else if (mode == 3) val = ph * ph; // Reverse Swell
            else if (mode == 4) val = (std::fmod(ph * 8.0f, 1.0f) < 0.45f) ? 1.0f : 0.08f; // Stutter
            else val = 1.0f; // Flat
            shaperCurve[i].store(val, std::memory_order_relaxed);
        }
    }

    float sampleShaperCurve(float phase) const
    {
        phase = phase - std::floor(phase);
        const float pos = phase * (ShaperPoints - 1);
        const int idx0 = juce::jlimit(0, ShaperPoints - 1, static_cast<int>(pos));
        const int idx1 = std::min(ShaperPoints - 1, idx0 + 1);
        const float frac = pos - idx0;
        const float v0 = shaperCurve[idx0].load(std::memory_order_relaxed);
        const float v1 = shaperCurve[idx1].load(std::memory_order_relaxed);
        return v0 + frac * (v1 - v0);
    }

    void prepareToPlay(double sampleRate, int /*samplesPerBlock*/) override
    {
        currentSampleRate = sampleRate;
        reverb.setSampleRate(sampleRate);
        reverb.reset();

        for (auto& f : eqFilters) f.reset();
        phoneHP.reset(); phoneLP.reset();
        phoneHP.update(BiquadFilter::LowCut, sampleRate, 320.0, 0.8, 0.0);
        phoneLP.update(BiquadFilter::HighCut, sampleRate, 3200.0, 0.8, 0.0);

        const int maxDelay = static_cast<int>(sampleRate * 2.0) + 16;
        delayBuf[0].assign(maxDelay, 0.0f);
        delayBuf[1].assign(maxDelay, 0.0f);
        delayWriteIdx = 0;

        limEnv = 1.0f;
        crushCounter = 0;
        crushHold[0] = crushHold[1] = 0.0f;
        ringPhase1 = ringPhase2 = ringCadence = 0.0;
        shaperPhase = 0.0;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override
    {
        const auto& out = layouts.getMainOutputChannelSet();
        if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
            return false;
        return out == layouts.getMainInputChannelSet();
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const int numCh = std::min(buffer.getNumChannels(), 2);
        const int numSamples = buffer.getNumSamples();

        const bool airplaneBypass = apvts.getRawParameterValue("bypass")->load() > 0.5f;
        const float masterGain = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("master_db")->load());

        if (airplaneBypass)
        {
            pushVisualizers(buffer, numCh, numSamples);
            currentGRDb.store(0.0f);
            return;
        }

        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    if (*b > 20.0) bpm = *b;

        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;
        if (eqOn)
        {
            for (int b = 0; b < 5; ++b)
            {
                const float f = apvts.getRawParameterValue("eq_f" + juce::String(b))->load();
                const float g = apvts.getRawParameterValue("eq_g" + juce::String(b))->load();
                const float q = apvts.getRawParameterValue("eq_q" + juce::String(b))->load();
                const int t = static_cast<int>(apvts.getRawParameterValue("eq_t" + juce::String(b))->load());
                eqFilters[b].update(t, currentSampleRate, f, q, g);
            }
        }

        const bool bitOn = apvts.getRawParameterValue("bit_on")->load() > 0.5f;
        const float bitDepth = apvts.getRawParameterValue("bit_depth")->load();
        const int downsample = std::max(1, static_cast<int>(apvts.getRawParameterValue("bit_rate")->load()));
        const float bitMix = apvts.getRawParameterValue("bit_mix")->load();
        const float levels = std::pow(2.0f, bitDepth) - 1.0f;

        const bool satOn = apvts.getRawParameterValue("sat_on")->load() > 0.5f;
        const float satDrive = apvts.getRawParameterValue("sat_drive")->load();
        const float satMix = apvts.getRawParameterValue("sat_mix")->load();
        const int satMode = static_cast<int>(apvts.getRawParameterValue("sat_mode")->load());

        const bool shpOn = apvts.getRawParameterValue("shp_on")->load() > 0.5f;
        const float shpMix = apvts.getRawParameterValue("shp_mix")->load();
        const int shpRateIdx = static_cast<int>(apvts.getRawParameterValue("shp_rate")->load());
        const double rateMults[4] = { 0.25, 0.5, 1.0, 2.0 };
        const double shaperInc = (bpm / 60.0) * rateMults[juce::jlimit(0, 3, shpRateIdx)] / currentSampleRate;

        const bool delOn = apvts.getRawParameterValue("del_on")->load() > 0.5f;
        const float delMs = apvts.getRawParameterValue("del_time")->load();
        const float delFb = apvts.getRawParameterValue("del_fb")->load();
        const float delMix = apvts.getRawParameterValue("del_mix")->load();
        const bool delPingPong = apvts.getRawParameterValue("del_pp")->load() > 0.5f;
        const int bufLen = static_cast<int>(delayBuf[0].size());
        const int delSamples = juce::jlimit(1, std::max(1, bufLen - 2), static_cast<int>(delMs * 0.001 * currentSampleRate));

        const bool phoneFxOn = apvts.getRawParameterValue("phone_fx")->load() > 0.5f;
        const bool ringOn = ringtonePlaying.load();

        const bool limOn = apvts.getRawParameterValue("lim_on")->load() > 0.5f;
        const float limThresh = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("lim_thresh")->load());
        const float limCeil = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("lim_ceil")->load());
        const float limRelMs = apvts.getRawParameterValue("lim_rel")->load();
        const float relCoeff = std::exp(-1.0f / (0.001f * limRelMs * static_cast<float>(currentSampleRate)));

        for (int i = 0; i < numSamples; ++i)
        {
            float ringSample = 0.0f;
            if (ringOn)
            {
                ringCadence += 1.0 / currentSampleRate;
                if (ringCadence >= 3.0) ringCadence -= 3.0;
                if (ringCadence < 1.0)
                {
                    ringPhase1 += 2.0 * juce::MathConstants<double>::pi * 440.0 / currentSampleRate;
                    ringPhase2 += 2.0 * juce::MathConstants<double>::pi * 480.0 / currentSampleRate;
                    ringSample = static_cast<float>(0.12 * (std::sin(ringPhase1) + std::sin(ringPhase2)));
                }
            }

            shaperPhase += shaperInc;
            if (shaperPhase >= 1.0) shaperPhase -= 1.0;
            const float shpGain = shpOn ? (1.0f - shpMix + shpMix * sampleShaperCurve(static_cast<float>(shaperPhase))) : 1.0f;

            const bool updateCrush = (++crushCounter >= downsample);
            if (updateCrush) crushCounter = 0;

            float inSample[2] = { 0.0f, 0.0f };
            for (int ch = 0; ch < numCh; ++ch)
            {
                float s = buffer.getSample(ch, i) + ringSample;

                if (eqOn)
                    for (int b = 0; b < 5; ++b) s = eqFilters[b].process(ch, s);

                if (bitOn)
                {
                    if (updateCrush) crushHold[ch] = std::round(s * levels) / std::max(1.0f, levels);
                    s = s * (1.0f - bitMix) + crushHold[ch] * bitMix;
                }

                if (satOn)
                {
                    const float dryS = s;
                    float wetS = s * (1.0f + satDrive * 14.0f);
                    if (satMode == 0) wetS = std::tanh(wetS);
                    else if (satMode == 1) wetS = (wetS >= 0.0f) ? std::tanh(wetS * 1.2f) : (wetS / (1.0f + std::abs(wetS)));
                    else wetS = juce::jlimit(-0.85f, 0.85f, std::tanh(wetS * 2.5f) * 1.25f);
                    s = dryS * (1.0f - satMix) + wetS * satMix;
                }

                if (phoneFxOn)
                {
                    s = phoneHP.process(ch, s);
                    s = phoneLP.process(ch, s);
                    s = std::tanh(s * 1.8f) * 0.85f;
                }

                inSample[ch] = s * shpGain;
            }

            if (delOn && bufLen > 0)
            {
                int readIdx = delayWriteIdx - delSamples;
                if (readIdx < 0) readIdx += bufLen;
                const float dL = delayBuf[0][readIdx];
                const float dR = (numCh > 1) ? delayBuf[1][readIdx] : dL;

                if (delPingPong && numCh > 1)
                {
                    delayBuf[0][delayWriteIdx] = inSample[0] + dR * delFb;
                    delayBuf[1][delayWriteIdx] = inSample[1] + dL * delFb;
                }
                else
                {
                    delayBuf[0][delayWriteIdx] = inSample[0] + dL * delFb;
                    if (numCh > 1) delayBuf[1][delayWriteIdx] = inSample[1] + dR * delFb;
                }

                inSample[0] = inSample[0] * (1.0f - delMix) + dL * delMix;
                if (numCh > 1) inSample[1] = inSample[1] * (1.0f - delMix) + dR * delMix;
                if (++delayWriteIdx >= bufLen) delayWriteIdx = 0;
            }

            for (int ch = 0; ch < numCh; ++ch) buffer.setSample(ch, i, inSample[ch]);
        }

        uiShaperPhase.store(static_cast<float>(shaperPhase));

        // Reverb
        juce::Reverb::Parameters rp;
        rp.wetLevel = apvts.getRawParameterValue("rev_wet")->load();
        rp.dryLevel = apvts.getRawParameterValue("rev_dry")->load();
        rp.roomSize = apvts.getRawParameterValue("rev_size")->load();
        rp.damping = apvts.getRawParameterValue("rev_damp")->load();
        rp.width = apvts.getRawParameterValue("rev_width")->load();
        rp.freezeMode = 0.0f;
        reverb.setParameters(rp);

        if (numCh == 2) reverb.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), numSamples);
        else if (numCh == 1) reverb.processMono(buffer.getWritePointer(0), numSamples);

        // Limiter + Master Gain
        float maxGR = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            if (limOn)
            {
                const float makeup = limCeil / std::max(0.001f, limThresh);
                float peak = 0.0f;
                for (int ch = 0; ch < numCh; ++ch) peak = std::max(peak, std::abs(buffer.getSample(ch, i)));
                float targetGain = (peak > limThresh) ? (limThresh / peak) : 1.0f;
                limEnv = (targetGain < limEnv) ? targetGain : (targetGain + relCoeff * (limEnv - targetGain));
                maxGR = std::max(maxGR, -juce::Decibels::gainToDecibels(limEnv));
                const float totalGain = limEnv * makeup;
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample(ch, i, juce::jlimit(-limCeil, limCeil, buffer.getSample(ch, i) * totalGain) * masterGain);
            }
            else
            {
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample(ch, i, buffer.getSample(ch, i) * masterGain);
            }
        }
        currentGRDb.store(maxGR);
        pushVisualizers(buffer, numCh, numSamples);
    }

    void pushVisualizers(const juce::AudioBuffer<float>& buffer, int numCh, int numSamples)
    {
        float pL = 0.0f, pR = 0.0f;
        int wIdx = scopeWriteIdx.load(std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i)
        {
            const float l = (numCh > 0) ? buffer.getSample(0, i) : 0.0f;
            const float r = (numCh > 1) ? buffer.getSample(1, i) : l;
            pL = std::max(pL, std::abs(l));
            pR = std::max(pR, std::abs(r));
            scopeL[wIdx] = l;
            scopeR[wIdx] = r;
            wIdx = (wIdx + 1) & (SimpleFFT512::N - 1);
        }
        scopeWriteIdx.store(wIdx, std::memory_order_release);
        peakL.store(pL, std::memory_order_relaxed);
        peakR.store(pR, std::memory_order_relaxed);
    }

    void copyLatestScope(float* destL, float* destR) const
    {
        const int idx = scopeWriteIdx.load(std::memory_order_acquire);
        for (int i = 0; i < SimpleFFT512::N; ++i)
        {
            const int p = (idx + i) & (SimpleFFT512::N - 1);
            destL[i] = scopeL[p];
            destR[i] = scopeR[p];
        }
    }

    double getEqCurveDb(double freq) const
    {
        double total = 0.0;
        for (int b = 0; b < 5; ++b) total += eqFilters[b].getMagnitudeDb(freq, currentSampleRate);
        return total;
    }

    double getSampleRateSafe() const { return currentSampleRate > 0.0 ? currentSampleRate : 44100.0; }

    void applyFactoryPreset(int idx)
    {
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };

        // Reset defaults
        setP("bypass", 0.0f); setP("master_db", 0.0f);
        setP("rev_wet", 0.0f); setP("rev_dry", 0.85f); setP("rev_size", 0.65f); setP("rev_damp", 0.4f); setP("rev_width", 1.0f); setP("phone_fx", 0.0f);
        setP("sat_on", 0.0f); setP("sat_drive", 0.35f); setP("sat_mix", 1.0f); setP("sat_mode", 0.0f);
        setP("lim_on", 0.0f); setP("lim_thresh", -6.0f); setP("lim_ceil", -0.3f); setP("lim_rel", 80.0f);
        setP("bit_on", 0.0f); setP("bit_depth", 8.0f); setP("bit_rate", 4.0f); setP("bit_mix", 1.0f);
        setP("del_on", 0.0f); setP("del_time", 280.0f); setP("del_fb", 0.4f); setP("del_mix", 0.35f); setP("del_pp", 1.0f);
        setP("shp_on", 0.0f); setP("shp_mix", 1.0f); setP("shp_rate", 2.0f);
        for (int b = 0; b < 5; ++b) setP("eq_g" + juce::String(b), 0.0f);

        if (idx == 1) // John Pork Calling
        {
            setP("rev_wet", 0.42f); setP("rev_size", 0.78f); setP("phone_fx", 1.0f);
            setP("del_on", 1.0f); setP("del_time", 320.0f); setP("del_mix", 0.25f);
        }
        else if (idx == 2) // DeepFried 808
        {
            setP("sat_on", 1.0f); setP("sat_mode", 2.0f); setP("sat_drive", 0.85f);
            setP("lim_on", 1.0f); setP("lim_thresh", -10.0f); setP("eq_g0", 6.0f);
        }
        else if (idx == 3) // Lo-Fi Potato
        {
            setP("bit_on", 1.0f); setP("bit_depth", 6.0f); setP("bit_rate", 8.0f); setP("bit_mix", 0.7f);
            setP("phone_fx", 1.0f); setP("rev_wet", 0.25f);
        }
        else if (idx == 4) // Sidechain Pump
        {
            setP("shp_on", 1.0f); setP("shp_rate", 2.0f); setP("shp_mix", 0.9f);
            loadShaperPreset(0);
        }
        else if (idx == 5) // Space Echo
        {
            setP("del_on", 1.0f); setP("del_time", 375.0f); setP("del_fb", 0.65f); setP("del_mix", 0.45f);
            setP("rev_wet", 0.55f); setP("rev_size", 0.92f);
        }
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "PhoneVerb"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override
    {
        auto state = apvts.copyState();
        state.setProperty("callerName", callerName, nullptr);
        state.setProperty("callerImagePath", callerImagePath, nullptr);
        state.setProperty("wallpaperIdx", wallpaperIdx, nullptr);
        state.setProperty("wallpaperPath", wallpaperPath, nullptr);
        std::unique_ptr<juce::XmlElement> xml(state.createXml());
        copyXmlToBinary(*xml, destData);
    }

    void setStateInformation(const void* data, int sizeInBytes) override
    {
        std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
        if (xml && xml->hasTagName(apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml(*xml);
            callerName = tree.getProperty("callerName", "John Pork").toString();
            callerImagePath = tree.getProperty("callerImagePath", "").toString();
            wallpaperIdx = static_cast<int>(tree.getProperty("wallpaperIdx", 0));
            wallpaperPath = tree.getProperty("wallpaperPath", "").toString();
            apvts.replaceState(tree);
        }
    }

    juce::AudioProcessorValueTreeState apvts;
    juce::String callerName = "John Pork";
    juce::String callerImagePath;
    int wallpaperIdx = 0;
    juce::String wallpaperPath;
    std::atomic<bool> ringtonePlaying { false };
    std::atomic<float> currentGRDb { 0.0f };
    std::atomic<float> uiShaperPhase { 0.0f };
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };
    std::array<std::atomic<float>, ShaperPoints> shaperCurve;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
    {
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

        p.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Airplane Mode", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("master_db", "Master Gain", -24.0f, 12.0f, 0.0f));

        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_wet", "Wet", 0.0f, 1.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_dry", "Dry", 0.0f, 1.0f, 0.85f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_size", "Size", 0.0f, 1.0f, 0.65f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_damp", "Damp", 0.0f, 1.0f, 0.4f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_width", "Width", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("phone_fx", "Phone FX", false));

        p.push_back(std::make_unique<juce::AudioParameterBool>("sat_on", "Sat On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_drive", "Drive", 0.0f, 1.0f, 0.35f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_mix", "Sat Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("sat_mode", "Sat Mode", juce::StringArray{ "Tape", "Tube", "Fuzz" }, 0));

        p.push_back(std::make_unique<juce::AudioParameterBool>("lim_on", "Lim On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("lim_thresh", "Threshold", -24.0f, 0.0f, -6.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("lim_ceil", "Ceiling", -12.0f, 0.0f, -0.3f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("lim_rel", "Release", 10.0f, 500.0f, 80.0f));

        p.push_back(std::make_unique<juce::AudioParameterBool>("bit_on", "Bit On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_depth", "Bits", 2.0f, 16.0f, 8.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_rate", "Downsample", 1.0f, 32.0f, 4.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_mix", "Bit Mix", 0.0f, 1.0f, 1.0f));

        p.push_back(std::make_unique<juce::AudioParameterBool>("del_on", "Delay On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("del_time", "Time (ms)", 30.0f, 1000.0f, 280.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("del_fb", "Feedback", 0.0f, 0.9f, 0.4f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("del_mix", "Delay Mix", 0.0f, 1.0f, 0.35f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("del_pp", "Ping-Pong", true));

        p.push_back(std::make_unique<juce::AudioParameterBool>("shp_on", "Shaper On", false));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("shp_rate", "Rate",
            juce::StringArray{ "1 Bar", "1/2 Note", "1/4 Note", "1/8 Note" }, 2));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("shp_mix", "Shaper Mix", 0.0f, 1.0f, 1.0f));

        p.push_back(std::make_unique<juce::AudioParameterBool>("eq_on", "EQ On", true));
        const float defFreqs[5] = { 80.0f, 250.0f, 1000.0f, 3500.0f, 10000.0f };
        const int defTypes[5] = { 1, 2, 2, 2, 3 };
        for (int b = 0; b < 5; ++b)
        {
            juce::NormalisableRange<float> fRange(20.0f, 20000.0f, 0.1f);
            fRange.setSkewForCentre(1000.0f);
            p.push_back(std::make_unique<juce::AudioParameterFloat>("eq_f" + juce::String(b), "EQ Freq " + juce::String(b + 1), fRange, defFreqs[b]));
            p.push_back(std::make_unique<juce::AudioParameterFloat>("eq_g" + juce::String(b), "EQ Gain " + juce::String(b + 1), -18.0f, 18.0f, 0.0f));
            p.push_back(std::make_unique<juce::AudioParameterFloat>("eq_q" + juce::String(b), "EQ Q " + juce::String(b + 1), 0.2f, 12.0f, 1.0f));
            p.push_back(std::make_unique<juce::AudioParameterChoice>("eq_t" + juce::String(b), "EQ Type " + juce::String(b + 1),
                juce::StringArray{ "Low Cut", "Low Shelf", "Bell", "High Shelf", "High Cut" }, defTypes[b]));
        }

        return { p.begin(), p.end() };
    }

    double currentSampleRate = 44100.0;
    juce::Reverb reverb;
    std::array<BiquadFilter, 5> eqFilters;
    BiquadFilter phoneHP, phoneLP;
    std::vector<float> delayBuf[2];
    int delayWriteIdx = 0;
    float limEnv = 1.0f;
    int crushCounter = 0;
    float crushHold[2] = { 0.0f, 0.0f };
    double ringPhase1 = 0.0, ringPhase2 = 0.0, ringCadence = 0.0;
    double shaperPhase = 0.0;

    std::array<float, SimpleFFT512::N> scopeL, scopeR;
    std::atomic<int> scopeWriteIdx { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessor)
};

// ==============================================================================
// Custom iPhone Squircle App Icon
// ==============================================================================
class AppIconButton : public juce::Button
{
public:
    enum IconType { Phone, EQ, Sat, Lim, Bit, Delay, Shaper, Candy, Presets, Settings, Flappy };

    AppIconButton(const juce::String& label, IconType type, juce::Colour c1, juce::Colour c2)
        : juce::Button(label), iconType(type), col1(c1), col2(c2) {}

    bool isActiveDot = false;

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        auto iconBox = area.removeFromTop(area.getWidth()).reduced(6.0f);
        if (down) iconBox = iconBox.reduced(2.0f);

        juce::ColourGradient grad(col1, iconBox.getTopLeft(), col2, iconBox.getBottomRight(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(iconBox, 15.0f);

        if (hover)
        {
            g.setColour(juce::Colours::white.withAlpha(0.16f));
            g.fillRoundedRectangle(iconBox, 15.0f);
        }

        g.setColour(juce::Colours::white);
        auto c = iconBox.reduced(13.0f);
        switch (iconType)
        {
            case Phone:
                g.fillRoundedRectangle(c.getCentreX() - 8, c.getY() + 2, 16, c.getHeight() - 4, 5.0f);
                g.setColour(col2); g.fillEllipse(c.getCentreX() - 3, c.getBottom() - 8, 6, 6); break;
            case EQ:
                for (int i = 0; i < 4; ++i)
                {
                    float x = c.getX() + i * (c.getWidth() / 3.5f);
                    float h = (i == 1 || i == 2) ? c.getHeight() * 0.85f : c.getHeight() * 0.45f;
                    g.fillRoundedRectangle(x, c.getBottom() - h, 5.0f, h, 2.5f);
                } break;
            case Sat:
            {
                juce::Path fl; fl.startNewSubPath(c.getCentreX(), c.getY());
                fl.quadraticTo(c.getRight(), c.getCentreY(), c.getCentreX(), c.getBottom());
                fl.quadraticTo(c.getX(), c.getCentreY(), c.getCentreX(), c.getY());
                g.fillPath(fl); break;
            }
            case Lim:
                g.fillRect(c.getX(), c.getY() + 3, c.getWidth(), 4.5f);
                g.fillRect(c.getX(), c.getCentreY() - 2, c.getWidth() * 0.6f, 4.5f);
                g.fillRect(c.getX(), c.getBottom() - 7, c.getWidth() * 0.85f, 4.5f); break;
            case Bit:
                for (int r = 0; r < 3; ++r)
                    for (int col = 0; col < 3; ++col)
                        if ((r + col) % 2 == 0) g.fillRect(c.getX() + col * 9.0f, c.getY() + r * 9.0f, 7.5f, 7.5f);
                break;
            case Delay:
                g.drawEllipse(c.reduced(2), 2.2f); g.drawEllipse(c.reduced(7), 1.8f);
                g.fillEllipse(c.getCentreX() - 2.5f, c.getCentreY() - 2.5f, 5, 5); break;
            case Shaper:
            {
                juce::Path p; p.startNewSubPath(c.getX(), c.getBottom());
                p.lineTo(c.getCentreX(), c.getY() + 4); p.lineTo(c.getCentreX(), c.getBottom()); p.lineTo(c.getRight(), c.getY() + 4);
                g.strokePath(p, juce::PathStrokeType(2.5f)); break;
            }
            case Candy:
            {
                juce::Path w; w.startNewSubPath(c.getX(), c.getCentreY());
                w.cubicTo(c.getX() + c.getWidth() * 0.33f, c.getY(), c.getX() + c.getWidth() * 0.66f, c.getBottom(), c.getRight(), c.getCentreY());
                g.strokePath(w, juce::PathStrokeType(2.8f)); break;
            }
            case Presets:
                g.fillRoundedRectangle(c.getX(), c.getY() + 6, c.getWidth(), c.getHeight() - 8, 4.0f);
                g.fillRoundedRectangle(c.getX(), c.getY() + 2, c.getWidth() * 0.45f, 8.0f, 3.0f); break;
            case Settings:
                g.drawEllipse(c.reduced(4), 4.0f); g.fillEllipse(c.getCentreX() - 4, c.getCentreY() - 4, 8, 8); break;
            case Flappy:
                g.fillEllipse(c.reduced(3));
                g.setColour(juce::Colour(0xff111827)); g.fillEllipse(c.getCentreX() + 3, c.getCentreY() - 4, 4.5f, 4.5f);
                g.setColour(juce::Colour(0xfff97316)); g.fillRoundedRectangle(c.getRight() - 5, c.getCentreY(), 7, 4.5f, 2.0f); break;
        }

        if (isActiveDot)
        {
            g.setColour(juce::Colour(0xff22c55e));
            g.fillEllipse(iconBox.getRight() - 9, iconBox.getY() + 2, 7.5f, 7.5f);
        }

        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(11.0f, juce::Font::bold));
        g.drawText(getButtonText(), area.toNearestInt(), juce::Justification::centred);
    }

private:
    IconType iconType;
    juce::Colour col1, col2;
};

// ==============================================================================
// Drawable BeatBender Shaper Graph
// ==============================================================================
class ShaperGraphComponent : public juce::Component
{
public:
    explicit ShaperGraphComponent(PhoneVerbAudioProcessor& p) : proc(p) {}

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b0f19)); g.fillRoundedRectangle(b, 14.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(b, 14.0f, 1.0f);

        // Beat grid
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        for (int i = 1; i < 4; ++i)
            g.drawVerticalLine(static_cast<int>(b.getX() + b.getWidth() * (i / 4.0f)), b.getY(), b.getBottom());
        g.drawHorizontalLine(static_cast<int>(b.getCentreY()), b.getX(), b.getRight());

        // Curve
        juce::Path curve;
        for (int i = 0; i < PhoneVerbAudioProcessor::ShaperPoints; ++i)
        {
            const float normX = static_cast<float>(i) / (PhoneVerbAudioProcessor::ShaperPoints - 1);
            const float val = proc.shaperCurve[i].load(std::memory_order_relaxed);
            const float x = b.getX() + normX * b.getWidth();
            const float y = b.getBottom() - 8.0f - val * (b.getHeight() - 16.0f);
            if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
        }

        juce::Path fill = curve;
        fill.lineTo(b.getRight(), b.getBottom());
        fill.lineTo(b.getX(), b.getBottom());
        fill.closeSubPath();
        g.setColour(juce::Colour(0xfff472b6).withAlpha(0.22f));
        g.fillPath(fill);

        g.setColour(juce::Colour(0xfff472b6));
        g.strokePath(curve, juce::PathStrokeType(2.5f));

        // Moving playhead
        const float playX = b.getX() + proc.uiShaperPhase.load() * b.getWidth();
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.drawVerticalLine(static_cast<int>(playX), b.getY() + 4, b.getBottom() - 4);
    }

    void mouseDown(const juce::MouseEvent& e) override { lastIdx = -1; drawAt(e.position); }
    void mouseDrag(const juce::MouseEvent& e) override { drawAt(e.position); }
    void mouseUp(const juce::MouseEvent&) override { lastIdx = -1; }

private:
    void drawAt(juce::Point<float> pt)
    {
        auto b = getLocalBounds().toFloat();
        const float normX = juce::jlimit(0.0f, 1.0f, (pt.x - b.getX()) / b.getWidth());
        const float val = juce::jlimit(0.0f, 1.0f, (b.getBottom() - 8.0f - pt.y) / (b.getHeight() - 16.0f));
        const int idx = juce::jlimit(0, PhoneVerbAudioProcessor::ShaperPoints - 1,
                                     static_cast<int>(std::round(normX * (PhoneVerbAudioProcessor::ShaperPoints - 1))));

        if (lastIdx >= 0 && lastIdx != idx)
        {
            const int step = (idx > lastIdx) ? 1 : -1;
            const int dist = std::abs(idx - lastIdx);
            for (int k = 0; k <= dist; ++k)
            {
                const int cur = lastIdx + k * step;
                const float t = static_cast<float>(k) / static_cast<float>(dist);
                proc.shaperCurve[cur].store(lastVal + t * (val - lastVal), std::memory_order_relaxed);
            }
        }
        else
        {
            proc.shaperCurve[idx].store(val, std::memory_order_relaxed);
        }
        lastIdx = idx;
        lastVal = val;
        repaint();
    }

    PhoneVerbAudioProcessor& proc;
    int lastIdx = -1;
    float lastVal = 1.0f;
};

// ==============================================================================
// CandyCam: Wave Candy-Style Visualizer
// ==============================================================================
class CandyCamComponent : public juce::Component
{
public:
    explicit CandyCamComponent(PhoneVerbAudioProcessor& p) : proc(p)
    {
        bufL.fill(0.0f); bufR.fill(0.0f); smoothedDb.fill(-72.0f);
    }

    int mode = 0; // 0: Oscilloscope, 1: Vectorscope, 2: Spectrum, 3: Peak Meter

    void updateData()
    {
        proc.copyLatestScope(bufL.data(), bufR.data());
        if (mode == 2)
        {
            float mono[SimpleFFT512::N], magDb[SimpleFFT512::N / 2];
            for (int i = 0; i < SimpleFFT512::N; ++i) mono[i] = 0.5f * (bufL[i] + bufR[i]);
            SimpleFFT512::computeMagnitudes(mono, magDb);
            for (int i = 0; i < SimpleFFT512::N / 2; ++i)
                smoothedDb[i] = smoothedDb[i] * 0.7f + magDb[i] * 0.3f;
        }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff090d16)); g.fillRoundedRectangle(b, 16.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(b, 16.0f, 1.2f);

        if (mode == 0) // Oscilloscope
        {
            g.setColour(juce::Colours::white.withAlpha(0.1f));
            g.drawHorizontalLine(static_cast<int>(b.getCentreY()), b.getX(), b.getRight());
            juce::Path wave;
            for (int i = 0; i < SimpleFFT512::N; ++i)
            {
                const float x = b.getX() + (static_cast<float>(i) / (SimpleFFT512::N - 1)) * b.getWidth();
                const float y = b.getCentreY() - juce::jlimit(-1.0f, 1.0f, bufL[i]) * (b.getHeight() * 0.44f);
                if (i == 0) wave.startNewSubPath(x, y); else wave.lineTo(x, y);
            }
            g.setColour(juce::Colour(0xff22d3ee));
            g.strokePath(wave, juce::PathStrokeType(2.2f));
        }
        else if (mode == 1) // Vectorscope
        {
            const float cx = b.getCentreX(), cy = b.getCentreY(), rad = std::min(b.getWidth(), b.getHeight()) * 0.42f;
            g.setColour(juce::Colours::white.withAlpha(0.08f));
            g.drawEllipse(cx - rad, cy - rad, rad * 2, rad * 2, 1.0f);
            g.drawLine(cx - rad, cy, cx + rad, cy, 1.0f);
            g.drawLine(cx, cy - rad, cx, cy + rad, 1.0f);

            g.setColour(juce::Colour(0xfff472b6).withAlpha(0.75f));
            for (int i = 0; i < SimpleFFT512::N; i += 2)
            {
                const float x = cx + (bufL[i] - bufR[i]) * 0.7f * rad;
                const float y = cy - (bufL[i] + bufR[i]) * 0.7f * rad;
                g.fillEllipse(x - 1.5f, y - 1.5f, 3.0f, 3.0f);
            }
        }
        else if (mode == 2) // Neon Spectrum Bars
        {
            const int bars = 32;
            const float barW = (b.getWidth() - 24.0f) / bars;
            for (int i = 0; i < bars; ++i)
            {
                const int bin = juce::jlimit(1, SimpleFFT512::N / 2 - 1, static_cast<int>(std::pow(1.16, i)));
                const float norm = juce::jlimit(0.0f, 1.0f, (smoothedDb[bin] + 72.0f) / 72.0f);
                const float h = norm * (b.getHeight() - 24.0f);
                g.setColour(juce::Colour::fromHSV(0.55f + 0.35f * (static_cast<float>(i) / bars), 0.85f, 0.95f, 0.9f));
                g.fillRoundedRectangle(b.getX() + 12.0f + i * barW, b.getBottom() - 12.0f - h, barW - 3.0f, h, 3.0f);
            }
        }
        else // Stereo Peak Meter
        {
            const float dbL = juce::Decibels::gainToDecibels(std::max(1e-4f, proc.peakL.load()));
            const float dbR = juce::Decibels::gainToDecibels(std::max(1e-4f, proc.peakR.load()));
            const float nL = juce::jlimit(0.0f, 1.0f, (dbL + 60.0f) / 60.0f);
            const float nR = juce::jlimit(0.0f, 1.0f, (dbR + 60.0f) / 60.0f);
            const float maxH = b.getHeight() - 56.0f;

            auto drawBar = [&](float x, float norm, const juce::String& lbl, float db)
            {
                g.setColour(juce::Colour(0xff1e293b));
                g.fillRoundedRectangle(x, b.getY() + 20.0f, 64.0f, maxH, 10.0f);
                juce::ColourGradient mg(juce::Colour(0xff22c55e), x, b.getY() + 20.0f + maxH,
                                        juce::Colour(0xffef4444), x, b.getY() + 20.0f, false);
                g.setGradientFill(mg);
                const float h = norm * maxH;
                g.fillRoundedRectangle(x, b.getY() + 20.0f + (maxH - h), 64.0f, h, 10.0f);
                g.setColour(juce::Colours::white);
                g.setFont(juce::Font(12.0f, juce::Font::bold));
                g.drawText(lbl + " " + juce::String(db, 1) + "dB", static_cast<int>(x - 10), static_cast<int>(b.getBottom() - 28), 84, 20, juce::Justification::centred);
            };
            drawBar(b.getCentreX() - 80.0f, nL, "L", dbL);
            drawBar(b.getCentreX() + 16.0f, nR, "R", dbR);
        }
    }

private:
    PhoneVerbAudioProcessor& proc;
    std::array<float, SimpleFFT512::N> bufL, bufR;
    std::array<float, SimpleFFT512::N / 2> smoothedDb;
};

// ==============================================================================
// FreqTok: Parametric EQ + Real-Time FFT Spectrum Analyzer
// ==============================================================================
class EQGraphComponent : public juce::Component
{
public:
    EQGraphComponent(PhoneVerbAudioProcessor& p, std::function<void(int)> onSelect)
        : proc(p), onBandSelected(std::move(onSelect))
    {
        smoothedDb.fill(-72.0f);
    }

    int selectedBand = 2;

    void updateSpectrum()
    {
        float l[SimpleFFT512::N], r[SimpleFFT512::N], mono[SimpleFFT512::N], magDb[SimpleFFT512::N / 2];
        proc.copyLatestScope(l, r);
        for (int i = 0; i < SimpleFFT512::N; ++i) mono[i] = 0.5f * (l[i] + r[i]);
        SimpleFFT512::computeMagnitudes(mono, magDb);
        for (int i = 0; i < SimpleFFT512::N / 2; ++i)
            smoothedDb[i] = smoothedDb[i] * 0.72f + magDb[i] * 0.28f;
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b0f19)); g.fillRoundedRectangle(b, 14.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(b, 14.0f, 1.0f);

        const float freqs[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        for (float f : freqs) g.drawVerticalLine(static_cast<int>(freqToX(f, b)), b.getY(), b.getBottom());
        g.drawHorizontalLine(static_cast<int>(b.getCentreY()), b.getX(), b.getRight());

        juce::Path spec;
        const double sr = proc.getSampleRateSafe();
        bool started = false;
        for (int bin = 1; bin < SimpleFFT512::N / 2; ++bin)
        {
            const float f = static_cast<float>(bin * sr / SimpleFFT512::N);
            if (f < 20.0f || f > 20000.0f) continue;
            const float x = freqToX(f, b);
            const float normY = juce::jlimit(0.0f, 1.0f, (smoothedDb[bin] + 72.0f) / 72.0f);
            const float y = b.getBottom() - normY * (b.getHeight() * 0.92f);
            if (!started) { spec.startNewSubPath(x, b.getBottom()); spec.lineTo(x, y); started = true; }
            else spec.lineTo(x, y);
        }
        if (started)
        {
            spec.lineTo(b.getRight(), b.getBottom()); spec.closeSubPath();
            g.setColour(juce::Colour(0xffa855f7).withAlpha(0.28f)); g.fillPath(spec);
            g.setColour(juce::Colour(0xffc084fc).withAlpha(0.65f)); g.strokePath(spec, juce::PathStrokeType(1.2f));
        }

        juce::Path curve;
        for (int i = 0; i <= 140; ++i)
        {
            const float norm = i / 140.0f;
            const double freq = 20.0 * std::pow(1000.0, norm);
            const double db = juce::jlimit(-18.0, 18.0, proc.getEqCurveDb(freq));
            const float x = b.getX() + norm * b.getWidth(), y = dbToY(static_cast<float>(db), b);
            if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xff38bdf8)); g.strokePath(curve, juce::PathStrokeType(2.4f));

        const juce::Colour bandCols[5] = { juce::Colour(0xfff43f5e), juce::Colour(0xfff59e0b), juce::Colour(0xff10b981), juce::Colour(0xff38bdf8), juce::Colour(0xffa855f7) };
        for (int i = 0; i < 5; ++i)
        {
            const float f = proc.apvts.getRawParameterValue("eq_f" + juce::String(i))->load();
            const float db = proc.apvts.getRawParameterValue("eq_g" + juce::String(i))->load();
            const float x = freqToX(f, b), y = dbToY(db, b), r = (i == selectedBand) ? 9.0f : 7.0f;
            g.setColour(bandCols[i].withAlpha(i == selectedBand ? 0.35f : 0.15f)); g.fillEllipse(x - r - 4, y - r - 4, (r + 4) * 2, (r + 4) * 2);
            g.setColour(bandCols[i]); g.fillEllipse(x - r, y - r, r * 2, r * 2);
            g.setColour(juce::Colours::white); g.setFont(juce::Font(10.0f, juce::Font::bold));
            g.drawText(juce::String(i + 1), static_cast<int>(x - r), static_cast<int>(y - r), static_cast<int>(r * 2), static_cast<int>(r * 2), juce::Justification::centred);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        auto b = getLocalBounds().toFloat();
        int best = -1; float bestDist = 26.0f;
        for (int i = 0; i < 5; ++i)
        {
            float x = freqToX(proc.apvts.getRawParameterValue("eq_f" + juce::String(i))->load(), b);
            float y = dbToY(proc.apvts.getRawParameterValue("eq_g" + juce::String(i))->load(), b);
            float d = e.position.getDistanceFrom({ x, y });
            if (d < bestDist) { bestDist = d; best = i; }
        }
        if (best >= 0) { selectedBand = draggingBand = best; if (onBandSelected) onBandSelected(best); repaint(); }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (draggingBand < 0) return;
        auto b = getLocalBounds().toFloat();
        float normX = juce::jlimit(0.0f, 1.0f, (e.position.x - b.getX()) / b.getWidth());
        float freq = 20.0f * std::pow(1000.0f, normX);
        float db = juce::jlimit(-18.0f, 18.0f, (b.getCentreY() - e.position.y) / (b.getHeight() * 0.5f) * 18.0f);
        if (auto* pf = proc.apvts.getParameter("eq_f" + juce::String(draggingBand))) pf->setValueNotifyingHost(pf->convertTo0to1(freq));
        if (auto* pg = proc.apvts.getParameter("eq_g" + juce::String(draggingBand))) pg->setValueNotifyingHost(pg->convertTo0to1(db));
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override { draggingBand = -1; }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (auto* pq = proc.apvts.getParameter("eq_q" + juce::String(selectedBand)))
        {
            float cur = proc.apvts.getRawParameterValue("eq_q" + juce::String(selectedBand))->load();
            pq->setValueNotifyingHost(pq->convertTo0to1(juce::jlimit(0.2f, 12.0f, cur + wheel.deltaY * 1.5f)));
            repaint();
        }
    }

private:
    static float freqToX(float f, juce::Rectangle<float> b) { return b.getX() + (std::log10(juce::jlimit(20.0f, 20000.0f, f) / 20.0f) / 3.0f) * b.getWidth(); }
    static float dbToY(float db, juce::Rectangle<float> b) { return b.getCentreY() - (db / 18.0f) * (b.getHeight() * 0.46f); }

    PhoneVerbAudioProcessor& proc;
    std::function<void(int)> onBandSelected;
    int draggingBand = -1;
    std::array<float, SimpleFFT512::N / 2> smoothedDb;
};

// ==============================================================================
// FlappyPork Mini-Game
// ==============================================================================
class FlappyPorkGame : public juce::Component
{
public:
    FlappyPorkGame() { resetGame(); }

    void resetGame() { birdY = 200.0f; birdVel = 0.0f; pipeX = 340.0f; pipeGapY = 180.0f; score = 0; gameOver = false; started = false; }

    void tick()
    {
        if (!started || gameOver) return;
        birdVel += 0.55f; birdY += birdVel; pipeX -= 3.6f;
        if (pipeX < -55.0f)
        {
            pipeX = static_cast<float>(getWidth()) + 20.0f;
            pipeGapY = 95.0f + juce::Random::getSystemRandom().nextFloat() * (getHeight() - 210.0f);
            if (++score > highScore) highScore = score;
        }
        const float bx = 85.0f, gapHalf = 62.0f;
        if (birdY < 14.0f || birdY > getHeight() - 14.0f) gameOver = true;
        if (bx + 12.0f > pipeX && bx - 12.0f < pipeX + 48.0f && (birdY - 12.0f < pipeGapY - gapHalf || birdY + 12.0f > pipeGapY + gapHalf))
            gameOver = true;
        repaint();
    }

    void mouseDown(const juce::MouseEvent&) override { if (gameOver) resetGame(); started = true; birdVel = -8.2f; repaint(); }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        juce::ColourGradient sky(juce::Colour(0xff0ea5e9), 0, 0, juce::Colour(0xff1e1b4b), 0, b.getHeight(), false);
        g.setGradientFill(sky); g.fillRoundedRectangle(b, 16.0f);

        const float gapHalf = 62.0f;
        g.setColour(juce::Colour(0xff22c55e));
        g.fillRoundedRectangle(pipeX, 0.0f, 48.0f, pipeGapY - gapHalf, 6.0f);
        g.fillRoundedRectangle(pipeX, pipeGapY + gapHalf, 48.0f, b.getHeight() - (pipeGapY + gapHalf), 6.0f);

        const float bx = 85.0f;
        g.setColour(juce::Colour(0xfff472b6)); g.fillEllipse(bx - 14, birdY - 14, 28, 28);
        g.setColour(juce::Colours::white); g.fillEllipse(bx + 3, birdY - 7, 7, 7);
        g.setColour(juce::Colours::black); g.fillEllipse(bx + 6, birdY - 5, 3, 3);
        g.setColour(juce::Colour(0xfffda4af)); g.fillEllipse(bx + 9, birdY, 9, 7);

        g.setColour(juce::Colours::white); g.setFont(juce::Font(26.0f, juce::Font::bold));
        g.drawText(juce::String(score), 0, 14, getWidth(), 32, juce::Justification::centred);
        g.setFont(juce::Font(12.0f)); g.drawText("Best: " + juce::String(highScore), 0, 44, getWidth(), 20, juce::Justification::centred);

        if (!started) { g.setFont(juce::Font(18.0f, juce::Font::bold)); g.drawText("TAP TO FLAP", 0, getHeight() / 2 - 20, getWidth(), 40, juce::Justification::centred); }
        else if (gameOver)
        {
            g.setColour(juce::Colours::black.withAlpha(0.55f)); g.fillRoundedRectangle(b.reduced(35, 160), 12.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::Font(20.0f, juce::Font::bold));
            g.drawText("GAME OVER\nTap to Retry", b.reduced(35, 160).toNearestInt(), juce::Justification::centred);
        }
    }

private:
    float birdY = 200.0f, birdVel = 0.0f, pipeX = 340.0f, pipeGapY = 180.0f;
    int score = 0, highScore = 0;
    bool started = false, gameOver = false;
};

// ==============================================================================
// Main PhoneVerb OS 3.0 Editor
// ==============================================================================
class PhoneVerbAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    enum Screen { Home, CallIncoming, CallAnswered, CallDeclined, AppEQ, AppSat, AppLim, AppBit, AppDel, AppShp, AppCandy, AppPresets, AppSettings, AppFlappy };

    explicit PhoneVerbAudioProcessorEditor(PhoneVerbAudioProcessor& p)
        : AudioProcessorEditor(&p), proc(p),
          appPhone("PorkCall", AppIconButton::Phone, juce::Colour(0xff4ade80), juce::Colour(0xff16a34a)),
          appEq("FreqTok", AppIconButton::EQ, juce::Colour(0xff38bdf8), juce::Colour(0xff2563eb)),
          appSat("DeepFry", AppIconButton::Sat, juce::Colour(0xfffb923c), juce::Colour(0xffea580c)),
          appLim("BrickWall", AppIconButton::Lim, juce::Colour(0xfff87171), juce::Colour(0xffdc2626)),
          appBit("PotatoFi", AppIconButton::Bit, juce::Colour(0xffc084fc), juce::Colour(0xff7e22ce)),
          appDel("EchoGram", AppIconButton::Delay, juce::Colour(0xff818cf8), juce::Colour(0xff4f46e5)),
          appShp("BeatBender", AppIconButton::Shaper, juce::Colour(0xfff472b6), juce::Colour(0xffdb2777)),
          appCandy("CandyCam", AppIconButton::Candy, juce::Colour(0xff22d3ee), juce::Colour(0xff0284c7)),
          appPresets("CloudVault", AppIconButton::Presets, juce::Colour(0xff34d399), juce::Colour(0xff059669)),
          appSettings("iSettings", AppIconButton::Settings, juce::Colour(0xff94a3b8), juce::Colour(0xff475569)),
          appFlappy("FlappyPork", AppIconButton::Flappy, juce::Colour(0xfffacc15), juce::Colour(0xffca8a04)),
          eqGraph(p, [this](int b) { selectEqBand(b); }),
          shaperGraph(p), candyCam(p)
    {
        setSize(390, 760);

        if (proc.callerImagePath.isNotEmpty())
            callerImage = juce::ImageFileFormat::loadFrom(juce::File(proc.callerImagePath));
        if (proc.wallpaperPath.isNotEmpty())
            customWallpaper = juce::ImageFileFormat::loadFrom(juce::File(proc.wallpaperPath));

        auto bindApp = [this](AppIconButton& btn, Screen target) { btn.onClick = [this, target] { setScreen(target); }; addChildComponent(btn); };
        bindApp(appPhone, CallIncoming); bindApp(appEq, AppEQ); bindApp(appSat, AppSat);
        bindApp(appLim, AppLim); bindApp(appBit, AppBit); bindApp(appDel, AppDel);
        bindApp(appShp, AppShp); bindApp(appCandy, AppCandy); bindApp(appPresets, AppPresets);
        bindApp(appSettings, AppSettings); bindApp(appFlappy, AppFlappy);

        homeBarBtn.setButtonText("");
        homeBarBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.85f));
        homeBarBtn.onClick = [this] { proc.ringtonePlaying.store(false); setScreen(Home); };
        addAndMakeVisible(homeBarBtn);

        // Phone Call Controls
        callerNameEditor.setText(proc.callerName);
        callerNameEditor.setJustification(juce::Justification::centred);
        callerNameEditor.setFont(juce::Font(24.0f, juce::Font::bold));
        callerNameEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        callerNameEditor.onTextChange = [this] { proc.callerName = callerNameEditor.getText(); };
        addChildComponent(callerNameEditor);

        choosePhotoBtn.setButtonText("Choose Photo");
        choosePhotoBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        choosePhotoBtn.onClick = [this] { openPhotoChooser(false); };
        addChildComponent(choosePhotoBtn);

        ringBtn.setButtonText("Ringtone: OFF");
        ringBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        ringBtn.onClick = [this] { bool n = !proc.ringtonePlaying.load(); proc.ringtonePlaying.store(n); ringBtn.setButtonText(n ? "Ringtone: ON" : "Ringtone: OFF"); };
        addChildComponent(ringBtn);

        answerBtn.setButtonText("Answer"); answerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff22c55e));
        answerBtn.onClick = [this]
        {
            proc.ringtonePlaying.store(false); ringBtn.setButtonText("Ringtone: OFF");
            if (proc.apvts.getRawParameterValue("rev_wet")->load() <= 0.001f)
                if (auto* pw = proc.apvts.getParameter("rev_wet")) pw->setValueNotifyingHost(0.35f);
            setScreen(CallAnswered);
        };
        addChildComponent(answerBtn);

        declineBtn.setButtonText("Decline"); declineBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffef4444));
        declineBtn.onClick = [this] { proc.ringtonePlaying.store(false); ringBtn.setButtonText("Ringtone: OFF"); setScreen(CallDeclined); };
        addChildComponent(declineBtn);

        hangUpBtn.setButtonText("Hang Up"); hangUpBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffef4444));
        hangUpBtn.onClick = [this] { setScreen(CallIncoming); };
        addChildComponent(hangUpBtn);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            s.setColour(juce::Slider::rotarySliderFillColourId, accent);
            s.setColour(juce::Slider::thumbColourId, juce::Colours::white);
            addChildComponent(s);
            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::Font(12.0f, juce::Font::bold));
            l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
            addChildComponent(l);
        };

        setupKnob(wetSlider, wetLabel, "WET", juce::Colour(0xff22c55e));
        setupKnob(drySlider, dryLabel, "DRY", juce::Colour(0xffef4444));
        setupKnob(sizeSlider, sizeLabel, "SIZE", juce::Colour(0xff38bdf8));
        setupKnob(dampSlider, dampLabel, "DAMP", juce::Colour(0xff38bdf8));
        setupKnob(widthSlider, widthLabel, "WIDTH", juce::Colour(0xff38bdf8));
        phoneFxToggle.setButtonText("Phone Line FX (Bandpass)"); addChildComponent(phoneFxToggle);

        satOnToggle.setButtonText("Enable DeepFry"); addChildComponent(satOnToggle);
        setupKnob(satDriveSlider, satDriveLabel, "DRIVE", juce::Colour(0xfff97316));
        setupKnob(satMixSlider, satMixLabel, "MIX", juce::Colour(0xfff97316));
        satModeBox.addItemList({ "Tape", "Tube", "Fuzz" }, 1); addChildComponent(satModeBox);

        limOnToggle.setButtonText("Enable BrickWall"); addChildComponent(limOnToggle);
        setupKnob(limThreshSlider, limThreshLabel, "THRESH (dB)", juce::Colour(0xffef4444));
        setupKnob(limCeilSlider, limCeilLabel, "CEILING (dB)", juce::Colour(0xffef4444));
        setupKnob(limRelSlider, limRelLabel, "RELEASE (ms)", juce::Colour(0xffef4444));

        bitOnToggle.setButtonText("Enable PotatoFi"); addChildComponent(bitOnToggle);
        setupKnob(bitDepthSlider, bitDepthLabel, "BITS", juce::Colour(0xffa855f7));
        setupKnob(bitRateSlider, bitRateLabel, "DOWNSAMPLE", juce::Colour(0xffa855f7));
        setupKnob(bitMixSlider, bitMixLabel, "MIX", juce::Colour(0xffa855f7));

        delOnToggle.setButtonText("Enable EchoGram"); addChildComponent(delOnToggle);
        delPpToggle.setButtonText("Ping-Pong Stereo"); addChildComponent(delPpToggle);
        setupKnob(delTimeSlider, delTimeLabel, "TIME (ms)", juce::Colour(0xff818cf8));
        setupKnob(delFbSlider, delFbLabel, "FEEDBACK", juce::Colour(0xff818cf8));
        setupKnob(delMixSlider, delMixLabel, "MIX", juce::Colour(0xff818cf8));

        // BeatBender (Drawable)
        shpOnToggle.setButtonText("Enable BeatBender"); addChildComponent(shpOnToggle);
        addChildComponent(shaperGraph);
        shpPresetBox.addItemList({ "Sidechain Pump", "Trance Gate", "1/8 Chop", "Reverse Swell", "Stutter", "Flat" }, 1);
        shpPresetBox.setSelectedId(1, juce::dontSendNotification);
        shpPresetBox.onChange = [this] { proc.loadShaperPreset(shpPresetBox.getSelectedId() - 1); shaperGraph.repaint(); };
        addChildComponent(shpPresetBox);
        shpRateBox.addItemList({ "1 Bar", "1/2 Note", "1/4 Note", "1/8 Note" }, 1); addChildComponent(shpRateBox);
        setupKnob(shpMixSlider, shpMixLabel, "MIX", juce::Colour(0xfff472b6));

        // FreqTok EQ
        eqOnToggle.setButtonText("Enable FreqTok EQ"); addChildComponent(eqOnToggle);
        addChildComponent(eqGraph);
        eqTypeBox.addItemList({ "Low Cut", "Low Shelf", "Bell", "High Shelf", "High Cut" }, 1); addChildComponent(eqTypeBox);
        setupKnob(eqFreqSlider, eqFreqLabel, "FREQ", juce::Colour(0xff38bdf8));
        setupKnob(eqGainSlider, eqGainLabel, "GAIN", juce::Colour(0xff38bdf8));
        setupKnob(eqQSlider, eqQLabel, "Q", juce::Colour(0xff38bdf8));

        // CandyCam
        addChildComponent(candyCam);
        candyModeBox.addItemList({ "Oscilloscope", "Vectorscope (Stereo)", "Neon Spectrum", "Peak Meter" }, 1);
        candyModeBox.setSelectedId(1, juce::dontSendNotification);
        candyModeBox.onChange = [this] { candyCam.mode = candyModeBox.getSelectedId() - 1; candyCam.repaint(); };
        addChildComponent(candyModeBox);

        // CloudVault (Presets)
        const juce::String pNames[6] = { "Init (Clean)", "John Pork Calling", "DeepFried 808", "Lo-Fi Potato", "Sidechain Pump", "Space Echo" };
        for (int i = 0; i < 6; ++i)
        {
            factoryPresetBtns[i].setButtonText(pNames[i]);
            factoryPresetBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
            factoryPresetBtns[i].onClick = [this, i] { proc.applyFactoryPreset(i); presetStatusLbl.setText("Loaded: " + factoryPresetBtns[i].getButtonText(), juce::dontSendNotification); };
            addChildComponent(factoryPresetBtns[i]);
        }
        savePresetBtn.setButtonText("Save .pvpreset"); savePresetBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff059669));
        savePresetBtn.onClick = [this] { savePresetToFile(); };
        addChildComponent(savePresetBtn);

        loadPresetBtn.setButtonText("Load .pvpreset"); loadPresetBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff0284c7));
        loadPresetBtn.onClick = [this] { loadPresetFromFile(); };
        addChildComponent(loadPresetBtn);

        presetStatusLbl.setJustificationType(juce::Justification::centred);
        presetStatusLbl.setColour(juce::Label::textColourId, juce::Colour(0xff94a3b8));
        addChildComponent(presetStatusLbl);

        // iSettings
        bypassToggle.setButtonText("Airplane Mode (Bypass All FX)"); addChildComponent(bypassToggle);
        setupKnob(masterSlider, masterLabel, "MASTER (dB)", juce::Colour(0xff38bdf8));
        wallpaperBox.addItemList({ "Midnight", "Sunset", "Cyberpunk", "Emerald", "Vaporwave", "Custom Image" }, 1);
        wallpaperBox.setSelectedId(proc.wallpaperIdx + 1, juce::dontSendNotification);
        wallpaperBox.onChange = [this] { proc.wallpaperIdx = wallpaperBox.getSelectedId() - 1; repaint(); };
        addChildComponent(wallpaperBox);
        loadWallpaperBtn.setButtonText("Choose Custom Wallpaper");
        loadWallpaperBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        loadWallpaperBtn.onClick = [this] { openPhotoChooser(true); };
        addChildComponent(loadWallpaperBtn);

        addChildComponent(flappyGame);

        // Attachments
        bypassAtt = std::make_unique<ButtonAtt>(proc.apvts, "bypass", bypassToggle);
        masterAtt = std::make_unique<SliderAtt>(proc.apvts, "master_db", masterSlider);
        wetAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_wet", wetSlider);
        dryAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_dry", drySlider);
        sizeAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_size", sizeSlider);
        dampAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_damp", dampSlider);
        widthAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_width", widthSlider);
        phoneFxAtt = std::make_unique<ButtonAtt>(proc.apvts, "phone_fx", phoneFxToggle);

        satOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "sat_on", satOnToggle);
        satDriveAtt = std::make_unique<SliderAtt>(proc.apvts, "sat_drive", satDriveSlider);
        satMixAtt = std::make_unique<SliderAtt>(proc.apvts, "sat_mix", satMixSlider);
        satModeAtt = std::make_unique<ComboAtt>(proc.apvts, "sat_mode", satModeBox);

        limOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "lim_on", limOnToggle);
        limThreshAtt = std::make_unique<SliderAtt>(proc.apvts, "lim_thresh", limThreshSlider);
        limCeilAtt = std::make_unique<SliderAtt>(proc.apvts, "lim_ceil", limCeilSlider);
        limRelAtt = std::make_unique<SliderAtt>(proc.apvts, "lim_rel", limRelSlider);

        bitOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "bit_on", bitOnToggle);
        bitDepthAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_depth", bitDepthSlider);
        bitRateAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_rate", bitRateSlider);
        bitMixAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_mix", bitMixSlider);

        delOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "del_on", delOnToggle);
        delPpAtt = std::make_unique<ButtonAtt>(proc.apvts, "del_pp", delPpToggle);
        delTimeAtt = std::make_unique<SliderAtt>(proc.apvts, "del_time", delTimeSlider);
        delFbAtt = std::make_unique<SliderAtt>(proc.apvts, "del_fb", delFbSlider);
        delMixAtt = std::make_unique<SliderAtt>(proc.apvts, "del_mix", delMixSlider);

        shpOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "shp_on", shpOnToggle);
        shpRateAtt = std::make_unique<ComboAtt>(proc.apvts, "shp_rate", shpRateBox);
        shpMixAtt = std::make_unique<SliderAtt>(proc.apvts, "shp_mix", shpMixSlider);

        eqOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "eq_on", eqOnToggle);
        selectEqBand(2);

        setScreen(CallIncoming);
        startTimerHz(30);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff050507));
        auto phone = getLocalBounds().reduced(10).toFloat();

        if (screen == Home)
        {
            if (proc.wallpaperIdx == 5 && customWallpaper.isValid())
            {
                juce::Path clip; clip.addRoundedRectangle(phone, 40.0f);
                g.saveState(); g.reduceClipRegion(clip);
                g.drawImage(customWallpaper, phone, juce::RectanglePlacement::fillDestination);
                g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillRect(phone);
                g.restoreState();
            }
            else
            {
                const juce::Colour c1s[5] = { juce::Colour(0xff1e1b4b), juce::Colour(0xff7c2d12), juce::Colour(0xff3b0764), juce::Colour(0xff064e3b), juce::Colour(0xff831843) };
                const juce::Colour c2s[5] = { juce::Colour(0xff0f172a), juce::Colour(0xffbe185d), juce::Colour(0xff0e7490), juce::Colour(0xff0f172a), juce::Colour(0xff312e81) };
                const int idx = juce::jlimit(0, 4, proc.wallpaperIdx);
                juce::ColourGradient wall(c1s[idx], phone.getTopLeft(), c2s[idx], phone.getBottomRight(), false);
                g.setGradientFill(wall);
                g.fillRoundedRectangle(phone, 40.0f);
            }
        }
        else
        {
            g.setColour(juce::Colour(0xff11131a));
            g.fillRoundedRectangle(phone, 40.0f);
        }

        // Titanium Bezel
        g.setColour(juce::Colour(0xff52525b));
        g.drawRoundedRectangle(phone, 40.0f, 3.5f);

        // Live Dynamic Island
        const bool bypassed = proc.apvts.getRawParameterValue("bypass")->load() > 0.5f;
        const bool hasAudio = std::max(proc.peakL.load(), proc.peakR.load()) > 0.01f;
        auto island = juce::Rectangle<float>(phone.getCentreX() - 56.0f, phone.getY() + 12.0f, 112.0f, 24.0f);
        g.setColour(juce::Colours::black);
        g.fillRoundedRectangle(island, 12.0f);
        if (bypassed)
        {
            g.setColour(juce::Colour(0xfff59e0b));
            g.setFont(juce::Font(9.5f, juce::Font::bold));
            g.drawText("AIRPLANE MODE", island.toNearestInt(), juce::Justification::centred);
        }
        else if (hasAudio)
        {
            g.setColour(juce::Colour(0xff22c55e));
            g.fillEllipse(island.getX() + 10.0f, island.getCentreY() - 3.5f, 7.0f, 7.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f));
            g.setFont(juce::Font(9.5f, juce::Font::bold));
            g.drawText("LIVE FX", island.withTrimmedLeft(14.0f).toNearestInt(), juce::Justification::centred);
        }

        // Status Bar
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(12.5f, juce::Font::bold));
        g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), 30, 20, 60, 20, juce::Justification::left);
        g.drawText(bypassed ? "OFF  100%" : "5G  100%", getWidth() - 108, 20, 76, 20, juce::Justification::right);

        if (screen == Home)
        {
            g.setColour(juce::Colours::white.withAlpha(0.12f));
            g.fillRoundedRectangle(26.0f, getHeight() - 135.0f, getWidth() - 52.0f, 84.0f, 26.0f);
        }
        else if (screen == CallIncoming || screen == CallAnswered || screen == CallDeclined)
        {
            const float cx = getWidth() * 0.5f;
            const float cy = (screen == CallIncoming) ? 235.0f : 140.0f;
            const float r = (screen == CallIncoming) ? 68.0f : 42.0f;

            if (screen == CallIncoming)
            {
                float pulse = 0.5f + 0.5f * std::sin(pulsePhase);
                g.setColour(juce::Colour(0xff22c55e).withAlpha(0.28f * (1.0f - pulse)));
                float pr = r + 10.0f + pulse * 28.0f;
                g.fillEllipse(cx - pr, cy - pr, pr * 2.0f, pr * 2.0f);
            }

            juce::Path clip; clip.addEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
            g.saveState(); g.reduceClipRegion(clip);
            if (callerImage.isValid())
                g.drawImage(callerImage, cx - r, cy - r, r * 2.0f, r * 2.0f, 0, 0, callerImage.getWidth(), callerImage.getHeight());
            else
            {
                g.setColour(juce::Colour(0xff334155)); g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
                g.setColour(juce::Colours::white); g.setFont(juce::Font(r * 0.7f, juce::Font::bold));
                g.drawText("JP", static_cast<int>(cx - r), static_cast<int>(cy - r), static_cast<int>(r * 2), static_cast<int>(r * 2), juce::Justification::centred);
            }
            g.restoreState();

            g.setColour(juce::Colour(0xff94a3b8)); g.setFont(juce::Font(13.0f));
            juce::String status = (screen == CallIncoming) ? "Incoming Call..." : (screen == CallAnswered) ? "Connected - Reverb Active" : "Declined - Dry Control";
            g.drawText(status, 24, static_cast<int>(cy + r + 8), getWidth() - 48, 20, juce::Justification::centred);
        }
        else if (screen == AppLim)
        {
            drawHeader(g, "BrickWall Limiter");
            float gr = juce::jlimit(0.0f, 24.0f, proc.currentGRDb.load());
            auto meterBg = juce::Rectangle<float>(40.0f, 155.0f, getWidth() - 80.0f, 24.0f);
            g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(meterBg, 6.0f);
            g.setColour(juce::Colour(0xffef4444)); g.fillRoundedRectangle(meterBg.withWidth((gr / 24.0f) * meterBg.getWidth()), 6.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::Font(12.0f, juce::Font::bold));
            g.drawText("GR: -" + juce::String(gr, 1) + " dB", meterBg.toNearestInt(), juce::Justification::centred);
        }
        else if (screen == AppEQ) drawHeader(g, "FreqTok EQ");
        else if (screen == AppSat) drawHeader(g, "DeepFry");
        else if (screen == AppBit) drawHeader(g, "PotatoFi");
        else if (screen == AppDel) drawHeader(g, "EchoGram");
        else if (screen == AppShp) drawHeader(g, "BeatBender (Draw!)");
        else if (screen == AppCandy) drawHeader(g, "CandyCam");
        else if (screen == AppPresets) drawHeader(g, "CloudVault Presets");
        else if (screen == AppSettings) drawHeader(g, "iSettings");
        else if (screen == AppFlappy) drawHeader(g, "FlappyPork");
    }

    void resized() override
    {
        homeBarBtn.setBounds(getWidth() / 2 - 65, getHeight() - 28, 130, 6);

        // Home Grid (3x3 + 2 in dock/row 4)
        const int w = 82, h = 98, sx = 46, dx = 108;
        appPhone.setBounds(sx, 90, w, h);
        appEq.setBounds(sx + dx, 90, w, h);
        appSat.setBounds(sx + dx * 2, 90, w, h);

        appLim.setBounds(sx, 205, w, h);
        appBit.setBounds(sx + dx, 205, w, h);
        appDel.setBounds(sx + dx * 2, 205, w, h);

        appShp.setBounds(sx, 320, w, h);
        appCandy.setBounds(sx + dx, 320, w, h);
        appPresets.setBounds(sx + dx * 2, 320, w, h);

        appSettings.setBounds(sx + 54, 435, w, h);
        appFlappy.setBounds(sx + 162, 435, w, h);

        // Incoming Call
        callerNameEditor.setBounds(40, 340, getWidth() - 80, 36);
        choosePhotoBtn.setBounds(60, 395, 125, 34); ringBtn.setBounds(205, 395, 125, 34);
        answerBtn.setBounds(50, 560, 130, 58); declineBtn.setBounds(210, 560, 130, 58);

        // Answered / Declined
        wetLabel.setBounds(135, 220, 120, 20); wetSlider.setBounds(120, 240, 150, 150);
        sizeLabel.setBounds(35, 415, 100, 20); sizeSlider.setBounds(35, 435, 100, 100);
        dampLabel.setBounds(145, 415, 100, 20); dampSlider.setBounds(145, 435, 100, 100);
        widthLabel.setBounds(255, 415, 100, 20); widthSlider.setBounds(255, 435, 100, 100);

        dryLabel.setBounds(135, 230, 120, 20); drySlider.setBounds(120, 250, 150, 150);
        phoneFxToggle.setBounds(90, 440, 210, 32);
        hangUpBtn.setBounds(getWidth() / 2 - 75, 585, 150, 48);

        // DeepFry
        satOnToggle.setBounds(125, 105, 150, 28); satModeBox.setBounds(120, 150, 150, 32);
        satDriveLabel.setBounds(45, 235, 130, 20); satDriveSlider.setBounds(45, 260, 130, 130);
        satMixLabel.setBounds(215, 235, 130, 20); satMixSlider.setBounds(215, 260, 130, 130);

        // BrickWall
        limOnToggle.setBounds(125, 105, 150, 28);
        limThreshLabel.setBounds(45, 220, 130, 20); limThreshSlider.setBounds(45, 245, 130, 130);
        limCeilLabel.setBounds(215, 220, 130, 20); limCeilSlider.setBounds(215, 245, 130, 130);
        limRelLabel.setBounds(130, 410, 130, 20); limRelSlider.setBounds(130, 435, 130, 130);

        // PotatoFi
        bitOnToggle.setBounds(125, 105, 150, 28);
        bitDepthLabel.setBounds(45, 190, 130, 20); bitDepthSlider.setBounds(45, 215, 130, 130);
        bitRateLabel.setBounds(215, 190, 130, 20); bitRateSlider.setBounds(215, 215, 130, 130);
        bitMixLabel.setBounds(130, 380, 130, 20); bitMixSlider.setBounds(130, 405, 130, 130);

        // EchoGram
        delOnToggle.setBounds(125, 105, 150, 28); delPpToggle.setBounds(125, 140, 160, 28);
        delTimeLabel.setBounds(45, 205, 130, 20); delTimeSlider.setBounds(45, 230, 130, 130);
        delFbLabel.setBounds(215, 205, 130, 20); delFbSlider.setBounds(215, 230, 130, 130);
        delMixLabel.setBounds(130, 395, 130, 20); delMixSlider.setBounds(130, 420, 130, 130);

        // BeatBender
        shpOnToggle.setBounds(120, 102, 160, 26);
        shaperGraph.setBounds(28, 138, getWidth() - 56, 215);
        shpPresetBox.setBounds(34, 370, 175, 32);
        shpRateBox.setBounds(222, 370, 134, 32);
        shpMixLabel.setBounds(130, 430, 130, 20); shpMixSlider.setBounds(130, 452, 130, 130);

        // FreqTok EQ
        eqOnToggle.setBounds(115, 100, 170, 26);
        eqGraph.setBounds(26, 138, getWidth() - 52, 245);
        eqTypeBox.setBounds(120, 400, 150, 30);
        eqFreqLabel.setBounds(35, 455, 100, 20); eqFreqSlider.setBounds(35, 475, 100, 100);
        eqGainLabel.setBounds(145, 455, 100, 20); eqGainSlider.setBounds(145, 475, 100, 100);
        eqQLabel.setBounds(255, 455, 100, 20); eqQSlider.setBounds(255, 475, 100, 100);

        // CandyCam
        candyModeBox.setBounds(85, 108, 220, 32);
        candyCam.setBounds(28, 158, getWidth() - 56, 460);

        // CloudVault
        for (int i = 0; i < 6; ++i)
            factoryPresetBtns[i].setBounds(45, 118 + i * 54, getWidth() - 90, 42);
        savePresetBtn.setBounds(45, 470, 142, 44);
        loadPresetBtn.setBounds(203, 470, 142, 44);
        presetStatusLbl.setBounds(30, 535, getWidth() - 60, 26);

        // iSettings
        bypassToggle.setBounds(75, 115, 250, 30);
        masterLabel.setBounds(130, 175, 130, 20); masterSlider.setBounds(130, 198, 130, 130);
        wallpaperBox.setBounds(75, 365, 240, 34);
        loadWallpaperBtn.setBounds(75, 420, 240, 38);

        // FlappyPork
        flappyGame.setBounds(28, 105, getWidth() - 56, getHeight() - 165);
    }

private:
    void drawHeader(juce::Graphics& g, const juce::String& title)
    {
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(20.0f, juce::Font::bold));
        g.drawText(title, 24, 62, getWidth() - 48, 28, juce::Justification::centred);
    }

    void timerCallback() override
    {
        pulsePhase += 0.12f;
        if (screen == Home)
        {
            appPhone.isActiveDot = proc.apvts.getRawParameterValue("rev_wet")->load() > 0.01f;
            appEq.isActiveDot = proc.apvts.getRawParameterValue("eq_on")->load() > 0.5f;
            appSat.isActiveDot = proc.apvts.getRawParameterValue("sat_on")->load() > 0.5f;
            appLim.isActiveDot = proc.apvts.getRawParameterValue("lim_on")->load() > 0.5f;
            appBit.isActiveDot = proc.apvts.getRawParameterValue("bit_on")->load() > 0.5f;
            appDel.isActiveDot = proc.apvts.getRawParameterValue("del_on")->load() > 0.5f;
            appShp.isActiveDot = proc.apvts.getRawParameterValue("shp_on")->load() > 0.5f;
            repaint();
        }
        else if (screen == AppEQ) { eqGraph.updateSpectrum(); eqGraph.repaint(); }
        else if (screen == AppShp) { shaperGraph.repaint(); }
        else if (screen == AppCandy) { candyCam.updateData(); }
        else if (screen == AppFlappy) { flappyGame.tick(); }
        else { repaint(); }
    }

    void setScreen(Screen s)
    {
        screen = s;
        const bool isHome = (s == Home), isInc = (s == CallIncoming), isAns = (s == CallAnswered), isDec = (s == CallDeclined);
        const bool isEQ = (s == AppEQ), isSat = (s == AppSat), isLim = (s == AppLim), isBit = (s == AppBit);
        const bool isDel = (s == AppDel), isShp = (s == AppShp), isCandy = (s == AppCandy);
        const bool isPre = (s == AppPresets), isSet = (s == AppSettings), isFlap = (s == AppFlappy);

        appPhone.setVisible(isHome); appEq.setVisible(isHome); appSat.setVisible(isHome); appLim.setVisible(isHome);
        appBit.setVisible(isHome); appDel.setVisible(isHome); appShp.setVisible(isHome); appCandy.setVisible(isHome);
        appPresets.setVisible(isHome); appSettings.setVisible(isHome); appFlappy.setVisible(isHome);

        callerNameEditor.setVisible(isInc); choosePhotoBtn.setVisible(isInc); ringBtn.setVisible(isInc);
        answerBtn.setVisible(isInc); declineBtn.setVisible(isInc);

        wetSlider.setVisible(isAns); wetLabel.setVisible(isAns);
        sizeSlider.setVisible(isAns); sizeLabel.setVisible(isAns);
        dampSlider.setVisible(isAns); dampLabel.setVisible(isAns);
        widthSlider.setVisible(isAns); widthLabel.setVisible(isAns);

        drySlider.setVisible(isDec); dryLabel.setVisible(isDec); phoneFxToggle.setVisible(isDec);
        hangUpBtn.setVisible(isAns || isDec);

        satOnToggle.setVisible(isSat); satModeBox.setVisible(isSat);
        satDriveSlider.setVisible(isSat); satDriveLabel.setVisible(isSat);
        satMixSlider.setVisible(isSat); satMixLabel.setVisible(isSat);

        limOnToggle.setVisible(isLim);
        limThreshSlider.setVisible(isLim); limThreshLabel.setVisible(isLim);
        limCeilSlider.setVisible(isLim); limCeilLabel.setVisible(isLim);
        limRelSlider.setVisible(isLim); limRelLabel.setVisible(isLim);

        bitOnToggle.setVisible(isBit);
        bitDepthSlider.setVisible(isBit); bitDepthLabel.setVisible(isBit);
        bitRateSlider.setVisible(isBit); bitRateLabel.setVisible(isBit);
        bitMixSlider.setVisible(isBit); bitMixLabel.setVisible(isBit);

        delOnToggle.setVisible(isDel); delPpToggle.setVisible(isDel);
        delTimeSlider.setVisible(isDel); delTimeLabel.setVisible(isDel);
        delFbSlider.setVisible(isDel); delFbLabel.setVisible(isDel);
        delMixSlider.setVisible(isDel); delMixLabel.setVisible(isDel);

        shpOnToggle.setVisible(isShp); shaperGraph.setVisible(isShp); shpPresetBox.setVisible(isShp);
        shpRateBox.setVisible(isShp); shpMixSlider.setVisible(isShp); shpMixLabel.setVisible(isShp);

        eqOnToggle.setVisible(isEQ); eqGraph.setVisible(isEQ); eqTypeBox.setVisible(isEQ);
        eqFreqSlider.setVisible(isEQ); eqFreqLabel.setVisible(isEQ);
        eqGainSlider.setVisible(isEQ); eqGainLabel.setVisible(isEQ);
        eqQSlider.setVisible(isEQ); eqQLabel.setVisible(isEQ);

        candyCam.setVisible(isCandy); candyModeBox.setVisible(isCandy);

        for (auto& b : factoryPresetBtns) b.setVisible(isPre);
        savePresetBtn.setVisible(isPre); loadPresetBtn.setVisible(isPre); presetStatusLbl.setVisible(isPre);

        bypassToggle.setVisible(isSet); masterSlider.setVisible(isSet); masterLabel.setVisible(isSet);
        wallpaperBox.setVisible(isSet); loadWallpaperBtn.setVisible(isSet);

        flappyGame.setVisible(isFlap);
        repaint();
    }

    void selectEqBand(int b)
    {
        eqFreqAtt.reset(); eqGainAtt.reset(); eqQAtt.reset(); eqTypeAtt.reset();
        eqFreqAtt = std::make_unique<SliderAtt>(proc.apvts, "eq_f" + juce::String(b), eqFreqSlider);
        eqGainAtt = std::make_unique<SliderAtt>(proc.apvts, "eq_g" + juce::String(b), eqGainSlider);
        eqQAtt = std::make_unique<SliderAtt>(proc.apvts, "eq_q" + juce::String(b), eqQSlider);
        eqTypeAtt = std::make_unique<ComboAtt>(proc.apvts, "eq_t" + juce::String(b), eqTypeBox);
    }

    void openPhotoChooser(bool isWallpaper)
    {
        fileChooser = std::make_unique<juce::FileChooser>(isWallpaper ? "Choose Wallpaper" : "Choose Caller Photo", juce::File(), "*.png;*.jpg;*.jpeg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, isWallpaper](const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f.existsAsFile())
                {
                    if (isWallpaper)
                    {
                        proc.wallpaperPath = f.getFullPathName();
                        customWallpaper = juce::ImageFileFormat::loadFrom(f);
                        proc.wallpaperIdx = 5;
                        wallpaperBox.setSelectedId(6, juce::dontSendNotification);
                    }
                    else
                    {
                        proc.callerImagePath = f.getFullPathName();
                        callerImage = juce::ImageFileFormat::loadFrom(f);
                    }
                    repaint();
                }
            });
    }

    void savePresetToFile()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Save PhoneVerb Preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.pvpreset");
        fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f != juce::File())
                {
                    auto target = f.withFileExtension(".pvpreset");
                    if (auto xml = proc.apvts.copyState().createXml())
                    {
                        xml->writeTo(target);
                        presetStatusLbl.setText("Saved: " + target.getFileName(), juce::dontSendNotification);
                    }
                }
            });
    }

    void loadPresetFromFile()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Load PhoneVerb Preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.pvpreset");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f.existsAsFile())
                {
                    if (auto xml = juce::XmlDocument::parse(f))
                    {
                        if (xml->hasTagName(proc.apvts.state.getType()))
                        {
                            proc.apvts.replaceState(juce::ValueTree::fromXml(*xml));
                            presetStatusLbl.setText("Loaded: " + f.getFileName(), juce::dontSendNotification);
                        }
                    }
                }
            });
    }

    PhoneVerbAudioProcessor& proc;
    Screen screen = CallIncoming;
    float pulsePhase = 0.0f;
    juce::Image callerImage, customWallpaper;
    std::unique_ptr<juce::FileChooser> fileChooser;

    AppIconButton appPhone, appEq, appSat, appLim, appBit, appDel, appShp, appCandy, appPresets, appSettings, appFlappy;
    juce::TextButton homeBarBtn;

    juce::TextEditor callerNameEditor;
    juce::TextButton choosePhotoBtn, ringBtn, answerBtn, declineBtn, hangUpBtn;

    juce::Slider wetSlider, drySlider, sizeSlider, dampSlider, widthSlider;
    juce::Label wetLabel, dryLabel, sizeLabel, dampLabel, widthLabel;
    juce::ToggleButton phoneFxToggle;

    juce::ToggleButton satOnToggle; juce::ComboBox satModeBox;
    juce::Slider satDriveSlider, satMixSlider; juce::Label satDriveLabel, satMixLabel;

    juce::ToggleButton limOnToggle;
    juce::Slider limThreshSlider, limCeilSlider, limRelSlider; juce::Label limThreshLabel, limCeilLabel, limRelLabel;

    juce::ToggleButton bitOnToggle;
    juce::Slider bitDepthSlider, bitRateSlider, bitMixSlider; juce::Label bitDepthLabel, bitRateLabel, bitMixLabel;

    juce::ToggleButton delOnToggle, delPpToggle;
    juce::Slider delTimeSlider, delFbSlider, delMixSlider; juce::Label delTimeLabel, delFbLabel, delMixLabel;

    juce::ToggleButton shpOnToggle; ShaperGraphComponent shaperGraph;
    juce::ComboBox shpPresetBox, shpRateBox; juce::Slider shpMixSlider; juce::Label shpMixLabel;

    juce::ToggleButton eqOnToggle; EQGraphComponent eqGraph; juce::ComboBox eqTypeBox;
    juce::Slider eqFreqSlider, eqGainSlider, eqQSlider; juce::Label eqFreqLabel, eqGainLabel, eqQLabel;

    CandyCamComponent candyCam; juce::ComboBox candyModeBox;

    std::array<juce::TextButton, 6> factoryPresetBtns;
    juce::TextButton savePresetBtn, loadPresetBtn; juce::Label presetStatusLbl;

    juce::ToggleButton bypassToggle; juce::Slider masterSlider; juce::Label masterLabel;
    juce::ComboBox wallpaperBox; juce::TextButton loadWallpaperBtn;

    FlappyPorkGame flappyGame;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<ButtonAtt> bypassAtt, phoneFxAtt, satOnAtt, limOnAtt, bitOnAtt, delOnAtt, delPpAtt, shpOnAtt, eqOnAtt;
    std::unique_ptr<SliderAtt> masterAtt, wetAtt, dryAtt, sizeAtt, dampAtt, widthAtt;
    std::unique_ptr<SliderAtt> satDriveAtt, satMixAtt, limThreshAtt, limCeilAtt, limRelAtt, bitDepthAtt, bitRateAtt, bitMixAtt;
    std::unique_ptr<SliderAtt> delTimeAtt, delFbAtt, delMixAtt, shpMixAtt, eqFreqAtt, eqGainAtt, eqQAtt;
    std::unique_ptr<ComboAtt> satModeAtt, shpRateAtt, eqTypeAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessorEditor)
};

juce::AudioProcessorEditor* PhoneVerbAudioProcessor::createEditor() { return new PhoneVerbAudioProcessorEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PhoneVerbAudioProcessor(); }
