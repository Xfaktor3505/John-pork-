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
    double z1[2] = { 0.0, 0.0 }, z2[2] = { 0.0, 0.0 };

    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

    void update(int type, double sampleRate, double freq, double q, double gainDb)
    {
        if (sampleRate <= 0.0) return;
        freq = juce::jlimit(20.0, sampleRate * 0.45, freq);
        q = juce::jlimit(0.1, 18.0, q);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
        const double cosW0 = std::cos(w0), sinW0 = std::sin(w0);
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
                a2 = (A + 1.0) + (A - 1.0) * cosW0 - beta; break;
            }
            case HighShelf:
            {
                const double beta = 2.0 * std::sqrt(A) * alpha;
                b0 = A * ((A + 1.0) + (A - 1.0) * cosW0 + beta);
                b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosW0);
                b2 = A * ((A + 1.0) + (A - 1.0) * cosW0 - beta);
                a0 = (A + 1.0) - (A - 1.0) * cosW0 + beta;
                a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosW0);
                a2 = (A + 1.0) - (A - 1.0) * cosW0 - beta; break;
            }
            default:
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
        scopeL.fill(0.0f); scopeR.fill(0.0f);
        loadShaperPreset(0);
    }

    void loadShaperPreset(int mode)
    {
        for (int i = 0; i < ShaperPoints; ++i)
        {
            const float ph = static_cast<float>(i) / static_cast<float>(ShaperPoints - 1);
            float val = 1.0f;
            if (mode == 0) val = std::pow(ph, 0.55f);
            else if (mode == 1) val = (std::fmod(ph * 4.0f, 1.0f) < 0.5f) ? 1.0f : 0.05f;
            else if (mode == 2) val = (std::fmod(ph * 2.0f, 1.0f) < 0.65f) ? 1.0f : 0.0f;
            else if (mode == 3) val = ph * ph;
            else if (mode == 4) val = (std::fmod(ph * 8.0f, 1.0f) < 0.45f) ? 1.0f : 0.08f;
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
        return shaperCurve[idx0].load(std::memory_order_relaxed) * (1.0f - frac)
             + shaperCurve[idx1].load(std::memory_order_relaxed) * frac;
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

        instaLow.reset(); instaHigh.reset();
        ozLow.reset(); ozHigh.reset();

        const int maxDelay = static_cast<int>(sampleRate * 2.5) + 32;
        delayBuf[0].assign(maxDelay, 0.0f); delayBuf[1].assign(maxDelay, 0.0f);
        delayWriteIdx = 0;

        smBuf[0].assign(maxDelay, 0.0f); smBuf[1].assign(maxDelay, 0.0f);
        smWriteIdx = 0; smLfoPhase = 0.0;

        const int maxHalf = static_cast<int>(sampleRate * 4.0) + 32;
        htBuf[0].assign(maxHalf, 0.0f); htBuf[1].assign(maxHalf, 0.0f);
        htWriteIdx = 0; htReadPos = 0.0; htLoopCounter = 0;

        rvoxEnv = 0.0f; rvoxGateEnv = 1.0f;
        crushCounter = 0; crushHold[0] = crushHold[1] = 0.0f;
        ringPhase1 = ringPhase2 = ringCadence = shaperPhase = 0.0;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override
    {
        const auto& out = layouts.getMainOutputChannelSet();
        if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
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
            rvoxGRDb.store(0.0f);
            return;
        }

        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    if (*b > 20.0) bpm = *b;

        // 1. Update EQ & Shelf filters
        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;
        if (eqOn)
        {
            for (int b = 0; b < 5; ++b)
                eqFilters[b].update(static_cast<int>(apvts.getRawParameterValue("eq_t" + juce::String(b))->load()),
                                    currentSampleRate,
                                    apvts.getRawParameterValue("eq_f" + juce::String(b))->load(),
                                    apvts.getRawParameterValue("eq_q" + juce::String(b))->load(),
                                    apvts.getRawParameterValue("eq_g" + juce::String(b))->load());
        }

        // InstaMix (Soundgoodizer: 0..75 scrolls)
        const float instaAmt = juce::jlimit(0.0f, 1.0f, apvts.getRawParameterValue("insta_scroll")->load() / 75.0f);
        if (instaAmt > 0.001f)
        {
            instaLow.update(BiquadFilter::LowShelf, currentSampleRate, 115.0, 0.7, instaAmt * 4.5);
            instaHigh.update(BiquadFilter::HighShelf, currentSampleRate, 7500.0, 0.7, instaAmt * 4.0);
        }

        // iMaster (Ozone)
        const bool ozOn = apvts.getRawParameterValue("oz_on")->load() > 0.5f;
        const float ozMaxDb = apvts.getRawParameterValue("oz_max")->load();
        const float ozWidth = apvts.getRawParameterValue("oz_width")->load();
        const float ozExcite = apvts.getRawParameterValue("oz_excite")->load();
        const float ozPunch = apvts.getRawParameterValue("oz_punch")->load();
        if (ozOn)
        {
            ozLow.update(BiquadFilter::LowShelf, currentSampleRate, 90.0, 0.8, ozPunch * 6.0);
            ozHigh.update(BiquadFilter::HighShelf, currentSampleRate, 6000.0, 0.7, ozExcite * 5.0);
        }

        // R-Pork (Waves R-Vox)
        const bool rvoxOn = apvts.getRawParameterValue("rvox_on")->load() > 0.5f;
        const float rvoxGateThresh = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gate")->load());
        const float rvoxCompDb = apvts.getRawParameterValue("rvox_comp")->load(); // 0 to -30
        const float rvoxCompThresh = juce::Decibels::decibelsToGain(rvoxCompDb);
        const float rvoxOutGain = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gain")->load());
        const float rvoxMakeup = juce::Decibels::decibelsToGain(-rvoxCompDb * 0.55f);

        // HalfBaked (HalfTime)
        const bool htOn = apvts.getRawParameterValue("ht_on")->load() > 0.5f;
        const float htMix = apvts.getRawParameterValue("ht_mix")->load();
        const int htLoopIdx = static_cast<int>(apvts.getRawParameterValue("ht_loop")->load());
        const double htBeats[3] = { 1.0, 2.0, 4.0 }; // 1/4, 1/2, 1 Bar
        const int htBufLen = static_cast<int>(htBuf[0].size());
        const int htLoopSamples = juce::jlimit(512, std::max(513, htBufLen - 64),
                                               static_cast<int>((60.0 / bpm) * htBeats[juce::jlimit(0, 2, htLoopIdx)] * currentSampleRate));

        // SuperPork (Valhalla Supermassive)
        const bool smOn = apvts.getRawParameterValue("sm_on")->load() > 0.5f;
        const float smMix = apvts.getRawParameterValue("sm_mix")->load();
        const float smDelayMs = apvts.getRawParameterValue("sm_delay")->load();
        const float smWarp = apvts.getRawParameterValue("sm_warp")->load();
        const float smFb = apvts.getRawParameterValue("sm_fb")->load();
        const int smBufLen = static_cast<int>(smBuf[0].size());

        // Existing FX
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
        const int delBufLen = static_cast<int>(delayBuf[0].size());
        const int delSamples = juce::jlimit(1, std::max(1, delBufLen - 2), static_cast<int>(delMs * 0.001 * currentSampleRate));

        const bool phoneFxOn = apvts.getRawParameterValue("phone_fx")->load() > 0.5f;
        const bool ringOn = ringtonePlaying.load();

        float maxRvoxGR = 0.0f;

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

            float s[2] = { buffer.getSample(0, i) + ringSample,
                           (numCh > 1 ? buffer.getSample(1, i) : buffer.getSample(0, i)) + ringSample };

            // 1. HalfBaked (HalfTime 0.5x pitch/time buffer)
            if (htBufLen > 0)
            {
                htBuf[0][htWriteIdx] = s[0];
                htBuf[1][htWriteIdx] = s[1];

                if (htOn)
                {
                    const int r0 = static_cast<int>(htReadPos) % htBufLen;
                    const int r1 = (r0 + 1) % htBufLen;
                    const float frac = static_cast<float>(htReadPos - std::floor(htReadPos));
                    float hL = htBuf[0][r0] * (1.0f - frac) + htBuf[0][r1] * frac;
                    float hR = htBuf[1][r0] * (1.0f - frac) + htBuf[1][r1] * frac;

                    // Smooth fade at loop edges
                    float env = 1.0f;
                    const int fade = 128;
                    if (htLoopCounter < fade) env = static_cast<float>(htLoopCounter) / fade;
                    else if (htLoopCounter > htLoopSamples - fade) env = static_cast<float>(htLoopSamples - htLoopCounter) / fade;
                    env = juce::jlimit(0.0f, 1.0f, env);

                    s[0] = s[0] * (1.0f - htMix) + (hL * env) * htMix;
                    s[1] = s[1] * (1.0f - htMix) + (hR * env) * htMix;
                }

                htWriteIdx = (htWriteIdx + 1) % htBufLen;
                htReadPos += 0.5;
                if (htReadPos >= htBufLen) htReadPos -= htBufLen;
                if (++htLoopCounter >= htLoopSamples)
                {
                    htLoopCounter = 0;
                    htReadPos = static_cast<double>((htWriteIdx - htLoopSamples + htBufLen) % htBufLen);
                }
            }

            // 2. FreqTok EQ
            if (eqOn)
                for (int ch = 0; ch < 2; ++ch)
                    for (int b = 0; b < 5; ++b) s[ch] = eqFilters[b].process(ch, s[ch]);

            // 3. R-Pork (Waves R-Vox copy)
            if (rvoxOn)
            {
                const float peak = std::max(std::abs(s[0]), std::abs(s[1]));
                rvoxEnv = (peak > rvoxEnv) ? (rvoxEnv * 0.92f + peak * 0.08f) : (rvoxEnv * 0.9992f + peak * 0.0008f);
                const float gateTarget = (rvoxEnv < rvoxGateThresh) ? 0.02f : 1.0f;
                rvoxGateEnv = rvoxGateEnv * 0.995f + gateTarget * 0.005f;

                float compGain = 1.0f;
                if (rvoxEnv > rvoxCompThresh && rvoxCompThresh > 0.0001f)
                {
                    const float ratio = 4.0f;
                    const float overDb = juce::Decibels::gainToDecibels(rvoxEnv / rvoxCompThresh);
                    const float grDb = overDb * (1.0f - 1.0f / ratio);
                    compGain = juce::Decibels::decibelsToGain(-grDb);
                    maxRvoxGR = std::max(maxRvoxGR, grDb);
                }
                const float total = rvoxGateEnv * compGain * rvoxMakeup * rvoxOutGain;
                s[0] = std::tanh(s[0] * total);
                s[1] = std::tanh(s[1] * total);
            }

            // 4. PotatoFi, DeepFry, PhoneFX, BeatBender
            for (int ch = 0; ch < 2; ++ch)
            {
                if (bitOn)
                {
                    if (updateCrush) crushHold[ch] = std::round(s[ch] * levels) / std::max(1.0f, levels);
                    s[ch] = s[ch] * (1.0f - bitMix) + crushHold[ch] * bitMix;
                }
                if (satOn)
                {
                    const float dryS = s[ch];
                    float wetS = s[ch] * (1.0f + satDrive * 14.0f);
                    if (satMode == 0) wetS = std::tanh(wetS);
                    else if (satMode == 1) wetS = (wetS >= 0.0f) ? std::tanh(wetS * 1.2f) : (wetS / (1.0f + std::abs(wetS)));
                    else wetS = juce::jlimit(-0.85f, 0.85f, std::tanh(wetS * 2.5f) * 1.25f);
                    s[ch] = dryS * (1.0f - satMix) + wetS * satMix;
                }
                if (phoneFxOn)
                {
                    s[ch] = std::tanh(phoneLP.process(ch, phoneHP.process(ch, s[ch])) * 1.8f) * 0.85f;
                }
                s[ch] *= shpGain;
            }

            // 5. EchoGram (Delay)
            if (delOn && delBufLen > 0)
            {
                int rIdx = (delayWriteIdx - delSamples + delBufLen) % delBufLen;
                const float dL = delayBuf[0][rIdx], dR = delayBuf[1][rIdx];
                delayBuf[0][delayWriteIdx] = s[0] + (delPingPong ? dR : dL) * delFb;
                delayBuf[1][delayWriteIdx] = s[1] + (delPingPong ? dL : dR) * delFb;
                s[0] = s[0] * (1.0f - delMix) + dL * delMix;
                s[1] = s[1] * (1.0f - delMix) + dR * delMix;
                delayWriteIdx = (delayWriteIdx + 1) % delBufLen;
            }

            // 6. SuperPork (Valhalla Supermassive 4-tap modulated cloud)
            if (smOn && smBufLen > 0)
            {
                smLfoPhase += 2.0 * juce::MathConstants<double>::pi * 0.45 / currentSampleRate;
                if (smLfoPhase > 6.2831853) smLfoPhase -= 6.2831853;
                const float lfo = static_cast<float>(std::sin(smLfoPhase)) * 18.0f * (0.2f + smWarp);
                const float base = smDelayMs * 0.001f * static_cast<float>(currentSampleRate);
                const float mults[4] = { 1.0f, 1.37f + smWarp * 0.4f, 1.81f + smWarp * 0.7f, 2.29f + smWarp * 0.9f };

                float sumL = 0.0f, sumR = 0.0f;
                for (int t = 0; t < 4; ++t)
                {
                    const int d = juce::jlimit(1, smBufLen - 2, static_cast<int>(base * mults[t] + ((t % 2 == 0) ? lfo : -lfo)));
                    const int rIdx = (smWriteIdx - d + smBufLen) % smBufLen;
                    sumL += smBuf[0][rIdx];
                    sumR += smBuf[1][rIdx];
                }
                sumL *= 0.25f; sumR *= 0.25f;
                smBuf[0][smWriteIdx] = std::tanh(s[0] + sumR * smFb);
                smBuf[1][smWriteIdx] = std::tanh(s[1] + sumL * smFb);
                smWriteIdx = (smWriteIdx + 1) % smBufLen;

                s[0] = s[0] * (1.0f - smMix) + sumL * smMix;
                s[1] = s[1] * (1.0f - smMix) + sumR * smMix;
            }

            // 7. InstaMix (Soundgoodizer: 0..75 Doomscrolls)
            if (instaAmt > 0.001f)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    float g = instaHigh.process(ch, instaLow.process(ch, s[ch]));
                    g = std::tanh(g * (1.0f + instaAmt * 1.4f)) / (1.0f + instaAmt * 0.35f);
                    s[ch] = s[ch] * (1.0f - instaAmt * 0.75f) + g * (instaAmt * 0.75f);
                }
                const float mid = 0.5f * (s[0] + s[1]);
                const float side = 0.5f * (s[0] - s[1]) * (1.0f + instaAmt * 0.35f);
                s[0] = mid + side; s[1] = mid - side;
            }

            // 8. iMaster (Ozone-style Maximizer + Imager + Exciter + Punch)
            if (ozOn)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    s[ch] = ozHigh.process(ch, ozLow.process(ch, s[ch]));
                    if (ozExcite > 0.01f)
                        s[ch] = s[ch] + ozExcite * 0.22f * std::tanh(s[ch] * 3.5f);
                }
                const float mid = 0.5f * (s[0] + s[1]);
                const float side = 0.5f * (s[0] - s[1]) * ozWidth;
                const float drive = juce::Decibels::decibelsToGain(ozMaxDb);
                s[0] = std::tanh((mid + side) * drive) * 0.96f;
                s[1] = std::tanh((mid - side) * drive) * 0.96f;
            }

            buffer.setSample(0, i, s[0] * masterGain);
            if (numCh > 1) buffer.setSample(1, i, s[1] * masterGain);
        }

        rvoxGRDb.store(maxRvoxGR);

        // PorkCall Reverb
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

        uiShaperPhase.store(static_cast<float>(shaperPhase));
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
            pL = std::max(pL, std::abs(l)); pR = std::max(pR, std::abs(r));
            scopeL[wIdx] = l; scopeR[wIdx] = r;
            wIdx = (wIdx + 1) & (SimpleFFT512::N - 1);
        }
        scopeWriteIdx.store(wIdx, std::memory_order_release);
        peakL.store(pL, std::memory_order_relaxed); peakR.store(pR, std::memory_order_relaxed);
    }

    void copyLatestScope(float* destL, float* destR) const
    {
        const int idx = scopeWriteIdx.load(std::memory_order_acquire);
        for (int i = 0; i < SimpleFFT512::N; ++i)
        {
            const int p = (idx + i) & (SimpleFFT512::N - 1);
            destL[i] = scopeL[p]; destR[i] = scopeR[p];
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
        setP("bypass", 0.0f); setP("master_db", 0.0f); setP("insta_scroll", 0.0f);
        setP("rev_wet", 0.0f); setP("rev_dry", 0.85f); setP("phone_fx", 0.0f);
        setP("sat_on", 0.0f); setP("bit_on", 0.0f); setP("del_on", 0.0f); setP("shp_on", 0.0f);
        setP("rvox_on", 0.0f); setP("oz_on", 0.0f); setP("ht_on", 0.0f); setP("sm_on", 0.0f);

        if (idx == 1) { setP("rev_wet", 0.42f); setP("phone_fx", 1.0f); setP("del_on", 1.0f); }
        else if (idx == 2) { setP("insta_scroll", 75.0f); setP("oz_on", 1.0f); setP("oz_max", 6.0f); }
        else if (idx == 3) { setP("ht_on", 1.0f); setP("ht_mix", 0.85f); setP("sm_on", 1.0f); setP("sm_mix", 0.45f); }
        else if (idx == 4) { setP("rvox_on", 1.0f); setP("rvox_comp", -14.0f); setP("del_on", 1.0f); setP("del_mix", 0.2f); }
        else if (idx == 5) { setP("sat_on", 1.0f); setP("sat_mode", 2.0f); setP("sat_drive", 0.8f); setP("bit_on", 1.0f); }
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "PhoneVerb"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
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
    juce::String callerName = "John Pork", callerImagePath, wallpaperPath;
    int wallpaperIdx = 0;
    std::atomic<bool> ringtonePlaying { false };
    std::atomic<float> rvoxGRDb { 0.0f }, uiShaperPhase { 0.0f }, peakL { 0.0f }, peakR { 0.0f };
    std::array<std::atomic<float>, ShaperPoints> shaperCurve;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
    {
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
        p.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Airplane Mode", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("master_db", "Master", -24.0f, 12.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("insta_scroll", "InstaMix Scroll", 0.0f, 75.0f, 0.0f));

        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_wet", "Wet", 0.0f, 1.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_dry", "Dry", 0.0f, 1.0f, 0.85f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_size", "Size", 0.0f, 1.0f, 0.65f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_damp", "Damp", 0.0f, 1.0f, 0.4f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_width", "Width", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("phone_fx", "Phone FX", false));

        // R-Pork (Waves R-Vox)
        p.push_back(std::make_unique<juce::AudioParameterBool>("rvox_on", "R-Pork On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_gate", "Gate", -60.0f, 0.0f, -60.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_comp", "Comp", -30.0f, 0.0f, -8.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_gain", "Gain", -24.0f, 12.0f, 0.0f));

        // iMaster (Ozone)
        p.push_back(std::make_unique<juce::AudioParameterBool>("oz_on", "iMaster On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_max", "Maximizer", 0.0f, 18.0f, 3.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_width", "Imager", 0.0f, 2.0f, 1.15f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_excite", "Exciter", 0.0f, 1.0f, 0.25f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_punch", "Bass Punch", 0.0f, 1.0f, 0.2f));

        // HalfBaked (HalfTime)
        p.push_back(std::make_unique<juce::AudioParameterBool>("ht_on", "HalfBaked On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ht_mix", "Half Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("ht_loop", "Loop", juce::StringArray{ "1/4 Note", "1/2 Note", "1 Bar" }, 1));

        // SuperPork (Valhalla Supermassive)
        p.push_back(std::make_unique<juce::AudioParameterBool>("sm_on", "SuperPork On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_mix", "Mix", 0.0f, 1.0f, 0.45f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_delay", "Delay (ms)", 20.0f, 500.0f, 180.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_warp", "Warp", 0.0f, 1.0f, 0.6f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_fb", "Feedback", 0.0f, 0.92f, 0.72f));

        // DeepFry, PotatoFi, EchoGram, BeatBender
        p.push_back(std::make_unique<juce::AudioParameterBool>("sat_on", "Sat On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_drive", "Drive", 0.0f, 1.0f, 0.35f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_mix", "Sat Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("sat_mode", "Sat Mode", juce::StringArray{ "Tape", "Tube", "Fuzz" }, 0));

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
        p.push_back(std::make_unique<juce::AudioParameterChoice>("shp_rate", "Rate", juce::StringArray{ "1 Bar", "1/2 Note", "1/4 Note", "1/8 Note" }, 2));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("shp_mix", "Shaper Mix", 0.0f, 1.0f, 1.0f));

        // FreqTok EQ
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
    BiquadFilter phoneHP, phoneLP, instaLow, instaHigh, ozLow, ozHigh;
    std::vector<float> delayBuf[2], smBuf[2], htBuf[2];
    int delayWriteIdx = 0, smWriteIdx = 0, htWriteIdx = 0, htLoopCounter = 0, crushCounter = 0;
    double htReadPos = 0.0, smLfoPhase = 0.0, ringPhase1 = 0.0, ringPhase2 = 0.0, ringCadence = 0.0, shaperPhase = 0.0;
    float rvoxEnv = 0.0f, rvoxGateEnv = 1.0f, crushHold[2] = { 0.0f, 0.0f };
    std::array<float, SimpleFFT512::N> scopeL, scopeR;
    std::atomic<int> scopeWriteIdx { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessor)
};

// ==============================================================================
// InstaMix: Instagram Doomscroll Soundgoodizer (25 unique cards, max 75 scrolls)
// ==============================================================================
class InstaMixComponent : public juce::Component
{
public:
    explicit InstaMixComponent(PhoneVerbAudioProcessor& p) : proc(p)
    {
        nextBtn.setButtonText("Scroll Next");
        nextBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffe1306c));
        nextBtn.onClick = [this] { advanceScroll(1); };
        addAndMakeVisible(nextBtn);

        resetBtn.setButtonText("Reset (0)");
        resetBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        resetBtn.onClick = [this] { setScroll(0); };
        addAndMakeVisible(resetBtn);
    }

    void resized() override
    {
        nextBtn.setBounds(14, getHeight() - 44, getWidth() - 120, 34);
        resetBtn.setBounds(getWidth() - 98, getHeight() - 44, 84, 34);
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (wheel.deltaY < -0.05f) advanceScroll(1);
        else if (wheel.deltaY > 0.05f) advanceScroll(-1);
    }

    void mouseDown(const juce::MouseEvent& e) override { dragStartY = e.position.y; }
    void mouseUp(const juce::MouseEvent& e) override
    {
        const float dy = e.position.y - dragStartY;
        if (dy < -28.0f) advanceScroll(1);
        else if (dy > 28.0f) advanceScroll(-1);
    }

    void paint(juce::Graphics& g) override
    {
        const int scroll = static_cast<int>(std::round(proc.apvts.getRawParameterValue("insta_scroll")->load()));
        const float pct = (scroll / 75.0f) * 100.0f;
        const int cardIdx = scroll % 25;

        static const char* handles[25] = {
            "@johnpork_beats", "@soundgoodizer_daily", "@flstudio_gremlin", "@808_mafia_intern", "@mixbus_crimes",
            "@pork_records", "@trap_hihats_247", "@ott_at_100pct", "@bedroom_grammy", "@sausage_fattener_fan",
            "@type_beat_ceo", "@clipping_is_warmth", "@no_sleep_producers", "@synth_wizard99", "@sub_bass_cult",
            "@vocal_chain_god", "@lofi_potato_fm", "@plugin_hoarder", "@grossbeat_enjoyer", "@mastering_myth",
            "@delay_lama_fan", "@midnight_bounce", "@stem_dealer", "@gain_stage_police", "@final_final_v9_mix"
        };
        static const char* captions[25] = {
            "POV: You put 4 Soundgoodizers on the master", "John Pork is calling... do you answer?",
            "When the 808 hits so hard the desk shakes", "Me: just one quick EQ tweak (4 hours later)",
            "Redlining = Headlining (don't tell the engineer)", "Adding Flappy Bird to my DAW instead of finishing tracks",
            "That one hi-hat roll that saves the whole beat", "Scrolling reels while my loop plays 400 times",
            "Is this mix muddy or just 'vintage warmth'?", "Exporting Final_Mix_v12_REAL_FINAL.wav",
            "When HalfTime turns a trash melody into a hit", "Supermassive reverb at 100% wet = instant movie",
            "Just one more plugin and I'll be famous", "My CPU fan sounds like a jet engine rn",
            "Client asked for 'more vibe' what does that mean", "Testing the mix in a 2006 Honda Civic",
            "R-Vox on vocals is basically a cheat code", "Why does my beat sound better at 3 AM?",
            "Muted the snare by accident and it's kinda fire", "Adding saturation until it screams",
            "Doomscrolling literally mixing my track rn", "Zero music theory, 100% vibes",
            "When the sidechain pump hits just right", "Who needs sleep when you have 140 BPM",
            "MAX MIXED! Your track is officially Soundgoodized!"
        };

        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b0d14)); g.fillRoundedRectangle(b, 16.0f);

        // Progress Bar (Soundgoodizer level)
        auto bar = juce::Rectangle<float>(14.0f, 12.0f, b.getWidth() - 28.0f, 22.0f);
        g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(bar, 8.0f);
        juce::ColourGradient ig(juce::Colour(0xfff58529), bar.getTopLeft(), juce::Colour(0xffdd2a7b), bar.getTopRight(), false);
        g.setGradientFill(ig);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (scroll / 75.0f)), 8.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText("DOOMSCROLL: " + juce::String(scroll) + "/75  |  MIXED: " + juce::String(static_cast<int>(pct)) + "%",
                   bar.toNearestInt(), juce::Justification::centred);

        // Post Header
        g.setColour(juce::Colour::fromHSV(cardIdx / 25.0f, 0.75f, 0.9f, 1.0f));
        g.fillEllipse(16.0f, 46.0f, 26.0f, 26.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(handles[cardIdx], 50, 48, 220, 22, juce::Justification::left);

        // Procedural Video / Photo Frame (25 distinct visual styles)
        auto media = juce::Rectangle<float>(14.0f, 80.0f, b.getWidth() - 28.0f, 260.0f);
        auto c1 = juce::Colour::fromHSV(std::fmod(cardIdx * 0.13f, 1.0f), 0.72f, 0.45f, 1.0f);
        auto c2 = juce::Colour::fromHSV(std::fmod(cardIdx * 0.13f + 0.35f, 1.0f), 0.85f, 0.25f, 1.0f);
        g.setGradientFill(juce::ColourGradient(c1, media.getTopLeft(), c2, media.getBottomRight(), false));
        g.fillRoundedRectangle(media, 12.0f);

        // Procedural artwork pattern per card
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        const int style = cardIdx % 5;
        if (style == 0) // Concentric rings
            for (int r = 1; r <= 5; ++r) g.drawEllipse(media.getCentreX() - r * 22, media.getCentreY() - r * 22, r * 44.0f, r * 44.0f, 2.5f);
        else if (style == 1) // Neon equalizer bars
            for (int k = 0; k < 10; ++k) { float h = 35.0f + ((cardIdx * 17 + k * 29) % 150); g.fillRoundedRectangle(media.getX() + 20 + k * 27, media.getBottom() - 20 - h, 18, h, 4.0f); }
        else if (style == 2) // Diagonal synth grid
            for (int k = -4; k < 10; ++k) g.drawLine(media.getX() + k * 36, media.getY(), media.getX() + k * 36 + 90, media.getBottom(), 2.0f);
        else if (style == 3) // Floating orbs
            for (int k = 0; k < 7; ++k) g.fillEllipse(media.getX() + 25 + ((k * 47 + cardIdx * 19) % 210), media.getY() + 25 + ((k * 53 + cardIdx * 11) % 170), 38, 38);
        else // Waveform
        {
            juce::Path w;
            for (int x = 0; x <= 40; ++x)
            {
                float px = media.getX() + 14 + (x / 40.0f) * (media.getWidth() - 28);
                float py = media.getCentreY() + std::sin(x * 0.5f + cardIdx) * 65.0f * std::cos(x * 0.15f);
                if (x == 0) w.startNewSubPath(px, py); else w.lineTo(px, py);
            }
            g.strokePath(w, juce::PathStrokeType(3.5f));
        }

        // Reel / Photo badge
        const bool isVideo = (cardIdx % 2 == 0);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(media.getRight() - 78.0f, media.getY() + 10.0f, 68.0f, 22.0f, 8.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(isVideo ? "REEL" : "PHOTO", static_cast<int>(media.getRight() - 78), static_cast<int>(media.getY() + 10), 68, 22, juce::Justification::centred);

        // Likes & Caption
        const int likes = 1200 + cardIdx * 431 + scroll * 19;
        g.setColour(juce::Colour(0xfff43f5e));
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("Likes: " + juce::String(likes) + "   |   Scroll wheel or swipe up", 16, 350, getWidth() - 32, 20, juce::Justification::left);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.5f));
        g.drawFittedText(captions[cardIdx], 16, 376, getWidth() - 32, 48, juce::Justification::topLeft, 3);
    }

private:
    void advanceScroll(int delta)
    {
        const int cur = static_cast<int>(std::round(proc.apvts.getRawParameterValue("insta_scroll")->load()));
        setScroll(juce::jlimit(0, 75, cur + delta));
    }
    void setScroll(int val)
    {
        if (auto* p = proc.apvts.getParameter("insta_scroll"))
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(val)));
        repaint();
    }

    PhoneVerbAudioProcessor& proc;
    juce::TextButton nextBtn, resetBtn;
    float dragStartY = 0.0f;
};

// ==============================================================================
// Custom iPhone Squircle App Icon
// ==============================================================================
class AppIconButton : public juce::Button
{
public:
    AppIconButton(const juce::String& label, const juce::String& badge, juce::Colour c1, juce::Colour c2)
        : juce::Button(label), glyph(badge), col1(c1), col2(c2) {}

    bool isActiveDot = false;

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        auto iconBox = area.removeFromTop(area.getWidth()).reduced(5.0f);
        if (down) iconBox = iconBox.reduced(2.0f);

        g.setGradientFill(juce::ColourGradient(col1, iconBox.getTopLeft(), col2, iconBox.getBottomRight(), false));
        g.fillRoundedRectangle(iconBox, 14.0f);
        if (hover) { g.setColour(juce::Colours::white.withAlpha(0.16f)); g.fillRoundedRectangle(iconBox, 14.0f); }

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        g.drawText(glyph, iconBox.toNearestInt(), juce::Justification::centred);

        if (isActiveDot)
        {
            g.setColour(juce::Colour(0xff22c55e));
            g.fillEllipse(iconBox.getRight() - 9, iconBox.getY() + 2, 7.5f, 7.5f);
        }

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(getButtonText(), area.toNearestInt(), juce::Justification::centred);
    }

private:
    juce::String glyph;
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

        juce::Path curve;
        for (int i = 0; i < PhoneVerbAudioProcessor::ShaperPoints; ++i)
        {
            const float x = b.getX() + (static_cast<float>(i) / (PhoneVerbAudioProcessor::ShaperPoints - 1)) * b.getWidth();
            const float y = b.getBottom() - 8.0f - proc.shaperCurve[i].load(std::memory_order_relaxed) * (b.getHeight() - 16.0f);
            if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xfff472b6)); g.strokePath(curve, juce::PathStrokeType(2.5f));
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
            const int step = (idx > lastIdx) ? 1 : -1, dist = std::abs(idx - lastIdx);
            for (int k = 0; k <= dist; ++k)
                proc.shaperCurve[lastIdx + k * step].store(lastVal + (static_cast<float>(k) / dist) * (val - lastVal), std::memory_order_relaxed);
        }
        else proc.shaperCurve[idx].store(val, std::memory_order_relaxed);
        lastIdx = idx; lastVal = val; repaint();
    }

    PhoneVerbAudioProcessor& proc;
    int lastIdx = -1; float lastVal = 1.0f;
};

// ==============================================================================
// CandyCam (Wave Candy Visualizer) & FreqTok (EQ + FFT) & FlappyPork
// ==============================================================================
class CandyCamComponent : public juce::Component
{
public:
    explicit CandyCamComponent(PhoneVerbAudioProcessor& p) : proc(p) { bufL.fill(0.0f); bufR.fill(0.0f); smoothedDb.fill(-72.0f); }
    int mode = 0;

    void updateData()
    {
        proc.copyLatestScope(bufL.data(), bufR.data());
        if (mode == 2)
        {
            float mono[SimpleFFT512::N], magDb[SimpleFFT512::N / 2];
            for (int i = 0; i < SimpleFFT512::N; ++i) mono[i] = 0.5f * (bufL[i] + bufR[i]);
            SimpleFFT512::computeMagnitudes(mono, magDb);
            for (int i = 0; i < SimpleFFT512::N / 2; ++i) smoothedDb[i] = smoothedDb[i] * 0.7f + magDb[i] * 0.3f;
        }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff090d16)); g.fillRoundedRectangle(b, 16.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(b, 16.0f, 1.2f);
        if (mode == 0)
        {
            juce::Path wave;
            for (int i = 0; i < SimpleFFT512::N; ++i)
            {
                float x = b.getX() + (static_cast<float>(i) / (SimpleFFT512::N - 1)) * b.getWidth();
                float y = b.getCentreY() - juce::jlimit(-1.0f, 1.0f, bufL[i]) * (b.getHeight() * 0.44f);
                if (i == 0) wave.startNewSubPath(x, y); else wave.lineTo(x, y);
            }
            g.setColour(juce::Colour(0xff22d3ee)); g.strokePath(wave, juce::PathStrokeType(2.2f));
        }
        else if (mode == 1)
        {
            float cx = b.getCentreX(), cy = b.getCentreY(), rad = std::min(b.getWidth(), b.getHeight()) * 0.42f;
            g.setColour(juce::Colour(0xfff472b6).withAlpha(0.75f));
            for (int i = 0; i < SimpleFFT512::N; i += 2)
                g.fillEllipse(cx + (bufL[i] - bufR[i]) * 0.7f * rad - 1.5f, cy - (bufL[i] + bufR[i]) * 0.7f * rad - 1.5f, 3.0f, 3.0f);
        }
        else if (mode == 2)
        {
            const int bars = 32; const float barW = (b.getWidth() - 24.0f) / bars;
            for (int i = 0; i < bars; ++i)
            {
                int bin = juce::jlimit(1, SimpleFFT512::N / 2 - 1, static_cast<int>(std::pow(1.16, i)));
                float h = juce::jlimit(0.0f, 1.0f, (smoothedDb[bin] + 72.0f) / 72.0f) * (b.getHeight() - 24.0f);
                g.setColour(juce::Colour::fromHSV(0.55f + 0.35f * (static_cast<float>(i) / bars), 0.85f, 0.95f, 0.9f));
                g.fillRoundedRectangle(b.getX() + 12.0f + i * barW, b.getBottom() - 12.0f - h, barW - 3.0f, h, 3.0f);
            }
        }
        else
        {
            float nL = juce::jlimit(0.0f, 1.0f, (juce::Decibels::gainToDecibels(std::max(1e-4f, proc.peakL.load())) + 60.0f) / 60.0f);
            float nR = juce::jlimit(0.0f, 1.0f, (juce::Decibels::gainToDecibels(std::max(1e-4f, proc.peakR.load())) + 60.0f) / 60.0f);
            float maxH = b.getHeight() - 40.0f;
            g.setColour(juce::Colour(0xff22c55e));
            g.fillRoundedRectangle(b.getCentreX() - 75.0f, b.getY() + 20.0f + maxH * (1.0f - nL), 58.0f, maxH * nL, 8.0f);
            g.fillRoundedRectangle(b.getCentreX() + 17.0f, b.getY() + 20.0f + maxH * (1.0f - nR), 58.0f, maxH * nR, 8.0f);
        }
    }

private:
    PhoneVerbAudioProcessor& proc;
    std::array<float, SimpleFFT512::N> bufL, bufR;
    std::array<float, SimpleFFT512::N / 2> smoothedDb;
};

class EQGraphComponent : public juce::Component
{
public:
    EQGraphComponent(PhoneVerbAudioProcessor& p, std::function<void(int)> onSelect)
        : proc(p), onBandSelected(std::move(onSelect)) { smoothedDb.fill(-72.0f); }
    int selectedBand = 2;

    void updateSpectrum()
    {
        float l[SimpleFFT512::N], r[SimpleFFT512::N], mono[SimpleFFT512::N], magDb[SimpleFFT512::N / 2];
        proc.copyLatestScope(l, r);
        for (int i = 0; i < SimpleFFT512::N; ++i) mono[i] = 0.5f * (l[i] + r[i]);
        SimpleFFT512::computeMagnitudes(mono, magDb);
        for (int i = 0; i < SimpleFFT512::N / 2; ++i) smoothedDb[i] = smoothedDb[i] * 0.72f + magDb[i] * 0.28f;
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b0f19)); g.fillRoundedRectangle(b, 14.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(b, 14.0f, 1.0f);

        juce::Path spec; const double sr = proc.getSampleRateSafe(); bool started = false;
        for (int bin = 1; bin < SimpleFFT512::N / 2; ++bin)
        {
            float f = static_cast<float>(bin * sr / SimpleFFT512::N);
            if (f < 20.0f || f > 20000.0f) continue;
            float x = freqToX(f, b), y = b.getBottom() - juce::jlimit(0.0f, 1.0f, (smoothedDb[bin] + 72.0f) / 72.0f) * (b.getHeight() * 0.92f);
            if (!started) { spec.startNewSubPath(x, b.getBottom()); spec.lineTo(x, y); started = true; } else spec.lineTo(x, y);
        }
        if (started) { spec.lineTo(b.getRight(), b.getBottom()); spec.closeSubPath(); g.setColour(juce::Colour(0xffa855f7).withAlpha(0.28f)); g.fillPath(spec); }

        juce::Path curve;
        for (int i = 0; i <= 120; ++i)
        {
            float norm = i / 120.0f;
            float x = b.getX() + norm * b.getWidth();
            float y = dbToY(static_cast<float>(juce::jlimit(-18.0, 18.0, proc.getEqCurveDb(20.0 * std::pow(1000.0, norm)))), b);
            if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xff38bdf8)); g.strokePath(curve, juce::PathStrokeType(2.4f));

        const juce::Colour bandCols[5] = { juce::Colour(0xfff43f5e), juce::Colour(0xfff59e0b), juce::Colour(0xff10b981), juce::Colour(0xff38bdf8), juce::Colour(0xffa855f7) };
        for (int i = 0; i < 5; ++i)
        {
            float x = freqToX(proc.apvts.getRawParameterValue("eq_f" + juce::String(i))->load(), b);
            float y = dbToY(proc.apvts.getRawParameterValue("eq_g" + juce::String(i))->load(), b);
            float r = (i == selectedBand) ? 9.0f : 7.0f;
            g.setColour(bandCols[i]); g.fillEllipse(x - r, y - r, r * 2, r * 2);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        auto b = getLocalBounds().toFloat(); int best = -1; float bestDist = 26.0f;
        for (int i = 0; i < 5; ++i)
        {
            float d = e.position.getDistanceFrom({ freqToX(proc.apvts.getRawParameterValue("eq_f" + juce::String(i))->load(), b),
                                                   dbToY(proc.apvts.getRawParameterValue("eq_g" + juce::String(i))->load(), b) });
            if (d < bestDist) { bestDist = d; best = i; }
        }
        if (best >= 0) { selectedBand = draggingBand = best; if (onBandSelected) onBandSelected(best); repaint(); }
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (draggingBand < 0) return;
        auto b = getLocalBounds().toFloat();
        float freq = 20.0f * std::pow(1000.0f, juce::jlimit(0.0f, 1.0f, (e.position.x - b.getX()) / b.getWidth()));
        float db = juce::jlimit(-18.0f, 18.0f, (b.getCentreY() - e.position.y) / (b.getHeight() * 0.5f) * 18.0f);
        if (auto* pf = proc.apvts.getParameter("eq_f" + juce::String(draggingBand))) pf->setValueNotifyingHost(pf->convertTo0to1(freq));
        if (auto* pg = proc.apvts.getParameter("eq_g" + juce::String(draggingBand))) pg->setValueNotifyingHost(pg->convertTo0to1(db));
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override { draggingBand = -1; }

private:
    static float freqToX(float f, juce::Rectangle<float> b) { return b.getX() + (std::log10(juce::jlimit(20.0f, 20000.0f, f) / 20.0f) / 3.0f) * b.getWidth(); }
    static float dbToY(float db, juce::Rectangle<float> b) { return b.getCentreY() - (db / 18.0f) * (b.getHeight() * 0.46f); }
    PhoneVerbAudioProcessor& proc; std::function<void(int)> onBandSelected; int draggingBand = -1;
    std::array<float, SimpleFFT512::N / 2> smoothedDb;
};

class FlappyPorkGame : public juce::Component
{
public:
    FlappyPorkGame() { resetGame(); }
    void resetGame() { birdY = 200.0f; birdVel = 0.0f; pipeX = 340.0f; pipeGapY = 180.0f; score = 0; gameOver = false; started = false; }
    void tick()
    {
        if (!started || gameOver) return;
        birdVel += 0.55f; birdY += birdVel; pipeX -= 3.6f;
        if (pipeX < -55.0f) { pipeX = static_cast<float>(getWidth()) + 20.0f; pipeGapY = 95.0f + juce::Random::getSystemRandom().nextFloat() * (getHeight() - 210.0f); if (++score > highScore) highScore = score; }
        if (birdY < 14.0f || birdY > getHeight() - 14.0f || (97.0f > pipeX && 73.0f < pipeX + 48.0f && (birdY - 12.0f < pipeGapY - 62.0f || birdY + 12.0f > pipeGapY + 62.0f))) gameOver = true;
        repaint();
    }
    void mouseDown(const juce::MouseEvent&) override { if (gameOver) resetGame(); started = true; birdVel = -8.2f; repaint(); }
    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0ea5e9), 0, 0, juce::Colour(0xff1e1b4b), 0, b.getHeight(), false));
        g.fillRoundedRectangle(b, 16.0f);
        g.setColour(juce::Colour(0xff22c55e));
        g.fillRoundedRectangle(pipeX, 0.0f, 48.0f, pipeGapY - 62.0f, 6.0f);
        g.fillRoundedRectangle(pipeX, pipeGapY + 62.0f, 48.0f, b.getHeight() - (pipeGapY + 62.0f), 6.0f);
        g.setColour(juce::Colour(0xfff472b6)); g.fillEllipse(71.0f, birdY - 14.0f, 28.0f, 28.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        g.drawText(juce::String(score) + "  (Best " + juce::String(highScore) + ")", 0, 14, getWidth(), 30, juce::Justification::centred);
        if (!started) g.drawText("TAP TO FLAP", 0, getHeight() / 2 - 20, getWidth(), 40, juce::Justification::centred);
        else if (gameOver) g.drawText("GAME OVER - TAP", 0, getHeight() / 2 - 20, getWidth(), 40, juce::Justification::centred);
    }
private:
    float birdY = 200.0f, birdVel = 0.0f, pipeX = 340.0f, pipeGapY = 180.0f;
    int score = 0, highScore = 0; bool started = false, gameOver = false;
};

// ==============================================================================
// Main iPhone Replica Editor (PhoneVerb OS 4.0)
// ==============================================================================
class PhoneVerbAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    enum Screen { Home, CallIncoming, CallAnswered, CallDeclined, AppInsta, AppEQ, AppRVox, AppOzone, AppHalf, AppSuper, AppSat, AppBit, AppDel, AppShp, AppCandy, AppPresets, AppSettings, AppFlappy };

    explicit PhoneVerbAudioProcessorEditor(PhoneVerbAudioProcessor& p)
        : AudioProcessorEditor(&p), proc(p),
          appPhone("PorkCall", "TEL", juce::Colour(0xff4ade80), juce::Colour(0xff16a34a)),
          appInsta("InstaMix", "IG", juce::Colour(0xfff58529), juce::Colour(0xffdd2a7b)),
          appEq("FreqTok", "EQ", juce::Colour(0xff38bdf8), juce::Colour(0xff2563eb)),
          appShp("BeatBender", "SHP", juce::Colour(0xfff472b6), juce::Colour(0xffdb2777)),
          appRVox("R-Pork", "VOX", juce::Colour(0xff2dd4bf), juce::Colour(0xff0f766e)),
          appOzone("iMaster", "OZ", juce::Colour(0xff60a5fa), juce::Colour(0xff1d4ed8)),
          appHalf("HalfBaked", "0.5x", juce::Colour(0xfffbbf24), juce::Colour(0xffb45309)),
          appSuper("SuperPork", "MAX", juce::Colour(0xffa78bfa), juce::Colour(0xff5b21b6)),
          appSat("DeepFry", "FRY", juce::Colour(0xfffb923c), juce::Colour(0xffea580c)),
          appBit("PotatoFi", "8B", juce::Colour(0xffc084fc), juce::Colour(0xff7e22ce)),
          appDel("EchoGram", "DLY", juce::Colour(0xff818cf8), juce::Colour(0xff4f46e5)),
          appCandy("CandyCam", "WAV", juce::Colour(0xff22d3ee), juce::Colour(0xff0284c7)),
          appPresets("CloudVault", "PRE", juce::Colour(0xff34d399), juce::Colour(0xff059669)),
          appSettings("iSettings", "SET", juce::Colour(0xff94a3b8), juce::Colour(0xff475569)),
          appFlappy("FlappyPork", "PIG", juce::Colour(0xfffacc15), juce::Colour(0xffca8a04)),
          instaMix(p), eqGraph(p, [this](int b) { selectEqBand(b); }), shaperGraph(p), candyCam(p)
    {
        setSize(406, 780);

        if (proc.callerImagePath.isNotEmpty()) callerImage = juce::ImageFileFormat::loadFrom(juce::File(proc.callerImagePath));
        if (proc.wallpaperPath.isNotEmpty()) customWallpaper = juce::ImageFileFormat::loadFrom(juce::File(proc.wallpaperPath));

        // Physical Right-Side Power / Lock Button (Toggles Lock Screen + Airplane Bypass)
        sidePowerBtn.setButtonText("");
        sidePowerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff71717a));
        sidePowerBtn.onClick = [this]
        {
            isLocked = !isLocked;
            if (auto* bp = proc.apvts.getParameter("bypass"))
                bp->setValueNotifyingHost(isLocked ? 1.0f : 0.0f);
            updateVisibility();
        };
        addAndMakeVisible(sidePowerBtn);

        auto bindApp = [this](AppIconButton& btn, Screen target) { btn.onClick = [this, target] { setScreen(target); }; addChildComponent(btn); };
        bindApp(appPhone, CallIncoming); bindApp(appInsta, AppInsta); bindApp(appEq, AppEQ); bindApp(appShp, AppShp);
        bindApp(appRVox, AppRVox); bindApp(appOzone, AppOzone); bindApp(appHalf, AppHalf); bindApp(appSuper, AppSuper);
        bindApp(appSat, AppSat); bindApp(appBit, AppBit); bindApp(appDel, AppDel); bindApp(appCandy, AppCandy);
        bindApp(appPresets, AppPresets); bindApp(appSettings, AppSettings); bindApp(appFlappy, AppFlappy);

        homeBarBtn.setButtonText("");
        homeBarBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.85f));
        homeBarBtn.onClick = [this] { proc.ringtonePlaying.store(false); setScreen(Home); };
        addChildComponent(homeBarBtn);

        // Phone Call
        callerNameEditor.setText(proc.callerName);
        callerNameEditor.setJustification(juce::Justification::centred);
        callerNameEditor.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        callerNameEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        callerNameEditor.onTextChange = [this] { proc.callerName = callerNameEditor.getText(); };
        addChildComponent(callerNameEditor);

        choosePhotoBtn.setButtonText("Choose Photo"); choosePhotoBtn.onClick = [this] { openPhotoChooser(false); }; addChildComponent(choosePhotoBtn);
        ringBtn.setButtonText("Ringtone: OFF"); ringBtn.onClick = [this] { bool n = !proc.ringtonePlaying.load(); proc.ringtonePlaying.store(n); ringBtn.setButtonText(n ? "Ringtone: ON" : "Ringtone: OFF"); }; addChildComponent(ringBtn);
        answerBtn.setButtonText("Answer"); answerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff22c55e));
        answerBtn.onClick = [this] { proc.ringtonePlaying.store(false); if (proc.apvts.getRawParameterValue("rev_wet")->load() <= 0.001f) if (auto* pw = proc.apvts.getParameter("rev_wet")) pw->setValueNotifyingHost(0.35f); setScreen(CallAnswered); };
        addChildComponent(answerBtn);
        declineBtn.setButtonText("Decline"); declineBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffef4444));
        declineBtn.onClick = [this] { proc.ringtonePlaying.store(false); setScreen(CallDeclined); }; addChildComponent(declineBtn);
        hangUpBtn.setButtonText("Hang Up"); hangUpBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffef4444));
        hangUpBtn.onClick = [this] { setScreen(CallIncoming); }; addChildComponent(hangUpBtn);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            s.setColour(juce::Slider::rotarySliderFillColourId, accent);
            addChildComponent(s);
            l.setText(name, juce::dontSendNotification); l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(12.0f, juce::Font::bold)); l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
            addChildComponent(l);
        };

        auto setupFader = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
        {
            s.setSliderStyle(juce::Slider::LinearVertical);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
            s.setColour(juce::Slider::trackColourId, accent);
            addChildComponent(s);
            l.setText(name, juce::dontSendNotification); l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(12.0f, juce::Font::bold)); l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
            addChildComponent(l);
        };

        // Reverb
        setupKnob(wetSlider, wetLabel, "WET", juce::Colour(0xff22c55e)); setupKnob(drySlider, dryLabel, "DRY", juce::Colour(0xffef4444));
        setupKnob(sizeSlider, sizeLabel, "SIZE", juce::Colour(0xff38bdf8)); setupKnob(dampSlider, dampLabel, "DAMP", juce::Colour(0xff38bdf8));
        setupKnob(widthSlider, widthLabel, "WIDTH", juce::Colour(0xff38bdf8));
        phoneFxToggle.setButtonText("Phone Line FX"); addChildComponent(phoneFxToggle);

        // R-Pork (Waves R-Vox)
        rvoxOnToggle.setButtonText("Enable R-Pork (Vocal Comp)"); addChildComponent(rvoxOnToggle);
        setupFader(rvoxGateSlider, rvoxGateLabel, "GATE", juce::Colour(0xff2dd4bf));
        setupFader(rvoxCompSlider, rvoxCompLabel, "COMP", juce::Colour(0xfff59e0b));
        setupFader(rvoxGainSlider, rvoxGainLabel, "GAIN", juce::Colour(0xff38bdf8));

        // iMaster (Ozone)
        ozOnToggle.setButtonText("Enable iMaster Suite"); addChildComponent(ozOnToggle);
        setupKnob(ozMaxSlider, ozMaxLabel, "MAXIMIZER", juce::Colour(0xff60a5fa));
        setupKnob(ozWidthSlider, ozWidthLabel, "IMAGER", juce::Colour(0xff60a5fa));
        setupKnob(ozExciteSlider, ozExciteLabel, "EXCITER", juce::Colour(0xff60a5fa));
        setupKnob(ozPunchSlider, ozPunchLabel, "BASS PUNCH", juce::Colour(0xff60a5fa));

        // HalfBaked (HalfTime)
        htOnToggle.setButtonText("Enable HalfBaked (0.5x)"); addChildComponent(htOnToggle);
        htLoopBox.addItemList({ "1/4 Note", "1/2 Note", "1 Bar" }, 1); addChildComponent(htLoopBox);
        setupKnob(htMixSlider, htMixLabel, "MIX", juce::Colour(0xfffbbf24));

        // SuperPork (Supermassive)
        smOnToggle.setButtonText("Enable SuperPork Cloud"); addChildComponent(smOnToggle);
        setupKnob(smMixSlider, smMixLabel, "MIX", juce::Colour(0xffa78bfa));
        setupKnob(smDelaySlider, smDelayLabel, "DELAY (ms)", juce::Colour(0xffa78bfa));
        setupKnob(smWarpSlider, smWarpLabel, "WARP", juce::Colour(0xffa78bfa));
        setupKnob(smFbSlider, smFbLabel, "FEEDBACK", juce::Colour(0xffa78bfa));

        // DeepFry, PotatoFi, EchoGram, BeatBender, FreqTok, CandyCam, InstaMix, Presets, Settings, Flappy
        satOnToggle.setButtonText("Enable DeepFry"); addChildComponent(satOnToggle);
        satModeBox.addItemList({ "Tape", "Tube", "Fuzz" }, 1); addChildComponent(satModeBox);
        setupKnob(satDriveSlider, satDriveLabel, "DRIVE", juce::Colour(0xfff97316)); setupKnob(satMixSlider, satMixLabel, "MIX", juce::Colour(0xfff97316));

        bitOnToggle.setButtonText("Enable PotatoFi"); addChildComponent(bitOnToggle);
        setupKnob(bitDepthSlider, bitDepthLabel, "BITS", juce::Colour(0xffa855f7)); setupKnob(bitRateSlider, bitRateLabel, "DOWNSAMPLE", juce::Colour(0xffa855f7)); setupKnob(bitMixSlider, bitMixLabel, "MIX", juce::Colour(0xffa855f7));

        delOnToggle.setButtonText("Enable EchoGram"); addChildComponent(delOnToggle); delPpToggle.setButtonText("Ping-Pong"); addChildComponent(delPpToggle);
        setupKnob(delTimeSlider, delTimeLabel, "TIME (ms)", juce::Colour(0xff818cf8)); setupKnob(delFbSlider, delFbLabel, "FEEDBACK", juce::Colour(0xff818cf8)); setupKnob(delMixSlider, delMixLabel, "MIX", juce::Colour(0xff818cf8));

        shpOnToggle.setButtonText("Enable BeatBender"); addChildComponent(shpOnToggle); addChildComponent(shaperGraph);
        shpPresetBox.addItemList({ "Sidechain Pump", "Trance Gate", "1/8 Chop", "Reverse Swell", "Stutter", "Flat" }, 1);
        shpPresetBox.setSelectedId(1, juce::dontSendNotification); shpPresetBox.onChange = [this] { proc.loadShaperPreset(shpPresetBox.getSelectedId() - 1); shaperGraph.repaint(); };
        addChildComponent(shpPresetBox); shpRateBox.addItemList({ "1 Bar", "1/2 Note", "1/4 Note", "1/8 Note" }, 1); addChildComponent(shpRateBox);
        setupKnob(shpMixSlider, shpMixLabel, "MIX", juce::Colour(0xfff472b6));

        eqOnToggle.setButtonText("Enable FreqTok EQ"); addChildComponent(eqOnToggle); addChildComponent(eqGraph);
        eqTypeBox.addItemList({ "Low Cut", "Low Shelf", "Bell", "High Shelf", "High Cut" }, 1); addChildComponent(eqTypeBox);
        setupKnob(eqFreqSlider, eqFreqLabel, "FREQ", juce::Colour(0xff38bdf8)); setupKnob(eqGainSlider, eqGainLabel, "GAIN", juce::Colour(0xff38bdf8)); setupKnob(eqQSlider, eqQLabel, "Q", juce::Colour(0xff38bdf8));

        addChildComponent(instaMix);
        addChildComponent(candyCam);
        candyModeBox.addItemList({ "Oscilloscope", "Vectorscope", "Neon Spectrum", "Peak Meter" }, 1);
        candyModeBox.setSelectedId(1, juce::dontSendNotification); candyModeBox.onChange = [this] { candyCam.mode = candyModeBox.getSelectedId() - 1; candyCam.repaint(); };
        addChildComponent(candyModeBox);

        const juce::String pNames[6] = { "Init (Clean)", "John Pork Calling", "Max Doomscroll Master", "HalfTime Space Cloud", "R-Pork Vocal Chain", "DeepFried Potato" };
        for (int i = 0; i < 6; ++i)
        {
            factoryPresetBtns[i].setButtonText(pNames[i]); factoryPresetBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
            factoryPresetBtns[i].onClick = [this, i] { proc.applyFactoryPreset(i); presetStatusLbl.setText("Loaded: " + factoryPresetBtns[i].getButtonText(), juce::dontSendNotification); };
            addChildComponent(factoryPresetBtns[i]);
        }
        savePresetBtn.setButtonText("Save .pvpreset"); savePresetBtn.onClick = [this] { savePresetToFile(); }; addChildComponent(savePresetBtn);
        loadPresetBtn.setButtonText("Load .pvpreset"); loadPresetBtn.onClick = [this] { loadPresetFromFile(); }; addChildComponent(loadPresetBtn);
        presetStatusLbl.setJustificationType(juce::Justification::centred); addChildComponent(presetStatusLbl);

        bypassToggle.setButtonText("Airplane Mode (Bypass All FX)"); addChildComponent(bypassToggle);
        setupKnob(masterSlider, masterLabel, "MASTER (dB)", juce::Colour(0xff38bdf8));
        wallpaperBox.addItemList({ "Midnight", "Sunset", "Cyberpunk", "Emerald", "Vaporwave", "Custom Image" }, 1);
        wallpaperBox.setSelectedId(proc.wallpaperIdx + 1, juce::dontSendNotification);
        wallpaperBox.onChange = [this] { proc.wallpaperIdx = wallpaperBox.getSelectedId() - 1; repaint(); };
        addChildComponent(wallpaperBox);
        loadWallpaperBtn.setButtonText("Choose Custom Wallpaper"); loadWallpaperBtn.onClick = [this] { openPhotoChooser(true); }; addChildComponent(loadWallpaperBtn);

        addChildComponent(flappyGame);

        // Attachments
        bypassAtt = std::make_unique<ButtonAtt>(proc.apvts, "bypass", bypassToggle); masterAtt = std::make_unique<SliderAtt>(proc.apvts, "master_db", masterSlider);
        wetAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_wet", wetSlider); dryAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_dry", drySlider);
        sizeAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_size", sizeSlider); dampAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_damp", dampSlider);
        widthAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_width", widthSlider); phoneFxAtt = std::make_unique<ButtonAtt>(proc.apvts, "phone_fx", phoneFxToggle);

        rvoxOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "rvox_on", rvoxOnToggle); rvoxGateAtt = std::make_unique<SliderAtt>(proc.apvts, "rvox_gate", rvoxGateSlider);
        rvoxCompAtt = std::make_unique<SliderAtt>(proc.apvts, "rvox_comp", rvoxCompSlider); rvoxGainAtt = std::make_unique<SliderAtt>(proc.apvts, "rvox_gain", rvoxGainSlider);

        ozOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "oz_on", ozOnToggle); ozMaxAtt = std::make_unique<SliderAtt>(proc.apvts, "oz_max", ozMaxSlider);
        ozWidthAtt = std::make_unique<SliderAtt>(proc.apvts, "oz_width", ozWidthSlider); ozExciteAtt = std::make_unique<SliderAtt>(proc.apvts, "oz_excite", ozExciteSlider);
        ozPunchAtt = std::make_unique<SliderAtt>(proc.apvts, "oz_punch", ozPunchSlider);

        htOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "ht_on", htOnToggle); htMixAtt = std::make_unique<SliderAtt>(proc.apvts, "ht_mix", htMixSlider);
        htLoopAtt = std::make_unique<ComboAtt>(proc.apvts, "ht_loop", htLoopBox);

        smOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "sm_on", smOnToggle); smMixAtt = std::make_unique<SliderAtt>(proc.apvts, "sm_mix", smMixSlider);
        smDelayAtt = std::make_unique<SliderAtt>(proc.apvts, "sm_delay", smDelaySlider); smWarpAtt = std::make_unique<SliderAtt>(proc.apvts, "sm_warp", smWarpSlider);
        smFbAtt = std::make_unique<SliderAtt>(proc.apvts, "sm_fb", smFbSlider);

        satOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "sat_on", satOnToggle); satDriveAtt = std::make_unique<SliderAtt>(proc.apvts, "sat_drive", satDriveSlider);
        satMixAtt = std::make_unique<SliderAtt>(proc.apvts, "sat_mix", satMixSlider); satModeAtt = std::make_unique<ComboAtt>(proc.apvts, "sat_mode", satModeBox);

        bitOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "bit_on", bitOnToggle); bitDepthAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_depth", bitDepthSlider);
        bitRateAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_rate", bitRateSlider); bitMixAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_mix", bitMixSlider);

        delOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "del_on", delOnToggle); delPpAtt = std::make_unique<ButtonAtt>(proc.apvts, "del_pp", delPpToggle);
        delTimeAtt = std::make_unique<SliderAtt>(proc.apvts, "del_time", delTimeSlider); delFbAtt = std::make_unique<SliderAtt>(proc.apvts, "del_fb", delFbSlider);
        delMixAtt = std::make_unique<SliderAtt>(proc.apvts, "del_mix", delMixSlider);

        shpOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "shp_on", shpOnToggle); shpRateAtt = std::make_unique<ComboAtt>(proc.apvts, "shp_rate", shpRateBox);
        shpMixAtt = std::make_unique<SliderAtt>(proc.apvts, "shp_mix", shpMixSlider);
        eqOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "eq_on", eqOnToggle); selectEqBand(2);

        setScreen(CallIncoming);
        startTimerHz(30);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff050507));

        // Left hardware volume/action buttons
        g.setColour(juce::Colour(0xff52525b));
        g.fillRoundedRectangle(6.0f, 130.0f, 5.0f, 34.0f, 2.0f);
        g.fillRoundedRectangle(6.0f, 185.0f, 5.0f, 58.0f, 2.0f);
        g.fillRoundedRectangle(6.0f, 255.0f, 5.0f, 58.0f, 2.0f);

        auto phone = juce::Rectangle<float>(12.0f, 10.0f, getWidth() - 24.0f, getHeight() - 20.0f);

        if (isLocked)
        {
            g.setColour(juce::Colour(0xff030407));
            g.fillRoundedRectangle(phone, 42.0f);
            g.setColour(juce::Colour(0xff52525b));
            g.drawRoundedRectangle(phone, 42.0f, 3.5f);

            g.setColour(juce::Colours::white.withAlpha(0.85f));
            g.setFont(juce::FontOptions(64.0f, juce::Font::bold));
            g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), phone.withTrimmedTop(110.0f).removeFromTop(80.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colour(0xfff59e0b));
            g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            g.drawText("LOCKED  |  AIRPLANE MODE (BYPASSED)", phone.withTrimmedTop(210.0f).removeFromTop(30.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.setFont(juce::FontOptions(12.5f));
            g.drawText("Click the Side Power Button -> to Wake", phone.withTrimmedTop(560.0f).removeFromTop(30.0f).toNearestInt(), juce::Justification::centred);
            return;
        }

        if (screen == Home)
        {
            if (proc.wallpaperIdx == 5 && customWallpaper.isValid())
            {
                juce::Path clip; clip.addRoundedRectangle(phone, 42.0f);
                g.saveState(); g.reduceClipRegion(clip);
                g.drawImage(customWallpaper, phone, juce::RectanglePlacement::fillDestination);
                g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillRect(phone); g.restoreState();
            }
            else
            {
                const juce::Colour c1s[5] = { juce::Colour(0xff1e1b4b), juce::Colour(0xff7c2d12), juce::Colour(0xff3b0764), juce::Colour(0xff064e3b), juce::Colour(0xff831843) };
                const juce::Colour c2s[5] = { juce::Colour(0xff0f172a), juce::Colour(0xffbe185d), juce::Colour(0xff0e7490), juce::Colour(0xff0f172a), juce::Colour(0xff312e81) };
                int idx = juce::jlimit(0, 4, proc.wallpaperIdx);
                g.setGradientFill(juce::ColourGradient(c1s[idx], phone.getTopLeft(), c2s[idx], phone.getBottomRight(), false));
                g.fillRoundedRectangle(phone, 42.0f);
            }
        }
        else { g.setColour(juce::Colour(0xff11131a)); g.fillRoundedRectangle(phone, 42.0f); }

        g.setColour(juce::Colour(0xff52525b)); g.drawRoundedRectangle(phone, 42.0f, 3.5f);

        // Dynamic Island
        const bool bypassed = proc.apvts.getRawParameterValue("bypass")->load() > 0.5f;
        const bool hasAudio = std::max(proc.peakL.load(), proc.peakR.load()) > 0.01f;
        auto island = juce::Rectangle<float>(phone.getCentreX() - 58.0f, phone.getY() + 12.0f, 116.0f, 24.0f);
        g.setColour(juce::Colours::black); g.fillRoundedRectangle(island, 12.0f);
        if (bypassed)
        {
            g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText("AIRPLANE MODE", island.toNearestInt(), juce::Justification::centred);
        }
        else if (hasAudio)
        {
            g.setColour(juce::Colour(0xff22c55e)); g.fillEllipse(island.getX() + 10.0f, island.getCentreY() - 3.5f, 7.0f, 7.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f)); g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText("LIVE FX", island.withTrimmedLeft(14.0f).toNearestInt(), juce::Justification::centred);
        }

        // Status Bar
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), 34, 20, 60, 20, juce::Justification::left);
        g.drawText(bypassed ? "OFF  100%" : "5G  100%", getWidth() - 112, 20, 76, 20, juce::Justification::right);

        if (screen == Home)
        {
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.fillRoundedRectangle(28.0f, getHeight() - 142.0f, getWidth() - 56.0f, 94.0f, 28.0f);
        }
        else if (screen == CallIncoming || screen == CallAnswered || screen == CallDeclined)
        {
            const float cx = getWidth() * 0.5f, cy = (screen == CallIncoming) ? 235.0f : 140.0f, r = (screen == CallIncoming) ? 68.0f : 42.0f;
            if (screen == CallIncoming)
            {
                float pulse = 0.5f + 0.5f * std::sin(pulsePhase);
                g.setColour(juce::Colour(0xff22c55e).withAlpha(0.28f * (1.0f - pulse)));
                float pr = r + 10.0f + pulse * 28.0f; g.fillEllipse(cx - pr, cy - pr, pr * 2.0f, pr * 2.0f);
            }
            juce::Path clip; clip.addEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
            g.saveState(); g.reduceClipRegion(clip);
            if (callerImage.isValid()) g.drawImage(callerImage, cx - r, cy - r, r * 2.0f, r * 2.0f, 0, 0, callerImage.getWidth(), callerImage.getHeight());
            else { g.setColour(juce::Colour(0xff334155)); g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f); g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(r * 0.7f, juce::Font::bold)); g.drawText("JP", static_cast<int>(cx - r), static_cast<int>(cy - r), static_cast<int>(r * 2), static_cast<int>(r * 2), juce::Justification::centred); }
            g.restoreState();
        }
        else if (screen == AppRVox)
        {
            drawHeader(g, "R-Pork (Vocal Comp)");
            float gr = juce::jlimit(0.0f, 24.0f, proc.rvoxGRDb.load());
            auto meter = juce::Rectangle<float>(44.0f, 148.0f, getWidth() - 88.0f, 22.0f);
            g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(meter, 6.0f);
            g.setColour(juce::Colour(0xfff59e0b)); g.fillRoundedRectangle(meter.withWidth((gr / 24.0f) * meter.getWidth()), 6.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            g.drawText("GR: -" + juce::String(gr, 1) + " dB", meter.toNearestInt(), juce::Justification::centred);
        }
        else if (screen == AppInsta) drawHeader(g, "InstaMix (Soundgoodizer)");
        else if (screen == AppOzone) drawHeader(g, "iMaster (Ozone Suite)");
        else if (screen == AppHalf) drawHeader(g, "HalfBaked (HalfTime)");
        else if (screen == AppSuper) drawHeader(g, "SuperPork (Supermassive)");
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
        sidePowerBtn.setBounds(getWidth() - 10, 200, 9, 86);
        homeBarBtn.setBounds(getWidth() / 2 - 65, getHeight() - 28, 130, 6);

        // 4x3 App Grid + 3 Dock Apps
        const int w = 78, h = 92, sx = 34, dx = 86;
        appPhone.setBounds(sx, 86, w, h); appInsta.setBounds(sx + dx, 86, w, h); appEq.setBounds(sx + dx * 2, 86, w, h); appShp.setBounds(sx + dx * 3, 86, w, h);
        appRVox.setBounds(sx, 198, w, h); appOzone.setBounds(sx + dx, 198, w, h); appHalf.setBounds(sx + dx * 2, 198, w, h); appSuper.setBounds(sx + dx * 3, 198, w, h);
        appSat.setBounds(sx, 310, w, h); appBit.setBounds(sx + dx, 310, w, h); appDel.setBounds(sx + dx * 2, 310, w, h); appCandy.setBounds(sx + dx * 3, 310, w, h);

        appPresets.setBounds(58, getHeight() - 138, w, h);
        appSettings.setBounds(164, getHeight() - 138, w, h);
        appFlappy.setBounds(270, getHeight() - 138, w, h);

        // App layouts
        instaMix.setBounds(28, 102, getWidth() - 56, 520);
        callerNameEditor.setBounds(44, 340, getWidth() - 88, 36); choosePhotoBtn.setBounds(64, 395, 125, 34); ringBtn.setBounds(216, 395, 125, 34);
        answerBtn.setBounds(54, 560, 130, 58); declineBtn.setBounds(222, 560, 130, 58);
        wetLabel.setBounds(143, 220, 120, 20); wetSlider.setBounds(128, 240, 150, 150);
        sizeLabel.setBounds(40, 415, 100, 20); sizeSlider.setBounds(40, 435, 100, 100); dampLabel.setBounds(153, 415, 100, 20); dampSlider.setBounds(153, 435, 100, 100); widthLabel.setBounds(266, 415, 100, 20); widthSlider.setBounds(266, 435, 100, 100);
        dryLabel.setBounds(143, 230, 120, 20); drySlider.setBounds(128, 250, 150, 150); phoneFxToggle.setBounds(115, 440, 180, 32);
        hangUpBtn.setBounds(getWidth() / 2 - 75, 585, 150, 48);

        // R-Pork
        rvoxOnToggle.setBounds(105, 105, 210, 26);
        rvoxGateLabel.setBounds(55, 195, 80, 20); rvoxGateSlider.setBounds(55, 220, 80, 310);
        rvoxCompLabel.setBounds(163, 195, 80, 20); rvoxCompSlider.setBounds(163, 220, 80, 310);
        rvoxGainLabel.setBounds(271, 195, 80, 20); rvoxGainSlider.setBounds(271, 220, 80, 310);

        // iMaster
        ozOnToggle.setBounds(120, 105, 180, 28);
        ozMaxLabel.setBounds(50, 175, 130, 20); ozMaxSlider.setBounds(50, 200, 130, 130);
        ozWidthLabel.setBounds(226, 175, 130, 20); ozWidthSlider.setBounds(226, 200, 130, 130);
        ozExciteLabel.setBounds(50, 375, 130, 20); ozExciteSlider.setBounds(50, 400, 130, 130);
        ozPunchLabel.setBounds(226, 375, 130, 20); ozPunchSlider.setBounds(226, 400, 130, 130);

        // HalfBaked
        htOnToggle.setBounds(110, 110, 200, 28); htLoopBox.setBounds(115, 165, 176, 34);
        htMixLabel.setBounds(128, 250, 150, 20); htMixSlider.setBounds(128, 275, 150, 150);

        // SuperPork
        smOnToggle.setBounds(110, 105, 200, 28);
        smMixLabel.setBounds(50, 175, 130, 20); smMixSlider.setBounds(50, 200, 130, 130);
        smDelayLabel.setBounds(226, 175, 130, 20); smDelaySlider.setBounds(226, 200, 130, 130);
        smWarpLabel.setBounds(50, 375, 130, 20); smWarpSlider.setBounds(50, 400, 130, 130);
        smFbLabel.setBounds(226, 375, 130, 20); smFbSlider.setBounds(226, 400, 130, 130);

        // DeepFry, PotatoFi, EchoGram, BeatBender, FreqTok, CandyCam, Presets, Settings, Flappy
        satOnToggle.setBounds(125, 105, 150, 28); satModeBox.setBounds(128, 150, 150, 32);
        satDriveLabel.setBounds(50, 235, 130, 20); satDriveSlider.setBounds(50, 260, 130, 130); satMixLabel.setBounds(226, 235, 130, 20); satMixSlider.setBounds(226, 260, 130, 130);

        bitOnToggle.setBounds(125, 105, 150, 28);
        bitDepthLabel.setBounds(50, 190, 130, 20); bitDepthSlider.setBounds(50, 215, 130, 130); bitRateLabel.setBounds(226, 190, 130, 20); bitRateSlider.setBounds(226, 215, 130, 130); bitMixLabel.setBounds(138, 380, 130, 20); bitMixSlider.setBounds(138, 405, 130, 130);

        delOnToggle.setBounds(125, 105, 150, 28); delPpToggle.setBounds(138, 140, 140, 28);
        delTimeLabel.setBounds(50, 205, 130, 20); delTimeSlider.setBounds(50, 230, 130, 130); delFbLabel.setBounds(226, 205, 130, 20); delFbSlider.setBounds(226, 230, 130, 130); delMixLabel.setBounds(138, 395, 130, 20); delMixSlider.setBounds(138, 420, 130, 130);

        shpOnToggle.setBounds(120, 102, 160, 26); shaperGraph.setBounds(30, 138, getWidth() - 60, 215);
        shpPresetBox.setBounds(34, 370, 175, 32); shpRateBox.setBounds(230, 370, 134, 32);
        shpMixLabel.setBounds(138, 430, 130, 20); shpMixSlider.setBounds(138, 452, 130, 130);

        eqOnToggle.setBounds(115, 100, 170, 26); eqGraph.setBounds(30, 138, getWidth() - 60, 245); eqTypeBox.setBounds(128, 400, 150, 30);
        eqFreqLabel.setBounds(40, 455, 100, 20); eqFreqSlider.setBounds(40, 475, 100, 100); eqGainLabel.setBounds(153, 455, 100, 20); eqGainSlider.setBounds(153, 475, 100, 100); eqQLabel.setBounds(266, 455, 100, 20); eqQSlider.setBounds(266, 475, 100, 100);

        candyModeBox.setBounds(93, 108, 220, 32); candyCam.setBounds(30, 158, getWidth() - 60, 460);
        for (int i = 0; i < 6; ++i) factoryPresetBtns[i].setBounds(48, 118 + i * 54, getWidth() - 96, 42);
        savePresetBtn.setBounds(48, 470, 146, 44); loadPresetBtn.setBounds(212, 470, 146, 44); presetStatusLbl.setBounds(30, 535, getWidth() - 60, 26);

        bypassToggle.setBounds(82, 115, 250, 30); masterLabel.setBounds(138, 175, 130, 20); masterSlider.setBounds(138, 198, 130, 130);
        wallpaperBox.setBounds(83, 365, 240, 34); loadWallpaperBtn.setBounds(83, 420, 240, 38);
        flappyGame.setBounds(30, 105, getWidth() - 60, getHeight() - 165);
    }

private:
    void drawHeader(juce::Graphics& g, const juce::String& title)
    {
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
        g.drawText(title, 28, 62, getWidth() - 56, 28, juce::Justification::centred);
    }

    void timerCallback() override
    {
        pulsePhase += 0.12f;
        if (isLocked) { repaint(); return; }
        if (screen == Home)
        {
            appPhone.isActiveDot = proc.apvts.getRawParameterValue("rev_wet")->load() > 0.01f;
            appInsta.isActiveDot = proc.apvts.getRawParameterValue("insta_scroll")->load() > 0.5f;
            appEq.isActiveDot = proc.apvts.getRawParameterValue("eq_on")->load() > 0.5f;
            appShp.isActiveDot = proc.apvts.getRawParameterValue("shp_on")->load() > 0.5f;
            appRVox.isActiveDot = proc.apvts.getRawParameterValue("rvox_on")->load() > 0.5f;
            appOzone.isActiveDot = proc.apvts.getRawParameterValue("oz_on")->load() > 0.5f;
            appHalf.isActiveDot = proc.apvts.getRawParameterValue("ht_on")->load() > 0.5f;
            appSuper.isActiveDot = proc.apvts.getRawParameterValue("sm_on")->load() > 0.5f;
            appSat.isActiveDot = proc.apvts.getRawParameterValue("sat_on")->load() > 0.5f;
            appBit.isActiveDot = proc.apvts.getRawParameterValue("bit_on")->load() > 0.5f;
            appDel.isActiveDot = proc.apvts.getRawParameterValue("del_on")->load() > 0.5f;
            repaint();
        }
        else if (screen == AppEQ) { eqGraph.updateSpectrum(); eqGraph.repaint(); }
        else if (screen == AppShp) { shaperGraph.repaint(); }
        else if (screen == AppCandy) { candyCam.updateData(); }
        else if (screen == AppFlappy) { flappyGame.tick(); }
        else repaint();
    }

    void setScreen(Screen s) { screen = s; updateVisibility(); }

    void updateVisibility()
    {
        const bool u = !isLocked;
        homeBarBtn.setVisible(u);
        auto show = [u](bool cond) { return u && cond; };

        const bool isHome = show(screen == Home), isInc = show(screen == CallIncoming), isAns = show(screen == CallAnswered), isDec = show(screen == CallDeclined);
        const bool isInsta = show(screen == AppInsta), isEQ = show(screen == AppEQ), isRVox = show(screen == AppRVox), isOz = show(screen == AppOzone);
        const bool isHt = show(screen == AppHalf), isSm = show(screen == AppSuper), isSat = show(screen == AppSat), isBit = show(screen == AppBit);
        const bool isDel = show(screen == AppDel), isShp = show(screen == AppShp), isCandy = show(screen == AppCandy);
        const bool isPre = show(screen == AppPresets), isSet = show(screen == AppSettings), isFlap = show(screen == AppFlappy);

        appPhone.setVisible(isHome); appInsta.setVisible(isHome); appEq.setVisible(isHome); appShp.setVisible(isHome);
        appRVox.setVisible(isHome); appOzone.setVisible(isHome); appHalf.setVisible(isHome); appSuper.setVisible(isHome);
        appSat.setVisible(isHome); appBit.setVisible(isHome); appDel.setVisible(isHome); appCandy.setVisible(isHome);
        appPresets.setVisible(isHome); appSettings.setVisible(isHome); appFlappy.setVisible(isHome);

        instaMix.setVisible(isInsta);
        callerNameEditor.setVisible(isInc); choosePhotoBtn.setVisible(isInc); ringBtn.setVisible(isInc); answerBtn.setVisible(isInc); declineBtn.setVisible(isInc);
        wetSlider.setVisible(isAns); wetLabel.setVisible(isAns); sizeSlider.setVisible(isAns); sizeLabel.setVisible(isAns); dampSlider.setVisible(isAns); dampLabel.setVisible(isAns); widthSlider.setVisible(isAns); widthLabel.setVisible(isAns);
        drySlider.setVisible(isDec); dryLabel.setVisible(isDec); phoneFxToggle.setVisible(isDec); hangUpBtn.setVisible(isAns || isDec);

        rvoxOnToggle.setVisible(isRVox); rvoxGateSlider.setVisible(isRVox); rvoxGateLabel.setVisible(isRVox); rvoxCompSlider.setVisible(isRVox); rvoxCompLabel.setVisible(isRVox); rvoxGainSlider.setVisible(isRVox); rvoxGainLabel.setVisible(isRVox);
        ozOnToggle.setVisible(isOz); ozMaxSlider.setVisible(isOz); ozMaxLabel.setVisible(isOz); ozWidthSlider.setVisible(isOz); ozWidthLabel.setVisible(isOz); ozExciteSlider.setVisible(isOz); ozExciteLabel.setVisible(isOz); ozPunchSlider.setVisible(isOz); ozPunchLabel.setVisible(isOz);
        htOnToggle.setVisible(isHt); htLoopBox.setVisible(isHt); htMixSlider.setVisible(isHt); htMixLabel.setVisible(isHt);
        smOnToggle.setVisible(isSm); smMixSlider.setVisible(isSm); smMixLabel.setVisible(isSm); smDelaySlider.setVisible(isSm); smDelayLabel.setVisible(isSm); smWarpSlider.setVisible(isSm); smWarpLabel.setVisible(isSm); smFbSlider.setVisible(isSm); smFbLabel.setVisible(isSm);

        satOnToggle.setVisible(isSat); satModeBox.setVisible(isSat); satDriveSlider.setVisible(isSat); satDriveLabel.setVisible(isSat); satMixSlider.setVisible(isSat); satMixLabel.setVisible(isSat);
        bitOnToggle.setVisible(isBit); bitDepthSlider.setVisible(isBit); bitDepthLabel.setVisible(isBit); bitRateSlider.setVisible(isBit); bitRateLabel.setVisible(isBit); bitMixSlider.setVisible(isBit); bitMixLabel.setVisible(isBit);
        delOnToggle.setVisible(isDel); delPpToggle.setVisible(isDel); delTimeSlider.setVisible(isDel); delTimeLabel.setVisible(isDel); delFbSlider.setVisible(isDel); delFbLabel.setVisible(isDel); delMixSlider.setVisible(isDel); delMixLabel.setVisible(isDel);
        shpOnToggle.setVisible(isShp); shaperGraph.setVisible(isShp); shpPresetBox.setVisible(isShp); shpRateBox.setVisible(isShp); shpMixSlider.setVisible(isShp); shpMixLabel.setVisible(isShp);
        eqOnToggle.setVisible(isEQ); eqGraph.setVisible(isEQ); eqTypeBox.setVisible(isEQ); eqFreqSlider.setVisible(isEQ); eqFreqLabel.setVisible(isEQ); eqGainSlider.setVisible(isEQ); eqGainLabel.setVisible(isEQ); eqQSlider.setVisible(isEQ); eqQLabel.setVisible(isEQ);
        candyCam.setVisible(isCandy); candyModeBox.setVisible(isCandy);
        for (auto& b : factoryPresetBtns) b.setVisible(isPre); savePresetBtn.setVisible(isPre); loadPresetBtn.setVisible(isPre); presetStatusLbl.setVisible(isPre);
        bypassToggle.setVisible(isSet); masterSlider.setVisible(isSet); masterLabel.setVisible(isSet); wallpaperBox.setVisible(isSet); loadWallpaperBtn.setVisible(isSet);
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
                    if (isWallpaper) { proc.wallpaperPath = f.getFullPathName(); customWallpaper = juce::ImageFileFormat::loadFrom(f); proc.wallpaperIdx = 5; wallpaperBox.setSelectedId(6, juce::dontSendNotification); }
                    else { proc.callerImagePath = f.getFullPathName(); callerImage = juce::ImageFileFormat::loadFrom(f); }
                    repaint();
                }
            });
    }

    void savePresetToFile()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Save Preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.pvpreset");
        fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f != juce::File()) if (auto xml = proc.apvts.copyState().createXml()) { xml->writeTo(f.withFileExtension(".pvpreset")); presetStatusLbl.setText("Saved!", juce::dontSendNotification); } });
    }

    void loadPresetFromFile()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Load Preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.pvpreset");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) if (auto xml = juce::XmlDocument::parse(f)) if (xml->hasTagName(proc.apvts.state.getType())) { proc.apvts.replaceState(juce::ValueTree::fromXml(*xml)); presetStatusLbl.setText("Loaded!", juce::dontSendNotification); } });
    }

    PhoneVerbAudioProcessor& proc;
    Screen screen = CallIncoming;
    bool isLocked = false;
    float pulsePhase = 0.0f;
    juce::Image callerImage, customWallpaper;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::TextButton sidePowerBtn, homeBarBtn;
    AppIconButton appPhone, appInsta, appEq, appShp, appRVox, appOzone, appHalf, appSuper, appSat, appBit, appDel, appCandy, appPresets, appSettings, appFlappy;
    InstaMixComponent instaMix;

    juce::TextEditor callerNameEditor; juce::TextButton choosePhotoBtn, ringBtn, answerBtn, declineBtn, hangUpBtn;
    juce::Slider wetSlider, drySlider, sizeSlider, dampSlider, widthSlider; juce::Label wetLabel, dryLabel, sizeLabel, dampLabel, widthLabel; juce::ToggleButton phoneFxToggle;

    juce::ToggleButton rvoxOnToggle; juce::Slider rvoxGateSlider, rvoxCompSlider, rvoxGainSlider; juce::Label rvoxGateLabel, rvoxCompLabel, rvoxGainLabel;
    juce::ToggleButton ozOnToggle; juce::Slider ozMaxSlider, ozWidthSlider, ozExciteSlider, ozPunchSlider; juce::Label ozMaxLabel, ozWidthLabel, ozExciteLabel, ozPunchLabel;
    juce::ToggleButton htOnToggle; juce::ComboBox htLoopBox; juce::Slider htMixSlider; juce::Label htMixLabel;
    juce::ToggleButton smOnToggle; juce::Slider smMixSlider, smDelaySlider, smWarpSlider, smFbSlider; juce::Label smMixLabel, smDelayLabel, smWarpLabel, smFbLabel;

    juce::ToggleButton satOnToggle; juce::ComboBox satModeBox; juce::Slider satDriveSlider, satMixSlider; juce::Label satDriveLabel, satMixLabel;
    juce::ToggleButton bitOnToggle; juce::Slider bitDepthSlider, bitRateSlider, bitMixSlider; juce::Label bitDepthLabel, bitRateLabel, bitMixLabel;
    juce::ToggleButton delOnToggle, delPpToggle; juce::Slider delTimeSlider, delFbSlider, delMixSlider; juce::Label delTimeLabel, delFbLabel, delMixLabel;
    juce::ToggleButton shpOnToggle; ShaperGraphComponent shaperGraph; juce::ComboBox shpPresetBox, shpRateBox; juce::Slider shpMixSlider; juce::Label shpMixLabel;
    juce::ToggleButton eqOnToggle; EQGraphComponent eqGraph; juce::ComboBox eqTypeBox; juce::Slider eqFreqSlider, eqGainSlider, eqQSlider; juce::Label eqFreqLabel, eqGainLabel, eqQLabel;
    CandyCamComponent candyCam; juce::ComboBox candyModeBox;
    std::array<juce::TextButton, 6> factoryPresetBtns; juce::TextButton savePresetBtn, loadPresetBtn; juce::Label presetStatusLbl;
    juce::ToggleButton bypassToggle; juce::Slider masterSlider; juce::Label masterLabel; juce::ComboBox wallpaperBox; juce::TextButton loadWallpaperBtn;
    FlappyPorkGame flappyGame;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<ButtonAtt> bypassAtt, phoneFxAtt, rvoxOnAtt, ozOnAtt, htOnAtt, smOnAtt, satOnAtt, bitOnAtt, delOnAtt, delPpAtt, shpOnAtt, eqOnAtt;
    std::unique_ptr<SliderAtt> masterAtt, wetAtt, dryAtt, sizeAtt, dampAtt, widthAtt, rvoxGateAtt, rvoxCompAtt, rvoxGainAtt;
    std::unique_ptr<SliderAtt> ozMaxAtt, ozWidthAtt, ozExciteAtt, ozPunchAtt, htMixAtt, smMixAtt, smDelayAtt, smWarpAtt, smFbAtt;
    std::unique_ptr<SliderAtt> satDriveAtt, satMixAtt, bitDepthAtt, bitRateAtt, bitMixAtt, delTimeAtt, delFbAtt, delMixAtt, shpMixAtt, eqFreqAtt, eqGainAtt, eqQAtt;
    std::unique_ptr<ComboAtt> htLoopAtt, satModeAtt, shpRateAtt, eqTypeAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessorEditor)
};

juce::AudioProcessorEditor* PhoneVerbAudioProcessor::createEditor() { return new PhoneVerbAudioProcessorEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PhoneVerbAudioProcessor(); }
