#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

// ==============================================================================
// Real-Time One-Shot & Producer Tag Audio Engine (WAV/MP3/AIF/FLAC/OGG + Synth)
// ==============================================================================
class OneShotAudioEngine
{
public:
    static constexpr int NumPads = 8;
    static constexpr int NumVoices = 4;

    struct SampleSlot
    {
        juce::AudioBuffer<float> buffer;
        double sampleRate = 44100.0;
        juce::String name;
        juce::String filePath;
        bool hasFile = false;
    };

    OneShotAudioEngine()
    {
        formatManager.registerBasicFormats();
        static const char* defaultNames[NumPads] = {
            "AIRHORN", "808 DROP", "LASER ZAP", "CHA-CHING",
            "SCRATCH", "RISER", "RIMSHOT", "PORK PING"
        };
        for (int i = 0; i < NumPads; ++i)
            padSlots[i].name = defaultNames[i];
    }

    void prepare(double sr)
    {
        hostSampleRate = (sr > 0.0) ? sr : 44100.0;
    }

    bool loadFileIntoPad(int padIdx, const juce::File& file)
    {
        if (padIdx < 0 || padIdx >= NumPads) return false;
        return loadFileIntoSlot(padSlots[padIdx], file);
    }

    bool auditionFile(const juce::File& file)
    {
        if (!loadFileIntoSlot(auditionSlot, file)) return false;
        triggerSlot(-1); // -1 = auditionSlot
        return true;
    }

    void triggerPad(int padIdx)
    {
        if (padIdx < 0 || padIdx >= NumPads) return;
        triggerSlot(padIdx);
    }

    juce::String getPadName(int padIdx) const
    {
        if (padIdx < 0 || padIdx >= NumPads) return {};
        const juce::ScopedLock sl(lock);
        return padSlots[padIdx].name;
    }

    juce::String getPadFilePath(int padIdx) const
    {
        if (padIdx < 0 || padIdx >= NumPads) return {};
        const juce::ScopedLock sl(lock);
        return padSlots[padIdx].filePath;
    }

    bool padHasCustomFile(int padIdx) const
    {
        if (padIdx < 0 || padIdx >= NumPads) return false;
        const juce::ScopedLock sl(lock);
        return padSlots[padIdx].hasFile;
    }

    float getAuditionProgress() const { return auditionProgress.load(std::memory_order_relaxed); }

    void renderNextSample(float& outL, float& outR, float gain)
    {
        outL = 0.0f; outR = 0.0f;
        const juce::GenericScopedTryLock<juce::SpinLock> tryLock(audioLock);
        if (!tryLock.isLocked()) return;

        bool auditionRunning = false;

        for (auto& v : voices)
        {
            if (!v.active) continue;

            if (v.useSynth)
            {
                const float s = renderSynthTag(v);
                outL += s * gain;
                outR += s * gain;
                continue;
            }

            const SampleSlot& slot = (v.slotIdx < 0) ? auditionSlot : padSlots[v.slotIdx];
            const int len = slot.buffer.getNumSamples();
            if (!slot.hasFile || len < 2) { v.active = false; continue; }

            const int i0 = static_cast<int>(v.readPos);
            if (i0 >= len - 1) { v.active = false; continue; }

            const float frac = static_cast<float>(v.readPos - static_cast<double>(i0));
            const float l0 = slot.buffer.getSample(0, i0);
            const float l1 = slot.buffer.getSample(0, i0 + 1);
            const float r0 = (slot.buffer.getNumChannels() > 1) ? slot.buffer.getSample(1, i0) : l0;
            const float r1 = (slot.buffer.getNumChannels() > 1) ? slot.buffer.getSample(1, i0 + 1) : l1;

            outL += (l0 + frac * (l1 - l0)) * gain;
            outR += (r0 + frac * (r1 - r0)) * gain;

            v.readPos += v.ratio;
            if (v.slotIdx < 0)
            {
                auditionRunning = true;
                auditionProgress.store(static_cast<float>(v.readPos / std::max(1, len)), std::memory_order_relaxed);
            }
            if (v.readPos >= static_cast<double>(len - 1))
                v.active = false;
        }

        if (!auditionRunning)
            auditionProgress.store(0.0f, std::memory_order_relaxed);
    }

private:
    struct Voice
    {
        bool active = false;
        bool useSynth = false;
        int slotIdx = 0; // -1 = audition, 0..7 = pad
        double readPos = 0.0;
        double ratio = 1.0;
        double synthTime = 0.0;
        double ph1 = 0.0, ph2 = 0.0, ph3 = 0.0;
        uint32_t rng = 12345u;
    };

    bool loadFileIntoSlot(SampleSlot& slot, const juce::File& file)
    {
        if (!file.existsAsFile()) return false;
        std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
        if (!reader || reader->lengthInSamples <= 0) return false;

        // Cap at 15 seconds to keep memory usage crisp
        const int maxSamples = static_cast<int>(std::min<juce::int64>(
            reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * 15.0)));
        if (maxSamples < 2) return false;

        juce::AudioBuffer<float> temp(std::min(2, static_cast<int>(reader->numChannels)), maxSamples);
        reader->read(&temp, 0, maxSamples, 0, true, true);

        {
            const juce::ScopedLock sl(lock);
            const juce::SpinLock::ScopedLockType asl(audioLock);
            slot.buffer = std::move(temp);
            slot.sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
            slot.name = file.getFileNameWithoutExtension().substring(0, 14);
            slot.filePath = file.getFullPathName();
            slot.hasFile = true;
        }
        return true;
    }

    void triggerSlot(int slotIdx)
    {
        const juce::SpinLock::ScopedLockType asl(audioLock);
        int chosen = 0;
        for (int i = 0; i < NumVoices; ++i)
        {
            if (!voices[i].active) { chosen = i; break; }
            if (voices[i].slotIdx == slotIdx) { chosen = i; break; }
        }
        auto& v = voices[chosen];
        v.active = true;
        v.slotIdx = slotIdx;
        v.readPos = 0.0;
        v.synthTime = 0.0;
        v.ph1 = v.ph2 = v.ph3 = 0.0;

        const SampleSlot& slot = (slotIdx < 0) ? auditionSlot : padSlots[slotIdx];
        v.useSynth = !slot.hasFile && (slotIdx >= 0);
        v.ratio = slot.hasFile ? (slot.sampleRate / std::max(1.0, hostSampleRate)) : 1.0;
    }

    float renderSynthTag(Voice& v)
    {
        const double sr = std::max(1.0, hostSampleRate);
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        v.synthTime += 1.0 / sr;
        const double t = v.synthTime;

        auto nextNoise = [&]()
        {
            v.rng = v.rng * 1664525u + 1013904223u;
            return static_cast<float>(static_cast<int32_t>(v.rng)) / 2147483648.0f;
        };

        switch (v.slotIdx)
        {
            case 0: // Classic Trap Airhorn (Detuned Brass Saw Triad)
            {
                if (t > 0.55) { v.active = false; return 0.0f; }
                const double glide = (t < 0.04) ? (0.88 + 0.12 * (t / 0.04)) : 1.0;
                v.ph1 += 392.0 * glide / sr; v.ph2 += 493.88 * glide / sr; v.ph3 += 587.33 * glide / sr;
                auto saw = [](double p) { return static_cast<float>(2.0 * (p - std::floor(p)) - 1.0); };
                const float env = (t > 0.42) ? static_cast<float>((0.55 - t) / 0.13) : 1.0f;
                return 0.18f * env * std::tanh((saw(v.ph1) + saw(v.ph2) + saw(v.ph3)) * 1.3f);
            }
            case 1: // 808 Sub Drop
            {
                if (t > 0.85) { v.active = false; return 0.0f; }
                const double f = 140.0 * std::exp(-t * 4.5) + 36.0;
                v.ph1 += twoPi * f / sr;
                return 0.42f * static_cast<float>(std::exp(-t * 2.2) * std::tanh(std::sin(v.ph1) * 1.8));
            }
            case 2: // Laser Zap
            {
                if (t > 0.25) { v.active = false; return 0.0f; }
                const double f = 1800.0 * std::exp(-t * 15.0) + 120.0;
                v.ph1 += twoPi * f / sr;
                return 0.28f * static_cast<float>(std::exp(-t * 8.0) * std::sin(v.ph1));
            }
            case 3: // Cash Register Cha-Ching
            {
                if (t > 0.45) { v.active = false; return 0.0f; }
                const double f1 = (t < 0.10) ? 1318.5 : 2637.0;
                const double f2 = (t < 0.10) ? 1760.0 : 3520.0;
                v.ph1 += twoPi * f1 / sr; v.ph2 += twoPi * f2 / sr;
                const float bell = static_cast<float>(std::sin(v.ph1) + 0.6 * std::sin(v.ph2));
                const float env = static_cast<float>(std::exp(-std::max(0.0, t - 0.10) * 9.0));
                return 0.20f * env * bell;
            }
            case 4: // Vinyl Scratch Chirp
            {
                if (t > 0.24) { v.active = false; return 0.0f; }
                const double f = 320.0 + 950.0 * std::abs(std::sin(twoPi * 6.5 * t));
                v.ph1 += twoPi * f / sr;
                return 0.24f * static_cast<float>(std::sin(v.ph1) * (1.0 - t / 0.24));
            }
            case 5: // White Noise Riser Sweep
            {
                if (t > 0.70) { v.active = false; return 0.0f; }
                const float env = static_cast<float>(t / 0.70);
                v.ph1 += twoPi * (220.0 + env * 1200.0) / sr;
                return 0.22f * env * (0.5f * nextNoise() + 0.5f * static_cast<float>(std::sin(v.ph1)));
            }
            case 6: // Crisp Trap Rimshot
            {
                if (t > 0.10) { v.active = false; return 0.0f; }
                v.ph1 += twoPi * 440.0 / sr; v.ph2 += twoPi * 1680.0 / sr;
                const float env = static_cast<float>(std::exp(-t * 45.0));
                return 0.35f * env * (0.6f * static_cast<float>(std::sin(v.ph1) + std::sin(v.ph2)) + 0.4f * nextNoise());
            }
            default: // John Pork Ring Ping
            {
                if (t > 0.35) { v.active = false; return 0.0f; }
                v.ph1 += twoPi * 880.0 / sr; v.ph2 += twoPi * 1318.5 / sr;
                return 0.22f * static_cast<float>(std::exp(-t * 10.0) * (std::sin(v.ph1) + 0.5 * std::sin(v.ph2)));
            }
        }
    }

    juce::AudioFormatManager formatManager;
    juce::CriticalSection lock;
    juce::SpinLock audioLock;
    double hostSampleRate = 44100.0;
    std::array<SampleSlot, NumPads> padSlots;
    SampleSlot auditionSlot;
    std::array<Voice, NumVoices> voices;
    std::atomic<float> auditionProgress { 0.0f };
};

// ==============================================================================
// 1. OverPork (Xfer OTT 3-Band Upward/Downward Multiband Compressor)
// ==============================================================================
struct OTTDSP
{
    double sr = 44100.0;
    float lp1[2] = { 0.0f, 0.0f }, lp2[2] = { 0.0f, 0.0f };
    float env[3] = { 0.0f, 0.0f, 0.0f };
    std::atomic<float> uiBandLevel[3] { 0.0f, 0.0f, 0.0f };
    std::atomic<float> uiBandGainDb[3] { 0.0f, 0.0f, 0.0f };

    void prepare(double sampleRate)
    {
        sr = (sampleRate > 0.0) ? sampleRate : 44100.0;
        lp1[0] = lp1[1] = lp2[0] = lp2[1] = 0.0f;
        env[0] = env[1] = env[2] = 0.0f;
    }

    void processSample(float& l, float& r, float depth, float timeScale, float upAmt, float downAmt, float inGain, float outGain)
    {
        const float dryL = l, dryR = r;
        float xL = l * inGain, xR = r * inGain;

        // Exact phase-coherent complementary 3-band split (160 Hz & 2500 Hz)
        const float cLow  = 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * 160.0f  / static_cast<float>(sr));
        const float cHigh = 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * 2500.0f / static_cast<float>(sr));

        lp1[0] += cLow * (xL - lp1[0]); lp1[1] += cLow * (xR - lp1[1]);
        const float remL = xL - lp1[0], remR = xR - lp1[1];
        lp2[0] += cHigh * (remL - lp2[0]); lp2[1] += cHigh * (remR - lp2[1]);

        float bandsL[3] = { lp1[0], lp2[0], remL - lp2[0] };
        float bandsR[3] = { lp1[1], lp2[1], remR - lp2[1] };

        const float atk = std::exp(-1.0f / (0.008f * timeScale * static_cast<float>(sr)));
        const float rel = std::exp(-1.0f / (0.090f * timeScale * static_cast<float>(sr)));

        float sumL = 0.0f, sumR = 0.0f;
        static constexpr float threshHighDb[3] = { -18.0f, -16.0f, -15.0f };
        static constexpr float threshLowDb[3]  = { -36.0f, -34.0f, -32.0f };
        static constexpr float bandMakeup[3]   = { 1.35f,  1.25f,  1.50f  };

        for (int b = 0; b < 3; ++b)
        {
            const float pk = std::max(std::abs(bandsL[b]), std::abs(bandsR[b]));
            env[b] = (pk > env[b]) ? (env[b] * atk + pk * (1.0f - atk)) : (env[b] * rel + pk * (1.0f - rel));
            const float db = juce::Decibels::gainToDecibels(std::max(1e-5f, env[b]));

            float gainDb = 0.0f;
            if (db > threshHighDb[b]) // Downward compression
                gainDb = -(db - threshHighDb[b]) * 0.72f * downAmt;
            else if (db < threshLowDb[b] && db > -64.0f) // Upward compression (classic OTT lift!)
                gainDb = std::min(16.0f, (threshLowDb[b] - db) * 0.55f * upAmt);

            const float gLin = juce::Decibels::decibelsToGain(gainDb) * bandMakeup[b];
            sumL += bandsL[b] * gLin;
            sumR += bandsR[b] * gLin;

            uiBandLevel[b].store(juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f), std::memory_order_relaxed);
            uiBandGainDb[b].store(gainDb, std::memory_order_relaxed);
        }

        const float wetL = std::tanh(sumL * 0.85f) * outGain;
        const float wetR = std::tanh(sumR * 0.85f) * outGain;
        l = dryL * (1.0f - depth) + wetL * depth;
        r = dryR * (1.0f - depth) + wetR * depth;
    }
};

class OTTReplicaApp : public juce::Component
{
public:
    OTTReplicaApp(juce::AudioProcessorValueTreeState& state, OTTDSP& dspRef)
        : apvts(state), dsp(dspRef)
    {
        onToggle.setButtonText("OTT ACTIVE");
        addAndMakeVisible(onToggle);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour col)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
            s.setColour(juce::Slider::rotarySliderFillColourId, col);
            addAndMakeVisible(s);
            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
            addAndMakeVisible(l);
        };
        setupKnob(depthSlider, depthLbl, "DEPTH", juce::Colour(0xff22d3ee));
        setupKnob(timeSlider,  timeLbl,  "TIME",  juce::Colour(0xff22d3ee));
        setupKnob(upSlider,    upLbl,    "UPWD %", juce::Colour(0xff4ade80));
        setupKnob(downSlider,  downLbl,  "DNWD %", juce::Colour(0xfff59e0b));
        setupKnob(inSlider,    inLbl,    "IN GAIN", juce::Colour(0xff94a3b8));
        setupKnob(outSlider,   outLbl,   "OUT GAIN", juce::Colour(0xff94a3b8));

        onAtt    = std::make_unique<ButtonAtt>(apvts, "ott_on", onToggle);
        depthAtt = std::make_unique<SliderAtt>(apvts, "ott_depth", depthSlider);
        timeAtt  = std::make_unique<SliderAtt>(apvts, "ott_time", timeSlider);
        upAtt    = std::make_unique<SliderAtt>(apvts, "ott_up", upSlider);
        downAtt  = std::make_unique<SliderAtt>(apvts, "ott_down", downSlider);
        inAtt    = std::make_unique<SliderAtt>(apvts, "ott_in", inSlider);
        outAtt   = std::make_unique<SliderAtt>(apvts, "ott_out", outSlider);
    }

    void tick() { repaint(); }

    void resized() override
    {
        onToggle.setBounds(16, 12, 140, 26);

        const int kw = 94, kh = 94;
        depthLbl.setBounds(14, 214, kw, 16); depthSlider.setBounds(14, 230, kw, kh);
        timeLbl.setBounds(124, 214, kw, 16); timeSlider.setBounds(124, 230, kw, kh);
        inLbl.setBounds(234, 214, kw, 16);   inSlider.setBounds(234, 230, kw, kh);

        upLbl.setBounds(14, 344, kw, 16);    upSlider.setBounds(14, 360, kw, kh);
        downLbl.setBounds(124, 344, kw, 16); downSlider.setBounds(124, 360, kw, kh);
        outLbl.setBounds(234, 344, kw, 16);  outSlider.setBounds(234, 360, kw, kh);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        // Iconic Xfer OTT Dark Charcoal Metallic Rack
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff252830), b.getTopLeft(),
                                               juce::Colour(0xff14161b), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colour(0xff22d3ee).withAlpha(0.28f));
        g.drawRoundedRectangle(b, 18.0f, 1.3f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
        g.drawText("OverPork", static_cast<int>(b.getRight() - 140), 10, 126, 26, juce::Justification::right);
        g.setColour(juce::Colour(0xff22d3ee)); g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText("3-BAND UP/DOWN MULTIBAND", static_cast<int>(b.getRight() - 180), 34, 166, 14, juce::Justification::right);

        // Xfer OTT 3-Band Animated Multiband Meter Display (H, M, L)
        auto meterBox = juce::Rectangle<float>(16.0f, 58.0f, b.getWidth() - 32.0f, 140.0f);
        g.setColour(juce::Colour(0xff0b0d12)); g.fillRoundedRectangle(meterBox, 12.0f);
        g.setColour(juce::Colours::white.withAlpha(0.12f)); g.drawRoundedRectangle(meterBox, 12.0f, 1.0f);

        static const char* bandNames[3] = { "H", "M", "L" };
        const juce::Colour bandCols[3]  = { juce::Colour(0xff22d3ee), juce::Colour(0xff4ade80), juce::Colour(0xfff59e0b) };

        for (int row = 0; row < 3; ++row)
        {
            const int dspIdx = 2 - row; // Top = High, Mid = Mid, Bot = Low
            const float y = meterBox.getY() + 18.0f + row * 40.0f;
            auto track = juce::Rectangle<float>(meterBox.getX() + 34.0f, y, meterBox.getWidth() - 50.0f, 24.0f);

            g.setColour(bandCols[row]); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText(bandNames[row], static_cast<int>(meterBox.getX() + 8), static_cast<int>(y + 2), 20, 20, juce::Justification::centred);

            g.setColour(juce::Colour(0xff161a24)); g.fillRoundedRectangle(track, 5.0f);

            // Band energy bar
            const float lvl = dsp.uiBandLevel[dspIdx].load(std::memory_order_relaxed);
            g.setColour(bandCols[row].withAlpha(0.32f));
            g.fillRoundedRectangle(track.withWidth(track.getWidth() * lvl), 5.0f);

            // Upward (Green right) / Downward (Orange left) Gain Offset indicator from center
            const float grDb = juce::jlimit(-18.0f, 18.0f, dsp.uiBandGainDb[dspIdx].load(std::memory_order_relaxed));
            const float midX = track.getCentreX();
            const float barW = (grDb / 18.0f) * (track.getWidth() * 0.45f);
            g.setColour(grDb >= 0.0f ? juce::Colour(0xff4ade80) : juce::Colour(0xfff97316));
            if (barW >= 0.0f) g.fillRect(midX, track.getY() + 4.0f, barW, track.getHeight() - 8.0f);
            else              g.fillRect(midX + barW, track.getY() + 4.0f, -barW, track.getHeight() - 8.0f);

            g.setColour(juce::Colours::white.withAlpha(0.35f));
            g.drawVerticalLine(static_cast<int>(midX), track.getY(), track.getBottom());
        }
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    OTTDSP& dsp;
    juce::ToggleButton onToggle;
    juce::Slider depthSlider, timeSlider, upSlider, downSlider, inSlider, outSlider;
    juce::Label depthLbl, timeLbl, upLbl, downLbl, inLbl, outLbl;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAtt> onAtt;
    std::unique_ptr<SliderAtt> depthAtt, timeAtt, upAtt, downAtt, inAtt, outAtt;
};

// ==============================================================================
// 2. Retro-20 (XLN Audio RC-20 Retro Color Replica)
// ==============================================================================
struct RC20DSP
{
    double sr = 44100.0;
    std::vector<float> wobBuf[2], spaceBuf[2];
    int wobIdx = 0, spaceIdx = 0;
    double lfoPh1 = 0.0, lfoPh2 = 0.0;
    float magLP[2] = { 0.0f, 0.0f }, noiseLP = 0.0f;
    uint32_t rng = 98765u;

    void prepare(double sampleRate)
    {
        sr = (sampleRate > 0.0) ? sampleRate : 44100.0;
        const int maxWob = static_cast<int>(sr * 0.04) + 16;
        wobBuf[0].assign(maxWob, 0.0f); wobBuf[1].assign(maxWob, 0.0f); wobIdx = 0;
        const int maxSp = static_cast<int>(sr * 0.25) + 16;
        spaceBuf[0].assign(maxSp, 0.0f); spaceBuf[1].assign(maxSp, 0.0f); spaceIdx = 0;
        magLP[0] = magLP[1] = noiseLP = 0.0f;
    }

    float nextNoise()
    {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<int32_t>(rng)) / 2147483648.0f;
    }

    void processSample(float& l, float& r, float mag, float noiseAmt, float wobbleAmt, float distAmt, float spaceAmt, float wearAmt)
    {
        if (mag <= 0.001f) return;
        const float dryL = l, dryR = r;
        float sL = l, sR = r;

        // 1. NOISE (Vinyl hiss + dusty pops)
        if (noiseAmt > 0.005f)
        {
            const float n = nextNoise();
            noiseLP += 0.14f * (n - noiseLP);
            const float crackle = (std::abs(n) > 0.9965f) ? (n * 0.45f) : 0.0f;
            const float vinyl = (noiseLP * 0.035f + crackle) * noiseAmt;
            sL += vinyl; sR += vinyl;
        }

        // 2. WOBBLE (Dual-sine pitch wow & flutter)
        if (wobbleAmt > 0.005f && !wobBuf[0].empty())
        {
            const int len = static_cast<int>(wobBuf[0].size());
            wobBuf[0][wobIdx] = sL; wobBuf[1][wobIdx] = sR;
            lfoPh1 += 2.0 * juce::MathConstants<double>::pi * 1.4 / sr;
            lfoPh2 += 2.0 * juce::MathConstants<double>::pi * 5.8 / sr;
            if (lfoPh1 > 6.283185) lfoPh1 -= 6.283185;
            if (lfoPh2 > 6.283185) lfoPh2 -= 6.283185;
            const float delayMs = 4.5f + wobbleAmt * (3.8f * static_cast<float>(std::sin(lfoPh1)) + 1.1f * static_cast<float>(std::sin(lfoPh2)));
            const float dSamp = juce::jlimit(1.0f, static_cast<float>(len - 3), delayMs * 0.001f * static_cast<float>(sr));
            float rPos = static_cast<float>(wobIdx) - dSamp;
            while (rPos < 0.0f) rPos += static_cast<float>(len);
            const int i0 = static_cast<int>(rPos) % len, i1 = (i0 + 1) % len;
            const float f = rPos - std::floor(rPos);
            sL = wobBuf[0][i0] * (1.0f - f) + wobBuf[0][i1] * f;
            sR = wobBuf[1][i0] * (1.0f - f) + wobBuf[1][i1] * f;
            wobIdx = (wobIdx + 1) % len;
        }

        // 3. DISTORT (Warm tape tube grit)
        if (distAmt > 0.005f)
        {
            const float drv = 1.0f + distAmt * 8.0f;
            sL = sL * (1.0f - distAmt * 0.65f) + std::tanh(sL * drv) * (distAmt * 0.65f);
            sR = sR * (1.0f - distAmt * 0.65f) + std::tanh(sR * drv) * (distAmt * 0.65f);
        }

        // 4. SPACE (Retro stereo slap/room wash)
        if (spaceAmt > 0.005f && !spaceBuf[0].empty())
        {
            const int len = static_cast<int>(spaceBuf[0].size());
            const int t1 = (spaceIdx - static_cast<int>(0.055 * sr) + len) % len;
            const int t2 = (spaceIdx - static_cast<int>(0.089 * sr) + len) % len;
            const float dL = 0.5f * (spaceBuf[0][t1] + spaceBuf[1][t2]);
            const float dR = 0.5f * (spaceBuf[1][t1] + spaceBuf[0][t2]);
            spaceBuf[0][spaceIdx] = sL + dR * 0.42f;
            spaceBuf[1][spaceIdx] = sR + dL * 0.42f;
            spaceIdx = (spaceIdx + 1) % len;
            sL = sL * (1.0f - spaceAmt * 0.45f) + dL * (spaceAmt * 0.55f);
            sR = sR * (1.0f - spaceAmt * 0.45f) + dR * (spaceAmt * 0.55f);
        }

        // 5. MAGNETIC (Tape high-end wear + micro-dropouts)
        if (wearAmt > 0.005f)
        {
            const float cutoff = 18000.0f * std::pow(0.16f, wearAmt);
            const float c = 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * cutoff / static_cast<float>(sr));
            magLP[0] += c * (sL - magLP[0]); magLP[1] += c * (sR - magLP[1]);
            const float flutter = 1.0f - wearAmt * 0.14f * (0.5f + 0.5f * static_cast<float>(std::sin(lfoPh2 * 1.7)));
            sL = magLP[0] * flutter; sR = magLP[1] * flutter;
        }

        l = dryL * (1.0f - mag) + sL * mag;
        r = dryR * (1.0f - mag) + sR * mag;
    }
};

class RC20ReplicaApp : public juce::Component
{
public:
    explicit RC20ReplicaApp(juce::AudioProcessorValueTreeState& state) : apvts(state)
    {
        onToggle.setButtonText("RETRO-20");
        addAndMakeVisible(onToggle);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour col)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 15);
            s.setColour(juce::Slider::rotarySliderFillColourId, col);
            addAndMakeVisible(s);
            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            l.setColour(juce::Label::textColourId, col);
            addAndMakeVisible(l);
        };

        setupKnob(noiseSlider,  noiseLbl,  "NOISE",    juce::Colour(0xfffacc15));
        setupKnob(wobbleSlider, wobbleLbl, "WOBBLE",   juce::Colour(0xff22d3ee));
        setupKnob(distSlider,   distLbl,   "DISTORT",  juce::Colour(0xfff43f5e));
        setupKnob(spaceSlider,  spaceLbl,  "SPACE",    juce::Colour(0xffa855f7));
        setupKnob(wearSlider,   wearLbl,   "MAGNETIC", juce::Colour(0xfff97316));

        magSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        magSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 20);
        magSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xff38bdf8));
        addAndMakeVisible(magSlider);

        onAtt     = std::make_unique<ButtonAtt>(apvts, "rc_on", onToggle);
        magAtt    = std::make_unique<SliderAtt>(apvts, "rc_mag", magSlider);
        noiseAtt  = std::make_unique<SliderAtt>(apvts, "rc_noise", noiseSlider);
        wobbleAtt = std::make_unique<SliderAtt>(apvts, "rc_wobble", wobbleSlider);
        distAtt   = std::make_unique<SliderAtt>(apvts, "rc_dist", distSlider);
        spaceAtt  = std::make_unique<SliderAtt>(apvts, "rc_space", spaceSlider);
        wearAtt   = std::make_unique<SliderAtt>(apvts, "rc_magwear", wearSlider);
    }

    void tick() { vinylAngle = std::fmod(vinylAngle + 0.05f, 6.283185f); repaint(); }

    void resized() override
    {
        onToggle.setBounds(14, 12, 130, 26);
        magSlider.setBounds(118, 72, getWidth() - 134, 24);

        const int kw = 94, kh = 96;
        noiseLbl.setBounds(16, 136, kw, 16);  noiseSlider.setBounds(16, 154, kw, kh);
        wobbleLbl.setBounds(125, 136, kw, 16); wobbleSlider.setBounds(125, 154, kw, kh);
        distLbl.setBounds(234, 136, kw, 16);  distSlider.setBounds(234, 154, kw, kh);

        spaceLbl.setBounds(64, 286, kw, 16);  spaceSlider.setBounds(64, 304, kw, kh);
        wearLbl.setBounds(186, 286, kw, 16);  wearSlider.setBounds(186, 304, kw, kh);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff20242c), b.getTopLeft(),
                                               juce::Colour(0xff111318), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colours::white.withAlpha(0.15f));
        g.drawRoundedRectangle(b, 18.0f, 1.2f);

        // RC-20 Multi-Color Rainbow Tape Stripe Header
        const juce::Colour stripes[5] = { juce::Colour(0xfffacc15), juce::Colour(0xff22d3ee), juce::Colour(0xfff43f5e), juce::Colour(0xffa855f7), juce::Colour(0xfff97316) };
        const float sw = (b.getWidth() - 32.0f) / 5.0f;
        for (int i = 0; i < 5; ++i)
        {
            g.setColour(stripes[i]);
            g.fillRect(16.0f + i * sw, 48.0f, sw - 2.0f, 4.0f);
        }

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
        g.drawText("RC-20 RETRO", static_cast<int>(b.getRight() - 150), 12, 136, 24, juce::Justification::right);

        g.setColour(juce::Colour(0xff94a3b8)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("MAGNITUDE", 18, 74, 92, 20, juce::Justification::left);

        // Color-coded module cards
        auto drawCard = [&](float x, float y, juce::Colour col)
        {
            auto r = juce::Rectangle<float>(x, y, 98.0f, 126.0f);
            g.setColour(juce::Colour(0xff14171f)); g.fillRoundedRectangle(r, 10.0f);
            g.setColour(col.withAlpha(0.42f)); g.drawRoundedRectangle(r, 10.0f, 1.1f);
            g.setColour(col); g.fillRoundedRectangle(r.withHeight(4.0f), 2.0f);
        };
        drawCard(14.0f, 128.0f, stripes[0]);
        drawCard(123.0f, 128.0f, stripes[1]);
        drawCard(232.0f, 128.0f, stripes[2]);
        drawCard(62.0f, 278.0f, stripes[3]);
        drawCard(184.0f, 278.0f, stripes[4]);

        // Animated Cassette Reel Graphic at Bottom
        auto tape = juce::Rectangle<float>(24.0f, 424.0f, b.getWidth() - 48.0f, 84.0f);
        g.setColour(juce::Colour(0xff0b0d12)); g.fillRoundedRectangle(tape, 12.0f);
        g.setColour(juce::Colours::white.withAlpha(0.12f)); g.drawRoundedRectangle(tape, 12.0f, 1.0f);

        for (int r = 0; r < 2; ++r)
        {
            const float cx = tape.getCentreX() + (r == 0 ? -64.0f : 64.0f);
            const float cy = tape.getCentreY();
            g.setColour(juce::Colour(0xff334155)); g.fillEllipse(cx - 22.0f, cy - 22.0f, 44.0f, 44.0f);
            g.setColour(juce::Colour(0xff0b0d12)); g.fillEllipse(cx - 9.0f, cy - 9.0f, 18.0f, 18.0f);
            g.setColour(juce::Colours::white.withAlpha(0.7f));
            for (int k = 0; k < 3; ++k)
            {
                const float a = vinylAngle + k * 2.0944f;
                g.drawLine(cx + std::cos(a) * 10.0f, cy + std::sin(a) * 10.0f,
                           cx + std::cos(a) * 20.0f, cy + std::sin(a) * 20.0f, 2.0f);
            }
        }
        g.setColour(juce::Colour(0xfffacc15).withAlpha(0.7f)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("LO-FI TAPE ENGINE", tape.toNearestInt(), juce::Justification::centred);
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    juce::ToggleButton onToggle;
    juce::Slider magSlider, noiseSlider, wobbleSlider, distSlider, spaceSlider, wearSlider;
    juce::Label noiseLbl, wobbleLbl, distLbl, spaceLbl, wearLbl;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAtt> onAtt;
    std::unique_ptr<SliderAtt> magAtt, noiseAtt, wobbleAtt, distAtt, spaceAtt, wearAtt;
    float vinylAngle = 0.0f;
};

// ==============================================================================
// 3. GrossPork (FL Studio Gross Beat Time/Pitch Scratcher Replica)
// ==============================================================================
struct GrossBeatDSP
{
    static constexpr int CurvePts = 64;
    double sr = 44100.0;
    std::vector<float> ring[2];
    int writeIdx = 0;
    double barPhase = 0.0;
    std::array<std::atomic<float>, CurvePts> timeCurve; // 0.0 = real-time, 1.0 = -1 full bar delay
    std::atomic<float> uiBarPhase { 0.0f };

    GrossBeatDSP() { loadPreset(0); }

    void prepare(double sampleRate)
    {
        sr = (sampleRate > 0.0) ? sampleRate : 44100.0;
        const int maxLen = static_cast<int>(sr * 8.0) + 64;
        ring[0].assign(maxLen, 0.0f); ring[1].assign(maxLen, 0.0f);
        writeIdx = 0; barPhase = 0.0;
    }

    void loadPreset(int idx)
    {
        for (int i = 0; i < CurvePts; ++i)
        {
            const float x = static_cast<float>(i) / static_cast<float>(CurvePts - 1);
            float delayNorm = 0.0f; // 0 = top (no delay), 1 = bottom (-1 bar)
            if (idx == 0)      delayNorm = x * 0.5f;                                   // 1/2 Speed
            else if (idx == 1) delayNorm = x * x * 0.92f;                              // Tape Stop
            else if (idx == 2) delayNorm = std::min(0.95f, 0.05f + x * 0.9f);          // Reverse / Heavy Drag
            else if (idx == 3) delayNorm = std::fmod(x * 4.0f, 1.0f) * 0.25f;          // 1/4 Beat Repeat
            else if (idx == 4) delayNorm = 0.22f + 0.20f * std::sin(x * 12.566f);      // Vinyl Scratch
            else if (idx == 5) delayNorm = (x < 0.5f) ? (std::fmod(x * 8.0f, 1.0f) * 0.12f) : ((x - 0.5f) * 1.4f); // Turntablist
            else               delayNorm = 0.0f;                                       // Flat
            timeCurve[i].store(juce::jlimit(0.0f, 0.98f, delayNorm), std::memory_order_relaxed);
        }
    }

    float sampleCurve(float ph) const
    {
        ph = ph - std::floor(ph);
        const float pos = ph * static_cast<float>(CurvePts - 1);
        const int i0 = juce::jlimit(0, CurvePts - 1, static_cast<int>(pos));
        const int i1 = std::min(CurvePts - 1, i0 + 1);
        const float f = pos - static_cast<float>(i0);
        return timeCurve[i0].load(std::memory_order_relaxed) * (1.0f - f)
             + timeCurve[i1].load(std::memory_order_relaxed) * f;
    }

    void processSample(float& l, float& r, bool on, float mix, double bpm)
    {
        const int len = static_cast<int>(ring[0].size());
        if (len < 16) return;

        ring[0][writeIdx] = l;
        ring[1][writeIdx] = r;

        const double barSeconds = (60.0 / std::max(30.0, bpm)) * 4.0;
        const double barSamples = juce::jlimit(256.0, static_cast<double>(len - 16), barSeconds * sr);

        barPhase += 1.0 / barSamples;
        if (barPhase >= 1.0) barPhase -= 1.0;

        if (on && mix > 0.001f)
        {
            const float delayNorm = sampleCurve(static_cast<float>(barPhase));
            const double dSamp = static_cast<double>(delayNorm) * barSamples;
            double rPos = static_cast<double>(writeIdx) - dSamp;
            while (rPos < 0.0) rPos += static_cast<double>(len);
            const int i0 = static_cast<int>(rPos) % len, i1 = (i0 + 1) % len;
            const float frac = static_cast<float>(rPos - std::floor(rPos));

            const float wL = ring[0][i0] * (1.0f - frac) + ring[0][i1] * frac;
            const float wR = ring[1][i0] * (1.0f - frac) + ring[1][i1] * frac;
            l = l * (1.0f - mix) + wL * mix;
            r = r * (1.0f - mix) + wR * mix;
        }

        writeIdx = (writeIdx + 1) % len;
        uiBarPhase.store(static_cast<float>(barPhase), std::memory_order_relaxed);
    }
};

class GrossBeatReplicaApp : public juce::Component
{
public:
    GrossBeatReplicaApp(juce::AudioProcessorValueTreeState& state, GrossBeatDSP& dspRef)
        : apvts(state), dsp(dspRef)
    {
        onToggle.setButtonText("GROSS TIME ON");
        addAndMakeVisible(onToggle);

        mixSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        mixSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
        mixSlider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xfff97316));
        addAndMakeVisible(mixSlider);

        static const char* pNames[6] = { "1/2 Speed", "Tape Stop", "Heavy Drag", "1/4 Repeat", "Vinyl Scratch", "Turntablist" };
        for (int i = 0; i < 6; ++i)
        {
            presetBtns[i].setButtonText(pNames[i]);
            presetBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
            presetBtns[i].onClick = [this, i]
            {
                activePreset = i;
                dsp.loadPreset(i);
                repaint();
            };
            addAndMakeVisible(presetBtns[i]);
        }

        onAtt  = std::make_unique<ButtonAtt>(apvts, "gb_on", onToggle);
        mixAtt = std::make_unique<SliderAtt>(apvts, "gb_mix", mixSlider);
    }

    void tick() { repaint(); }

    void resized() override
    {
        onToggle.setBounds(14, 12, 150, 26);
        graphArea = juce::Rectangle<float>(16.0f, 52.0f, getWidth() - 32.0f, 200.0f);

        for (int i = 0; i < 6; ++i)
            presetBtns[i].setBounds(16 + (i % 2) * 112, 272 + (i / 2) * 44, 104, 36);

        mixSlider.setBounds(getWidth() - 104, 286, 92, 102);
    }

    void mouseDown(const juce::MouseEvent& e) override { if (graphArea.contains(e.position)) { lastIdx = -1; drawAt(e.position); } }
    void mouseDrag(const juce::MouseEvent& e) override { if (graphArea.contains(e.position)) drawAt(e.position); }
    void mouseUp(const juce::MouseEvent&) override { lastIdx = -1; }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        // FL Studio Gross Beat Dark Slate-Teal Faceplate
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1f2a2e), b.getTopLeft(),
                                               juce::Colour(0xff11181c), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colour(0xfff97316).withAlpha(0.32f));
        g.drawRoundedRectangle(b, 18.0f, 1.3f);

        g.setColour(juce::Colour(0xfff97316)); g.setFont(juce::FontOptions(17.5f, juce::Font::bold));
        g.drawText("GROSSPORK", static_cast<int>(b.getRight() - 140), 12, 124, 24, juce::Justification::right);

        // Drawable Time Matrix Grid (Orange Gross Beat Time Curve)
        g.setColour(juce::Colour(0xff0b1215)); g.fillRoundedRectangle(graphArea, 12.0f);
        g.setColour(juce::Colour(0xff2a3f46)); g.drawRoundedRectangle(graphArea, 12.0f, 1.2f);

        // Beat grid + diagonal reference line
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        for (int i = 1; i < 4; ++i)
        {
            g.drawVerticalLine(static_cast<int>(graphArea.getX() + graphArea.getWidth() * (i / 4.0f)), graphArea.getY(), graphArea.getBottom());
            g.drawHorizontalLine(static_cast<int>(graphArea.getY() + graphArea.getHeight() * (i / 4.0f)), graphArea.getX(), graphArea.getRight());
        }
        g.setColour(juce::Colour(0xff22c55e).withAlpha(0.18f));
        g.drawLine(graphArea.getTopLeft().x, graphArea.getTopLeft().y, graphArea.getBottomRight().x, graphArea.getBottomRight().y, 1.0f);

        // Orange Time Scratch Curve
        juce::Path curve;
        for (int i = 0; i < GrossBeatDSP::CurvePts; ++i)
        {
            const float nx = static_cast<float>(i) / static_cast<float>(GrossBeatDSP::CurvePts - 1);
            const float val = dsp.timeCurve[i].load(std::memory_order_relaxed);
            const float x = graphArea.getX() + nx * graphArea.getWidth();
            const float y = graphArea.getY() + 8.0f + val * (graphArea.getHeight() - 16.0f);
            if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xfff97316).withAlpha(0.30f)); g.strokePath(curve, juce::PathStrokeType(5.5f));
        g.setColour(juce::Colour(0xfff97316)); g.strokePath(curve, juce::PathStrokeType(2.4f));

        // Live Moving Playhead
        const float px = graphArea.getX() + dsp.uiBarPhase.load(std::memory_order_relaxed) * graphArea.getWidth();
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.drawVerticalLine(static_cast<int>(px), graphArea.getY() + 4.0f, graphArea.getBottom() - 4.0f);

        // Highlight active preset button
        for (int i = 0; i < 6; ++i)
            presetBtns[i].setColour(juce::TextButton::buttonColourId, i == activePreset ? juce::Colour(0xffea580c) : juce::Colour(0xff1e293b));

        g.setColour(juce::Colour(0xff94a3b8)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("TIME MIX", getWidth() - 104, 268, 92, 16, juce::Justification::centred);
        g.drawText("Draw directly on the orange grid to scratch time!", 16, 422, getWidth() - 32, 18, juce::Justification::centred);
    }

private:
    void drawAt(juce::Point<float> pt)
    {
        const float nx = juce::jlimit(0.0f, 1.0f, (pt.x - graphArea.getX()) / graphArea.getWidth());
        const float v  = juce::jlimit(0.0f, 0.98f, (pt.y - (graphArea.getY() + 8.0f)) / (graphArea.getHeight() - 16.0f));
        const int idx  = juce::jlimit(0, GrossBeatDSP::CurvePts - 1, static_cast<int>(std::round(nx * (GrossBeatDSP::CurvePts - 1))));
        if (lastIdx >= 0 && lastIdx != idx)
        {
            const int step = (idx > lastIdx) ? 1 : -1, dist = std::abs(idx - lastIdx);
            for (int k = 0; k <= dist; ++k)
                dsp.timeCurve[lastIdx + k * step].store(lastVal + (static_cast<float>(k) / dist) * (v - lastVal), std::memory_order_relaxed);
        }
        else dsp.timeCurve[idx].store(v, std::memory_order_relaxed);
        lastIdx = idx; lastVal = v;
        activePreset = -1;
        repaint();
    }

    juce::AudioProcessorValueTreeState& apvts;
    GrossBeatDSP& dsp;
    juce::ToggleButton onToggle;
    juce::Slider mixSlider;
    std::array<juce::TextButton, 6> presetBtns;
    juce::Rectangle<float> graphArea;
    int activePreset = 0, lastIdx = -1; float lastVal = 0.0f;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAtt> onAtt;
    std::unique_ptr<SliderAtt> mixAtt;
};

// ==============================================================================
// 4. TagPad (8-Pad Producer Tag & SFX Soundboard with Drag-and-Drop WAVs)
// ==============================================================================
class TagPadApp : public juce::Component,
                  public juce::FileDragAndDropTarget
{
public:
    TagPadApp(juce::AudioProcessorValueTreeState& state, OneShotAudioEngine& engineRef)
        : apvts(state), engine(engineRef)
    {
        gainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        gainSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 20);
        gainSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xfff43f5e));
        addAndMakeVisible(gainSlider);
        gainAtt = std::make_unique<SliderAtt>(apvts, "tag_gain", gainSlider);

        loadBtn.setButtonText("Load .WAV to Selected Pad");
        loadBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        loadBtn.onClick = [this] { pickFileForPad(selectedPad); };
        addAndMakeVisible(loadBtn);

        padFlash.fill(0.0f);
    }

    void tick()
    {
        bool any = false;
        for (float& f : padFlash)
            if (f > 0.01f) { f *= 0.84f; any = true; } else f = 0.0f;
        if (any) repaint();
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& f : files)
        {
            const auto low = f.toLowerCase();
            if (low.endsWith(".wav") || low.endsWith(".mp3") || low.endsWith(".aif") || low.endsWith(".flac") || low.endsWith(".ogg"))
                return true;
        }
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragHover = false; repaint(); }

    void filesDropped(const juce::StringArray& files, int x, int y) override
    {
        dragHover = false;
        const int hit = findPadAt({ static_cast<float>(x), static_cast<float>(y) });
        int target = (hit >= 0) ? hit : selectedPad;
        for (const auto& path : files)
        {
            if (target >= OneShotAudioEngine::NumPads) break;
            if (engine.loadFileIntoPad(target, juce::File(path)))
            {
                selectedPad = target;
                padFlash[target] = 1.0f;
                engine.triggerPad(target);
                target++;
            }
        }
        repaint();
    }

    void resized() override
    {
        gainSlider.setBounds(94, 48, getWidth() - 108, 24);
        loadBtn.setBounds(18, getHeight() - 48, getWidth() - 36, 34);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int hit = findPadAt(e.position);
        if (hit < 0) return;
        selectedPad = hit;
        if (e.mods.isRightButtonDown())
        {
            pickFileForPad(hit);
            return;
        }
        padFlash[hit] = 1.0f;
        engine.triggerPad(hit);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1c1926), b.getTopLeft(),
                                               juce::Colour(0xff0b0a10), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colour(0xfff43f5e).withAlpha(0.32f));
        g.drawRoundedRectangle(b, 18.0f, 1.3f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(17.5f, juce::Font::bold));
        g.drawText("TAGPAD SOUNDBOARD", 16, 12, getWidth() - 32, 24, juce::Justification::centred);

        g.setColour(juce::Colour(0xff94a3b8)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("TAG VOL", 18, 50, 72, 20, juce::Justification::left);

        static const juce::uint32 padCols[8] = {
            0xfff43f5e, 0xfff97316, 0xfffacc15, 0xff22c55e,
            0xff22d3ee, 0xff3b82f6, 0xffa855f7, 0xffec4899
        };

        for (int i = 0; i < OneShotAudioEngine::NumPads; ++i)
        {
            const auto r = getPadRect(i);
            const auto col = juce::Colour(padCols[i]);
            const float fl = padFlash[i];
            const bool isSel = (i == selectedPad);

            g.setColour(col.withAlpha(0.14f + fl * 0.65f));
            g.fillRoundedRectangle(r, 12.0f);
            g.setColour(isSel ? juce::Colours::white : col.withAlpha(0.7f));
            g.drawRoundedRectangle(r, 12.0f, isSel ? 2.2f : 1.3f);

            g.setColour(juce::Colours::white.withAlpha(0.55f)); g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText("PAD " + juce::String(i + 1) + (engine.padHasCustomFile(i) ? " · WAV" : " · SFX"),
                       static_cast<int>(r.getX() + 8), static_cast<int>(r.getY() + 6), static_cast<int>(r.getWidth() - 16), 14, juce::Justification::left);

            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawFittedText(engine.getPadName(i), r.reduced(8.0f, 20.0f).toNearestInt(), juce::Justification::centred, 2);
        }

        if (dragHover)
        {
            g.setColour(juce::Colour(0xaa0f172a)); g.fillRoundedRectangle(b, 18.0f);
            g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
            g.drawText("DROP .WAV / .MP3 ON ANY PAD", b.toNearestInt(), juce::Justification::centred);
        }
    }

private:
    juce::Rectangle<float> getPadRect(int i) const
    {
        const float padW = (static_cast<float>(getWidth()) - 46.0f) * 0.5f;
        const float padH = 82.0f;
        return { 16.0f + (i % 2) * (padW + 14.0f), 88.0f + (i / 2) * (padH + 10.0f), padW, padH };
    }

    int findPadAt(juce::Point<float> pt) const
    {
        for (int i = 0; i < OneShotAudioEngine::NumPads; ++i)
            if (getPadRect(i).contains(pt)) return i;
        return -1;
    }

    void pickFileForPad(int padIdx)
    {
        fileChooser = std::make_unique<juce::FileChooser>("Load Producer Tag / SFX",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.wav;*.mp3;*.aif;*.flac;*.ogg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, padIdx](const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f.existsAsFile() && engine.loadFileIntoPad(padIdx, f))
                {
                    padFlash[padIdx] = 1.0f;
                    engine.triggerPad(padIdx);
                    repaint();
                }
            });
    }

    juce::AudioProcessorValueTreeState& apvts;
    OneShotAudioEngine& engine;
    juce::Slider gainSlider;
    juce::TextButton loadBtn;
    std::unique_ptr<juce::FileChooser> fileChooser;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAtt> gainAtt;
    std::array<float, OneShotAudioEngine::NumPads> padFlash {};
    int selectedPad = 0;
    bool dragHover = false;
};

// ==============================================================================
// 5. Custom iOS Squircle App Icons for OverPork, Retro-20, GrossPork & TagPad
// ==============================================================================
class ExtraAppIconButton : public juce::Button
{
public:
    enum Kind { OTT, RC20, GrossBeat, TagPad };

    ExtraAppIconButton(const juce::String& label, Kind k, juce::Colour c1, juce::Colour c2)
        : juce::Button(label), kind(k), col1(c1), col2(c2) {}

    bool isActiveDot = false;

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        auto iconBox = area.removeFromTop(area.getWidth()).reduced(5.0f);
        if (down) iconBox = iconBox.reduced(2.0f);

        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(iconBox.translated(0.0f, 4.0f), 15.0f);
        g.setGradientFill(juce::ColourGradient(col1, iconBox.getTopLeft(), col2, iconBox.getBottomRight(), false));
        g.fillRoundedRectangle(iconBox, 15.0f);
        g.setColour(juce::Colours::white.withAlpha(hover ? 0.25f : 0.14f));
        g.fillRoundedRectangle(iconBox.withHeight(iconBox.getHeight() * 0.46f), 15.0f);
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.drawRoundedRectangle(iconBox, 15.0f, 1.0f);

        auto c = iconBox.reduced(12.0f);
        g.setColour(juce::Colours::white);
        if (kind == OTT)
        {
            g.fillRoundedRectangle(c.getX(), c.getY() + 2.0f, c.getWidth(), 6.5f, 3.0f);
            g.fillRoundedRectangle(c.getX() + 4.0f, c.getCentreY() - 3.2f, c.getWidth() - 4.0f, 6.5f, 3.0f);
            g.fillRoundedRectangle(c.getX(), c.getBottom() - 8.5f, c.getWidth() * 0.75f, 6.5f, 3.0f);
        }
        else if (kind == RC20)
        {
            g.drawRoundedRectangle(c.reduced(1.0f, 5.0f), 4.0f, 2.4f);
            g.fillEllipse(c.getX() + 6.0f, c.getCentreY() - 4.0f, 8.0f, 8.0f);
            g.fillEllipse(c.getRight() - 14.0f, c.getCentreY() - 4.0f, 8.0f, 8.0f);
        }
        else if (kind == GrossBeat)
        {
            juce::Path p;
            p.startNewSubPath(c.getX(), c.getY() + 3.0f);
            p.lineTo(c.getCentreX(), c.getCentreY() + 2.0f);
            p.lineTo(c.getCentreX() + 3.0f, c.getY() + 5.0f);
            p.lineTo(c.getRight(), c.getBottom() - 2.0f);
            g.strokePath(p, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else // TagPad (2x2 MPC pads)
        {
            const float s = (c.getWidth() - 4.0f) * 0.5f;
            for (int i = 0; i < 4; ++i)
                g.fillRoundedRectangle(c.getX() + (i % 2) * (s + 4.0f), c.getY() + (i / 2) * (s + 4.0f), s, s, 3.0f);
        }

        if (isActiveDot)
        {
            g.setColour(juce::Colour(0xff22c55e));
            g.fillEllipse(iconBox.getRight() - 9.0f, iconBox.getY() + 2.0f, 7.5f, 7.5f);
        }

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(getButtonText(), area.toNearestInt(), juce::Justification::centred);
    }

private:
    Kind kind; juce::Colour col1, col2;
};
