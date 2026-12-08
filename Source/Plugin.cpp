#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

// ==============================================================================
// Pure C++ Biquad Filter (No juce_dsp module required)
// ==============================================================================
struct BiquadFilter
{
    enum Type { LowCut = 0, LowShelf, Bell, HighShelf, HighCut, BandPass };

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1[2] = { 0.0, 0.0 };
    double z2[2] = { 0.0, 0.0 };

    void reset()
    {
        z1[0] = z1[1] = z2[0] = z2[1] = 0.0;
    }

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
                b0 = (1.0 + cosW0) * 0.5;
                b1 = -(1.0 + cosW0);
                b2 = (1.0 + cosW0) * 0.5;
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosW0;
                a2 = 1.0 - alpha;
                break;
            case HighCut:
                b0 = (1.0 - cosW0) * 0.5;
                b1 = 1.0 - cosW0;
                b2 = (1.0 - cosW0) * 0.5;
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosW0;
                a2 = 1.0 - alpha;
                break;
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
            case BandPass:
                b0 = alpha;
                b1 = 0.0;
                b2 = -alpha;
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosW0;
                a2 = 1.0 - alpha;
                break;
            case Bell:
            default:
                b0 = 1.0 + alpha * A;
                b1 = -2.0 * cosW0;
                b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A;
                a1 = -2.0 * cosW0;
                a2 = 1.0 - alpha / A;
                break;
        }

        b0 /= a0; b1 /= a0; b2 /= a0;
        a1 /= a0; a2 /= a0;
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
        const double cosW = std::cos(w);
        const double cos2W = std::cos(2.0 * w);
        const double num = b0 * b0 + b1 * b1 + b2 * b2 + 2.0 * (b0 * b1 + b1 * b2) * cosW + 2.0 * b0 * b2 * cos2W;
        const double den = 1.0 + a1 * a1 + a2 * a2 + 2.0 * (a1 + a1 * a2) * cosW + 2.0 * a2 * cos2W;
        const double mag = std::sqrt(std::max(1e-12, num / std::max(1e-12, den)));
        return 20.0 * std::log10(std::max(1e-6, mag));
    }
};

// ==============================================================================
// Audio Processor
// ==============================================================================
class PhoneVerbAudioProcessor : public juce::AudioProcessor
{
public:
    PhoneVerbAudioProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts(*this, nullptr, "PARAMS", createParameters())
    {
    }

    void prepareToPlay(double sampleRate, int /*samplesPerBlock*/) override
    {
        currentSampleRate = sampleRate;
        reverb.setSampleRate(sampleRate);
        reverb.reset();

        for (auto& f : eqFilters) f.reset();
        phoneHP.reset();
        phoneLP.reset();
        phoneHP.update(BiquadFilter::LowCut, sampleRate, 320.0, 0.8, 0.0);
        phoneLP.update(BiquadFilter::HighCut, sampleRate, 3200.0, 0.8, 0.0);

        limEnv = 1.0f;
        crushCounter = 0;
        crushHold[0] = crushHold[1] = 0.0f;
        ringPhase1 = ringPhase2 = ringCadence = 0.0;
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

        // 1. Update EQ Filters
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

        // 2. Read other params
        const bool bitOn = apvts.getRawParameterValue("bit_on")->load() > 0.5f;
        const float bitDepth = apvts.getRawParameterValue("bit_depth")->load();
        const int downsample = std::max(1, static_cast<int>(apvts.getRawParameterValue("bit_rate")->load()));
        const float bitMix = apvts.getRawParameterValue("bit_mix")->load();

        const bool satOn = apvts.getRawParameterValue("sat_on")->load() > 0.5f;
        const float satDrive = apvts.getRawParameterValue("sat_drive")->load();
        const float satMix = apvts.getRawParameterValue("sat_mix")->load();
        const int satMode = static_cast<int>(apvts.getRawParameterValue("sat_mode")->load());

        const bool phoneFxOn = apvts.getRawParameterValue("phone_fx")->load() > 0.5f;
        const bool ringOn = ringtonePlaying.load();

        const bool limOn = apvts.getRawParameterValue("lim_on")->load() > 0.5f;
        const float limThresh = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("lim_thresh")->load());
        const float limCeil = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("lim_ceil")->load());
        const float limRelMs = apvts.getRawParameterValue("lim_rel")->load();
        const float relCoeff = std::exp(-1.0f / (0.001f * limRelMs * static_cast<float>(currentSampleRate)));

        // Process EQ -> Bitcrusher -> Saturation -> Phone FX
        const float levels = std::pow(2.0f, bitDepth) - 1.0f;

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

            const bool updateCrush = (++crushCounter >= downsample);
            if (updateCrush) crushCounter = 0;

            for (int ch = 0; ch < numCh; ++ch)
            {
                float s = buffer.getSample(ch, i) + ringSample;

                // Parametric EQ
                if (eqOn)
                {
                    for (int b = 0; b < 5; ++b)
                        s = eqFilters[b].process(ch, s);
                }

                // Bitcrusher
                if (bitOn)
                {
                    if (updateCrush)
                    {
                        float qSample = std::round(s * levels) / std::max(1.0f, levels);
                        crushHold[ch] = qSample;
                    }
                    s = s * (1.0f - bitMix) + crushHold[ch] * bitMix;
                }

                // Saturation
                if (satOn)
                {
                    const float dryS = s;
                    const float g = 1.0f + satDrive * 14.0f;
                    float wetS = s * g;
                    if (satMode == 0) // Tape
                        wetS = std::tanh(wetS);
                    else if (satMode == 1) // Tube (asymmetric)
                        wetS = (wetS >= 0.0f) ? std::tanh(wetS * 1.2f) : (wetS / (1.0f + std::abs(wetS)));
                    else // Fuzz
                        wetS = juce::jlimit(-0.85f, 0.85f, std::tanh(wetS * 2.5f) * 1.25f);

                    s = dryS * (1.0f - satMix) + wetS * satMix;
                }

                // Phone Line FX
                if (phoneFxOn)
                {
                    s = phoneHP.process(ch, s);
                    s = phoneLP.process(ch, s);
                    s = std::tanh(s * 1.8f) * 0.85f;
                }

                buffer.setSample(ch, i, s);
            }
        }

        // 3. Reverb (Phone Call)
        juce::Reverb::Parameters rp;
        rp.wetLevel = apvts.getRawParameterValue("rev_wet")->load();
        rp.dryLevel = apvts.getRawParameterValue("rev_dry")->load();
        rp.roomSize = apvts.getRawParameterValue("rev_size")->load();
        rp.damping = apvts.getRawParameterValue("rev_damp")->load();
        rp.width = apvts.getRawParameterValue("rev_width")->load();
        rp.freezeMode = 0.0f;
        reverb.setParameters(rp);

        if (numCh == 2)
            reverb.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), numSamples);
        else if (numCh == 1)
            reverb.processMono(buffer.getWritePointer(0), numSamples);

        // 4. Limiter
        float maxGR = 0.0f;
        if (limOn)
        {
            const float makeup = limCeil / std::max(0.001f, limThresh);
            for (int i = 0; i < numSamples; ++i)
            {
                float peak = 0.0f;
                for (int ch = 0; ch < numCh; ++ch)
                    peak = std::max(peak, std::abs(buffer.getSample(ch, i)));

                float targetGain = (peak > limThresh) ? (limThresh / peak) : 1.0f;
                if (targetGain < limEnv)
                    limEnv = targetGain; // instant attack
                else
                    limEnv = targetGain + relCoeff * (limEnv - targetGain);

                const float grDb = -juce::Decibels::gainToDecibels(limEnv);
                if (grDb > maxGR) maxGR = grDb;

                const float totalGain = limEnv * makeup;
                for (int ch = 0; ch < numCh; ++ch)
                {
                    float out = buffer.getSample(ch, i) * totalGain;
                    buffer.setSample(ch, i, juce::jlimit(-limCeil, limCeil, out));
                }
            }
        }
        currentGRDb.store(maxGR);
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
            apvts.replaceState(tree);
        }
    }

    double getEqCurveDb(double freq) const
    {
        double total = 0.0;
        for (int b = 0; b < 5; ++b)
            total += eqFilters[b].getMagnitudeDb(freq, currentSampleRate);
        return total;
    }

    juce::AudioProcessorValueTreeState apvts;
    juce::String callerName = "John Pork";
    juce::String callerImagePath;
    std::atomic<bool> ringtonePlaying { false };
    std::atomic<float> currentGRDb { 0.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
    {
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

        // Reverb / Phone
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_wet", "Wet", 0.0f, 1.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_dry", "Dry", 0.0f, 1.0f, 0.85f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_size", "Room Size", 0.0f, 1.0f, 0.65f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_damp", "Damping", 0.0f, 1.0f, 0.4f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_width", "Width", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("phone_fx", "Phone Line FX", false));

        // Saturation
        p.push_back(std::make_unique<juce::AudioParameterBool>("sat_on", "Sat On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_drive", "Drive", 0.0f, 1.0f, 0.35f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_mix", "Sat Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("sat_mode", "Sat Mode", juce::StringArray{ "Tape", "Tube", "Fuzz" }, 0));

        // Limiter
        p.push_back(std::make_unique<juce::AudioParameterBool>("lim_on", "Lim On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("lim_thresh", "Threshold", -24.0f, 0.0f, -6.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("lim_ceil", "Ceiling", -12.0f, 0.0f, -0.3f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("lim_rel", "Release", 10.0f, 500.0f, 80.0f));

        // Bitcrusher
        p.push_back(std::make_unique<juce::AudioParameterBool>("bit_on", "Bit On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_depth", "Bit Depth", 2.0f, 16.0f, 8.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_rate", "Downsample", 1.0f, 32.0f, 4.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_mix", "Bit Mix", 0.0f, 1.0f, 1.0f));

        // 5-Band Parametric EQ
        p.push_back(std::make_unique<juce::AudioParameterBool>("eq_on", "EQ On", true));
        const float defFreqs[5] = { 80.0f, 250.0f, 1000.0f, 3500.0f, 10000.0f };
        const int defTypes[5] = { 1, 2, 2, 2, 3 }; // LowShelf, Bell, Bell, Bell, HighShelf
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
    float limEnv = 1.0f;
    int crushCounter = 0;
    float crushHold[2] = { 0.0f, 0.0f };
    double ringPhase1 = 0.0, ringPhase2 = 0.0, ringCadence = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessor)
};

// ==============================================================================
// Interactive Parametric EQ Graph Component
// ==============================================================================
class EQGraphComponent : public juce::Component
{
public:
    EQGraphComponent(PhoneVerbAudioProcessor& p, std::function<void(int)> onSelect)
        : proc(p), onBandSelected(std::move(onSelect))
    {
    }

    int selectedBand = 2;

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff10131c));
        g.fillRoundedRectangle(b, 12.0f);
        g.setColour(juce::Colour(0xff2a3245));
        g.drawRoundedRectangle(b, 12.0f, 1.0f);

        // Grid lines
        const float freqs[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        for (float f : freqs)
        {
            float x = freqToX(f, b);
            g.drawVerticalLine(static_cast<int>(x), b.getY(), b.getBottom());
        }
        g.drawHorizontalLine(static_cast<int>(b.getCentreY()), b.getX(), b.getRight());

        // EQ Curve
        juce::Path curve;
        const int steps = 140;
        for (int i = 0; i <= steps; ++i)
        {
            float norm = static_cast<float>(i) / steps;
            double freq = 20.0 * std::pow(1000.0, norm);
            double db = juce::jlimit(-18.0, 18.0, proc.getEqCurveDb(freq));
            float x = b.getX() + norm * b.getWidth();
            float y = dbToY(static_cast<float>(db), b);
            if (i == 0) curve.startNewSubPath(x, y);
            else curve.lineTo(x, y);
        }

        juce::Path fill = curve;
        fill.lineTo(b.getRight(), b.getCentreY());
        fill.lineTo(b.getX(), b.getCentreY());
        fill.closeSubPath();
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.18f));
        g.fillPath(fill);

        g.setColour(juce::Colour(0xff38bdf8));
        g.strokePath(curve, juce::PathStrokeType(2.2f));

        // Band Nodes
        const juce::Colour bandCols[5] = {
            juce::Colour(0xfff43f5e), juce::Colour(0xfff59e0b),
            juce::Colour(0xff10b981), juce::Colour(0xff38bdf8), juce::Colour(0xffa855f7)
        };

        for (int i = 0; i < 5; ++i)
        {
            float f = proc.apvts.getRawParameterValue("eq_f" + juce::String(i))->load();
            float db = proc.apvts.getRawParameterValue("eq_g" + juce::String(i))->load();
            float x = freqToX(f, b);
            float y = dbToY(db, b);
            float r = (i == selectedBand) ? 9.0f : 7.0f;

            g.setColour(bandCols[i].withAlpha(i == selectedBand ? 0.35f : 0.15f));
            g.fillEllipse(x - r - 4, y - r - 4, (r + 4) * 2, (r + 4) * 2);
            g.setColour(bandCols[i]);
            g.fillEllipse(x - r, y - r, r * 2, r * 2);
            g.setColour(juce::Colours::white);
            g.setFont(juce::Font(10.0f, juce::Font::bold));
            g.drawText(juce::String(i + 1), static_cast<int>(x - r), static_cast<int>(y - r),
                       static_cast<int>(r * 2), static_cast<int>(r * 2), juce::Justification::centred);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        auto b = getLocalBounds().toFloat();
        int best = -1;
        float bestDist = 26.0f;
        for (int i = 0; i < 5; ++i)
        {
            float x = freqToX(proc.apvts.getRawParameterValue("eq_f" + juce::String(i))->load(), b);
            float y = dbToY(proc.apvts.getRawParameterValue("eq_g" + juce::String(i))->load(), b);
            float d = e.position.getDistanceFrom({ x, y });
            if (d < bestDist) { bestDist = d; best = i; }
        }
        if (best >= 0)
        {
            selectedBand = best;
            draggingBand = best;
            if (onBandSelected) onBandSelected(selectedBand);
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (draggingBand < 0) return;
        auto b = getLocalBounds().toFloat();
        float normX = juce::jlimit(0.0f, 1.0f, (e.position.x - b.getX()) / b.getWidth());
        float freq = 20.0f * std::pow(1000.0f, normX);
        float db = juce::jlimit(-18.0f, 18.0f, (b.getCentreY() - e.position.y) / (b.getHeight() * 0.5f) * 18.0f);

        if (auto* pf = proc.apvts.getParameter("eq_f" + juce::String(draggingBand)))
            pf->setValueNotifyingHost(pf->convertTo0to1(freq));
        if (auto* pg = proc.apvts.getParameter("eq_g" + juce::String(draggingBand)))
            pg->setValueNotifyingHost(pg->convertTo0to1(db));
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override { draggingBand = -1; }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (auto* pq = proc.apvts.getParameter("eq_q" + juce::String(selectedBand)))
        {
            float cur = proc.apvts.getRawParameterValue("eq_q" + juce::String(selectedBand))->load();
            float next = juce::jlimit(0.2f, 12.0f, cur + wheel.deltaY * 1.5f);
            pq->setValueNotifyingHost(pq->convertTo0to1(next));
            repaint();
        }
    }

private:
    static float freqToX(float f, juce::Rectangle<float> b)
    {
        float norm = std::log10(juce::jlimit(20.0f, 20000.0f, f) / 20.0f) / 3.0f;
        return b.getX() + norm * b.getWidth();
    }
    static float dbToY(float db, juce::Rectangle<float> b)
    {
        return b.getCentreY() - (db / 18.0f) * (b.getHeight() * 0.46f);
    }

    PhoneVerbAudioProcessor& proc;
    std::function<void(int)> onBandSelected;
    int draggingBand = -1;
};

// ==============================================================================
// Smartphone Editor UI
// ==============================================================================
class PhoneVerbAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    enum Screen { Home, CallIncoming, CallAnswered, CallDeclined, AppEQ, AppSat, AppLim, AppBit };

    explicit PhoneVerbAudioProcessorEditor(PhoneVerbAudioProcessor& p)
        : AudioProcessorEditor(&p), proc(p), eqGraph(p, [this](int b) { selectEqBand(b); })
    {
        setSize(380, 720);

        if (proc.callerImagePath.isNotEmpty())
            callerImage = juce::ImageFileFormat::loadFrom(juce::File(proc.callerImagePath));

        // --- Home Screen App Buttons ---
        auto setupAppBtn = [this](juce::TextButton& btn, const juce::String& text, juce::Colour col, Screen target)
        {
            btn.setButtonText(text);
            btn.setColour(juce::TextButton::buttonColourId, col);
            btn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
            btn.onClick = [this, target] { setScreen(target); };
            addChildComponent(btn);
        };
        setupAppBtn(appPhoneBtn, "Phone\n(Reverb)", juce::Colour(0xff22c55e), CallIncoming);
        setupAppBtn(appEqBtn, "Parametric\nEQ", juce::Colour(0xff0ea5e9), AppEQ);
        setupAppBtn(appSatBtn, "Saturation", juce::Colour(0xfff97316), AppSat);
        setupAppBtn(appLimBtn, "Limiter", juce::Colour(0xffef4444), AppLim);
        setupAppBtn(appBitBtn, "Bitcrusher", juce::Colour(0xffa855f7), AppBit);

        // --- Home Bar ---
        homeBarBtn.setButtonText("Home");
        homeBarBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff27272a));
        homeBarBtn.onClick = [this] { proc.ringtonePlaying.store(false); setScreen(Home); };
        addAndMakeVisible(homeBarBtn);

        // --- Phone Call Controls ---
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
        choosePhotoBtn.onClick = [this] { openPhotoChooser(); };
        addChildComponent(choosePhotoBtn);

        ringBtn.setButtonText("Ringtone: OFF");
        ringBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        ringBtn.onClick = [this]
        {
            bool next = !proc.ringtonePlaying.load();
            proc.ringtonePlaying.store(next);
            ringBtn.setButtonText(next ? "Ringtone: ON" : "Ringtone: OFF");
        };
        addChildComponent(ringBtn);

        answerBtn.setButtonText("Answer");
        answerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff22c55e));
        answerBtn.onClick = [this]
        {
            proc.ringtonePlaying.store(false);
            ringBtn.setButtonText("Ringtone: OFF");
            if (proc.apvts.getRawParameterValue("rev_wet")->load() <= 0.001f)
                if (auto* pw = proc.apvts.getParameter("rev_wet"))
                    pw->setValueNotifyingHost(0.35f);
            setScreen(CallAnswered);
        };
        addChildComponent(answerBtn);

        declineBtn.setButtonText("Decline");
        declineBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffef4444));
        declineBtn.onClick = [this]
        {
            proc.ringtonePlaying.store(false);
            ringBtn.setButtonText("Ringtone: OFF");
            setScreen(CallDeclined);
        };
        addChildComponent(declineBtn);

        hangUpBtn.setButtonText("Hang Up");
        hangUpBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffef4444));
        hangUpBtn.onClick = [this] { setScreen(CallIncoming); };
        addChildComponent(hangUpBtn);

        // --- Helper for Rotary Knobs ---
        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            s.setColour(juce::Slider::rotarySliderFillColourId, accent);
            s.setColour(juce::Slider::thumbColourId, juce::Colours::white);
            addChildComponent(s);

            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::Font(13.0f, juce::Font::bold));
            l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
            addChildComponent(l);
        };

        // Reverb Knobs
        setupKnob(wetSlider, wetLabel, "WET", juce::Colour(0xff22c55e));
        setupKnob(drySlider, dryLabel, "DRY", juce::Colour(0xffef4444));
        setupKnob(sizeSlider, sizeLabel, "SIZE", juce::Colour(0xff38bdf8));
        setupKnob(dampSlider, dampLabel, "DAMP", juce::Colour(0xff38bdf8));
        setupKnob(widthSlider, widthLabel, "WIDTH", juce::Colour(0xff38bdf8));
        phoneFxToggle.setButtonText("Phone Line FX (Bandpass)");
        addChildComponent(phoneFxToggle);

        // Saturation
        satOnToggle.setButtonText("Enable Saturation");
        addChildComponent(satOnToggle);
        setupKnob(satDriveSlider, satDriveLabel, "DRIVE", juce::Colour(0xfff97316));
        setupKnob(satMixSlider, satMixLabel, "MIX", juce::Colour(0xfff97316));
        satModeBox.addItemList({ "Tape", "Tube", "Fuzz" }, 1);
        addChildComponent(satModeBox);

        // Limiter
        limOnToggle.setButtonText("Enable Limiter");
        addChildComponent(limOnToggle);
        setupKnob(limThreshSlider, limThreshLabel, "THRESH (dB)", juce::Colour(0xffef4444));
        setupKnob(limCeilSlider, limCeilLabel, "CEILING (dB)", juce::Colour(0xffef4444));
        setupKnob(limRelSlider, limRelLabel, "RELEASE (ms)", juce::Colour(0xffef4444));

        // Bitcrusher
        bitOnToggle.setButtonText("Enable Bitcrusher");
        addChildComponent(bitOnToggle);
        setupKnob(bitDepthSlider, bitDepthLabel, "BITS", juce::Colour(0xffa855f7));
        setupKnob(bitRateSlider, bitRateLabel, "DOWNSAMPLE", juce::Colour(0xffa855f7));
        setupKnob(bitMixSlider, bitMixLabel, "MIX", juce::Colour(0xffa855f7));

        // EQ
        eqOnToggle.setButtonText("Enable Parametric EQ");
        addChildComponent(eqOnToggle);
        addChildComponent(eqGraph);
        eqTypeBox.addItemList({ "Low Cut", "Low Shelf", "Bell", "High Shelf", "High Cut" }, 1);
        addChildComponent(eqTypeBox);
        setupKnob(eqFreqSlider, eqFreqLabel, "FREQ", juce::Colour(0xff38bdf8));
        setupKnob(eqGainSlider, eqGainLabel, "GAIN", juce::Colour(0xff38bdf8));
        setupKnob(eqQSlider, eqQLabel, "Q", juce::Colour(0xff38bdf8));

        // Attachments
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

        eqOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "eq_on", eqOnToggle);
        selectEqBand(2);

        setScreen(CallIncoming);
        startTimerHz(30);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff09090b));

        // Phone Bezel
        auto phone = getLocalBounds().reduced(10).toFloat();
        g.setColour(juce::Colour(0xff14161f));
        g.fillRoundedRectangle(phone, 34.0f);
        g.setColour(juce::Colour(0xff3f3f46));
        g.drawRoundedRectangle(phone, 34.0f, 3.0f);

        // Dynamic Island / Notch
        g.setColour(juce::Colours::black);
        g.fillRoundedRectangle(phone.getCentreX() - 48.0f, phone.getY() + 10.0f, 96.0f, 22.0f, 11.0f);

        // Status Bar
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.setFont(juce::Font(12.0f, juce::Font::bold));
        g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), 30, 18, 60, 20, juce::Justification::left);
        g.drawText("5G  100%", getWidth() - 105, 18, 75, 20, juce::Justification::right);

        // Screen-specific graphics
        if (screen == Home)
        {
            g.setColour(juce::Colours::white);
            g.setFont(juce::Font(22.0f, juce::Font::bold));
            g.drawText("PhoneVerb OS", 24, 65, getWidth() - 48, 30, juce::Justification::centred);
            g.setColour(juce::Colour(0xff94a3b8));
            g.setFont(juce::Font(12.0f));
            g.drawText("Tap an app to open  |  Green dot = Active", 24, 95, getWidth() - 48, 20, juce::Justification::centred);
        }
        else if (screen == CallIncoming || screen == CallAnswered || screen == CallDeclined)
        {
            // Pulsing Caller Avatar
            const float cx = getWidth() * 0.5f;
            const float cy = (screen == CallIncoming) ? 230.0f : 135.0f;
            const float r = (screen == CallIncoming) ? 68.0f : 42.0f;

            if (screen == CallIncoming)
            {
                float pulse = 0.5f + 0.5f * std::sin(pulsePhase);
                g.setColour(juce::Colour(0xff22c55e).withAlpha(0.25f * (1.0f - pulse)));
                float pr = r + 10.0f + pulse * 26.0f;
                g.fillEllipse(cx - pr, cy - pr, pr * 2.0f, pr * 2.0f);
            }

            juce::Path clip;
            clip.addEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
            g.saveState();
            g.reduceClipRegion(clip);
            if (callerImage.isValid())
            {
                g.drawImage(callerImage, cx - r, cy - r, r * 2.0f, r * 2.0f,
                            0, 0, callerImage.getWidth(), callerImage.getHeight());
            }
            else
            {
                g.setColour(juce::Colour(0xff334155));
                g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
                g.setColour(juce::Colours::white);
                g.setFont(juce::Font(r * 0.7f, juce::Font::bold));
                g.drawText("JP", static_cast<int>(cx - r), static_cast<int>(cy - r),
                           static_cast<int>(r * 2), static_cast<int>(r * 2), juce::Justification::centred);
            }
            g.restoreState();

            g.setColour(juce::Colours::white.withAlpha(0.25f));
            g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 2.0f);

            g.setColour(juce::Colour(0xff94a3b8));
            g.setFont(juce::Font(13.0f));
            juce::String status = (screen == CallIncoming) ? "Incoming Call..."
                                : (screen == CallAnswered) ? "Connected - Reverb Active"
                                                           : "Call Declined - Dry Control";
            g.drawText(status, 24, static_cast<int>(cy + r + 8), getWidth() - 48, 20, juce::Justification::centred);
        }
        else if (screen == AppLim)
        {
            // Live Gain Reduction Meter
            g.setColour(juce::Colours::white);
            g.setFont(juce::Font(20.0f, juce::Font::bold));
            g.drawText("Limiter", 24, 60, getWidth() - 48, 28, juce::Justification::centred);

            float gr = juce::jlimit(0.0f, 24.0f, proc.currentGRDb.load());
            auto meterBg = juce::Rectangle<float>(40.0f, 150.0f, getWidth() - 80.0f, 24.0f);
            g.setColour(juce::Colour(0xff1e293b));
            g.fillRoundedRectangle(meterBg, 6.0f);
            float w = (gr / 24.0f) * meterBg.getWidth();
            g.setColour(juce::Colour(0xffef4444));
            g.fillRoundedRectangle(meterBg.withWidth(w), 6.0f);
            g.setColour(juce::Colours::white);
            g.setFont(juce::Font(12.0f, juce::Font::bold));
            g.drawText("GR: -" + juce::String(gr, 1) + " dB", meterBg.toNearestInt(), juce::Justification::centred);
        }
        else
        {
            juce::String title = (screen == AppEQ) ? "Parametric EQ"
                               : (screen == AppSat) ? "Saturation" : "Bitcrusher";
            g.setColour(juce::Colours::white);
            g.setFont(juce::Font(20.0f, juce::Font::bold));
            g.drawText(title, 24, 60, getWidth() - 48, 28, juce::Justification::centred);
        }
    }

    void resized() override
    {
        homeBarBtn.setBounds(getWidth() / 2 - 70, getHeight() - 46, 140, 26);

        // Home Grid
        appPhoneBtn.setBounds(45, 145, 130, 110);
        appEqBtn.setBounds(205, 145, 130, 110);
        appSatBtn.setBounds(45, 280, 130, 110);
        appLimBtn.setBounds(205, 280, 130, 110);
        appBitBtn.setBounds(125, 415, 130, 110);

        // Incoming Call
        callerNameEditor.setBounds(40, 335, getWidth() - 80, 36);
        choosePhotoBtn.setBounds(60, 390, 120, 32);
        ringBtn.setBounds(200, 390, 120, 32);
        answerBtn.setBounds(50, 540, 125, 58);
        declineBtn.setBounds(205, 540, 125, 58);

        // Answered (Wet + Reverb Knobs)
        wetLabel.setBounds(130, 215, 120, 20);
        wetSlider.setBounds(115, 235, 150, 150);
        sizeLabel.setBounds(30, 405, 100, 20);
        sizeSlider.setBounds(30, 425, 100, 100);
        dampLabel.setBounds(140, 405, 100, 20);
        dampSlider.setBounds(140, 425, 100, 100);
        widthLabel.setBounds(250, 405, 100, 20);
        widthSlider.setBounds(250, 425, 100, 100);

        // Declined (Dry + Phone FX)
        dryLabel.setBounds(130, 225, 120, 20);
        drySlider.setBounds(115, 245, 150, 150);
        phoneFxToggle.setBounds(85, 430, 210, 32);

        hangUpBtn.setBounds(getWidth() / 2 - 75, 565, 150, 48);

        // Saturation
        satOnToggle.setBounds(115, 105, 160, 28);
        satModeBox.setBounds(115, 150, 150, 32);
        satDriveLabel.setBounds(45, 230, 130, 20);
        satDriveSlider.setBounds(45, 255, 130, 130);
        satMixLabel.setBounds(205, 230, 130, 20);
        satMixSlider.setBounds(205, 255, 130, 130);

        // Limiter
        limOnToggle.setBounds(125, 105, 140, 28);
        limThreshLabel.setBounds(45, 215, 130, 20);
        limThreshSlider.setBounds(45, 238, 130, 130);
        limCeilLabel.setBounds(205, 215, 130, 20);
        limCeilSlider.setBounds(205, 238, 130, 130);
        limRelLabel.setBounds(125, 395, 130, 20);
        limRelSlider.setBounds(125, 418, 130, 130);

        // Bitcrusher
        bitOnToggle.setBounds(115, 105, 160, 28);
        bitDepthLabel.setBounds(45, 185, 130, 20);
        bitDepthSlider.setBounds(45, 208, 130, 130);
        bitRateLabel.setBounds(205, 185, 130, 20);
        bitRateSlider.setBounds(205, 208, 130, 130);
        bitMixLabel.setBounds(125, 365, 130, 20);
        bitMixSlider.setBounds(125, 388, 130, 130);

        // EQ
        eqOnToggle.setBounds(105, 98, 180, 26);
        eqGraph.setBounds(26, 135, getWidth() - 52, 230);
        eqTypeBox.setBounds(115, 385, 150, 30);
        eqFreqLabel.setBounds(30, 440, 100, 20);
        eqFreqSlider.setBounds(30, 460, 100, 100);
        eqGainLabel.setBounds(140, 440, 100, 20);
        eqGainSlider.setBounds(140, 460, 100, 100);
        eqQLabel.setBounds(250, 440, 100, 20);
        eqQSlider.setBounds(250, 460, 100, 100);
    }

private:
    void timerCallback() override
    {
        pulsePhase += 0.12f;
        if (screen == CallIncoming || screen == AppLim || screen == AppEQ)
            repaint();
    }

    void setScreen(Screen s)
    {
        screen = s;
        const bool isHome = (s == Home);
        const bool isInc = (s == CallIncoming);
        const bool isAns = (s == CallAnswered);
        const bool isDec = (s == CallDeclined);
        const bool isEQ = (s == AppEQ);
        const bool isSat = (s == AppSat);
        const bool isLim = (s == AppLim);
        const bool isBit = (s == AppBit);

        appPhoneBtn.setVisible(isHome);
        appEqBtn.setVisible(isHome);
        appSatBtn.setVisible(isHome);
        appLimBtn.setVisible(isHome);
        appBitBtn.setVisible(isHome);

        callerNameEditor.setVisible(isInc);
        choosePhotoBtn.setVisible(isInc);
        ringBtn.setVisible(isInc);
        answerBtn.setVisible(isInc);
        declineBtn.setVisible(isInc);

        wetSlider.setVisible(isAns); wetLabel.setVisible(isAns);
        sizeSlider.setVisible(isAns); sizeLabel.setVisible(isAns);
        dampSlider.setVisible(isAns); dampLabel.setVisible(isAns);
        widthSlider.setVisible(isAns); widthLabel.setVisible(isAns);

        drySlider.setVisible(isDec); dryLabel.setVisible(isDec);
        phoneFxToggle.setVisible(isDec);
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

        eqOnToggle.setVisible(isEQ); eqGraph.setVisible(isEQ); eqTypeBox.setVisible(isEQ);
        eqFreqSlider.setVisible(isEQ); eqFreqLabel.setVisible(isEQ);
        eqGainSlider.setVisible(isEQ); eqGainLabel.setVisible(isEQ);
        eqQSlider.setVisible(isEQ); eqQLabel.setVisible(isEQ);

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

    void openPhotoChooser()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Choose Caller Photo", juce::File(), "*.png;*.jpg;*.jpeg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f.existsAsFile())
                {
                    proc.callerImagePath = f.getFullPathName();
                    callerImage = juce::ImageFileFormat::loadFrom(f);
                    repaint();
                }
            });
    }

    PhoneVerbAudioProcessor& proc;
    Screen screen = CallIncoming;
    float pulsePhase = 0.0f;
    juce::Image callerImage;
    std::unique_ptr<juce::FileChooser> fileChooser;

    // UI Controls
    juce::TextButton appPhoneBtn, appEqBtn, appSatBtn, appLimBtn, appBitBtn, homeBarBtn;
    juce::TextEditor callerNameEditor;
    juce::TextButton choosePhotoBtn, ringBtn, answerBtn, declineBtn, hangUpBtn;

    juce::Slider wetSlider, drySlider, sizeSlider, dampSlider, widthSlider;
    juce::Label wetLabel, dryLabel, sizeLabel, dampLabel, widthLabel;
    juce::ToggleButton phoneFxToggle;

    juce::ToggleButton satOnToggle;
    juce::ComboBox satModeBox;
    juce::Slider satDriveSlider, satMixSlider;
    juce::Label satDriveLabel, satMixLabel;

    juce::ToggleButton limOnToggle;
    juce::Slider limThreshSlider, limCeilSlider, limRelSlider;
    juce::Label limThreshLabel, limCeilLabel, limRelLabel;

    juce::ToggleButton bitOnToggle;
    juce::Slider bitDepthSlider, bitRateSlider, bitMixSlider;
    juce::Label bitDepthLabel, bitRateLabel, bitMixLabel;

    juce::ToggleButton eqOnToggle;
    EQGraphComponent eqGraph;
    juce::ComboBox eqTypeBox;
    juce::Slider eqFreqSlider, eqGainSlider, eqQSlider;
    juce::Label eqFreqLabel, eqGainLabel, eqQLabel;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<SliderAtt> wetAtt, dryAtt, sizeAtt, dampAtt, widthAtt;
    std::unique_ptr<ButtonAtt> phoneFxAtt;
    std::unique_ptr<ButtonAtt> satOnAtt;
    std::unique_ptr<SliderAtt> satDriveAtt, satMixAtt;
    std::unique_ptr<ComboAtt> satModeAtt;
    std::unique_ptr<ButtonAtt> limOnAtt;
    std::unique_ptr<SliderAtt> limThreshAtt, limCeilAtt, limRelAtt;
    std::unique_ptr<ButtonAtt> bitOnAtt;
    std::unique_ptr<SliderAtt> bitDepthAtt, bitRateAtt, bitMixAtt;
    std::unique_ptr<ButtonAtt> eqOnAtt;
    std::unique_ptr<SliderAtt> eqFreqAtt, eqGainAtt, eqQAtt;
    std::unique_ptr<ComboAtt> eqTypeAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessorEditor)
};

juce::AudioProcessorEditor* PhoneVerbAudioProcessor::createEditor()
{
    return new PhoneVerbAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PhoneVerbAudioProcessor();
}
