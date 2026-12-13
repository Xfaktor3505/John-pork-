#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <functional>
#include <memory>

// ==============================================================================
// 1024-Point Radix-2 FFT with Pro-Q 4 +4.5 dB/oct Perceptual Tilt
// ==============================================================================
struct TrapFFT1024
{
    static constexpr int N = 1024;

    static void computeMagnitudes(const float* timeDomain, float* outMagDb, double sampleRate, bool tilt = true)
    {
        std::array<std::complex<float>, N> data;
        for (int i = 0; i < N; ++i)
            data[i] = { timeDomain[i] * 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * i / (N - 1))), 0.0f };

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
                    auto u = data[i + j], v = data[i + j + len / 2] * w;
                    data[i + j] = u + v; data[i + j + len / 2] = u - v; w *= wlen;
                }
            }
        }
        const double sr = (sampleRate > 0.0) ? sampleRate : 44100.0;
        for (int i = 0; i < N / 2; ++i)
        {
            float db = 20.0f * std::log10(std::max(1e-6f, std::abs(data[i]) / (N * 0.25f)));
            if (tilt && i > 0)
                db += static_cast<float>(4.5 * std::log2(std::max(20.0, i * sr / N) / 1000.0));
            outMagDb[i] = juce::jlimit(-100.0f, 6.0f, db);
        }
    }
};

// ==============================================================================
// Pure C++ Biquad Filter + Per-Band Stereo/M/S/L/R + 12/24 dB/oct Cascade
// ==============================================================================
struct TrapBiquad
{
    enum Type { Bell = 0, LowShelf, LowCut, HighShelf, HighCut, Notch, BandPass };
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1[2] = { 0.0, 0.0 }, z2[2] = { 0.0, 0.0 };

    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

    void update(int type, double sr, double freq, double q, double gainDb)
    {
        if (sr <= 0.0) return;
        freq = juce::jlimit(20.0, sr * 0.45, freq);
        q = juce::jlimit(0.1, 18.0, q);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * freq / sr;
        const double cosW0 = std::cos(w0), sinW0 = std::sin(w0);
        const double alpha = sinW0 / (2.0 * q), A = std::pow(10.0, gainDb / 40.0);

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
            case Notch:
                b0 = 1.0; b1 = -2.0 * cosW0; b2 = 1.0;
                a0 = 1.0 + alpha; a1 = -2.0 * cosW0; a2 = 1.0 - alpha; break;
            case BandPass:
                b0 = alpha; b1 = 0.0; b2 = -alpha;
                a0 = 1.0 + alpha; a1 = -2.0 * cosW0; a2 = 1.0 - alpha; break;
            case Bell:
            default:
                b0 = 1.0 + alpha * A; b1 = -2.0 * cosW0; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cosW0; a2 = 1.0 - alpha / A; break;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }

    inline float process(int ch, float in)
    {
        const double x = static_cast<double>(in), y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch]; z2[ch] = b2 * x - a2 * y;
        return static_cast<float>(y);
    }

    double getMagnitudeDb(double freq, double sr) const
    {
        if (sr <= 0.0) return 0.0;
        const double w = 2.0 * juce::MathConstants<double>::pi * freq / sr;
        const double cosW = std::cos(w), cos2W = std::cos(2.0 * w);
        const double num = b0 * b0 + b1 * b1 + b2 * b2 + 2.0 * (b0 * b1 + b1 * b2) * cosW + 2.0 * b0 * b2 * cos2W;
        const double den = 1.0 + a1 * a1 + a2 * a2 + 2.0 * (a1 + a1 * a2) * cosW + 2.0 * a2 * cos2W;
        return 20.0 * std::log10(std::max(1e-6, std::sqrt(std::max(1e-12, num / std::max(1e-12, den)))));
    }
};

struct TrapEqBandDSP
{
    TrapBiquad s1, s2;
    bool active = false, use24 = false;
    int placement = 0; // 0: Stereo, 1: Left, 2: Right, 3: Mid, 4: Side

    void reset() { s1.reset(); s2.reset(); }

    void update(bool on, int type, int slopeIdx, int place, double sr, double freq, double q, double gainDb)
    {
        active = on;
        placement = place;
        use24 = (slopeIdx == 1) && (type == TrapBiquad::LowCut || type == TrapBiquad::HighCut ||
                                    type == TrapBiquad::LowShelf || type == TrapBiquad::HighShelf);
        if (!active) return;
        const double gStage = use24 ? (gainDb * 0.5) : gainDb;
        s1.update(type, sr, freq, q, gStage);
        if (use24) s2.update(type, sr, freq, q, gStage);
    }

    inline void processStereo(float& l, float& r)
    {
        if (!active) return;
        auto run = [&](int ch, float x) { float y = s1.process(ch, x); return use24 ? s2.process(ch, y) : y; };
        if (placement == 0) { l = run(0, l); r = run(1, r); }
        else if (placement == 1) { l = run(0, l); }
        else if (placement == 2) { r = run(1, r); }
        else if (placement == 3)
        {
            float m = run(0, 0.5f * (l + r)), sd = 0.5f * (l - r);
            l = m + sd; r = m - sd;
        }
        else
        {
            float m = 0.5f * (l + r), sd = run(1, 0.5f * (l - r));
            l = m + sd; r = m - sd;
        }
    }

    double getMagDb(double freq, double sr) const
    {
        if (!active) return 0.0;
        return s1.getMagnitudeDb(freq, sr) + (use24 ? s2.getMagnitudeDb(freq, sr) : 0.0);
    }
};

// ==============================================================================
// Pro-Q 4 Flat Matte Knob LookAndFeel (for Floating Curved HUD)
// ==============================================================================
class TrapQ4LookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float startAngle, float endAngle, juce::Slider& slider) override
    {
        auto b = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                        static_cast<float>(width), static_cast<float>(height)).reduced(3.0f);
        const float r = std::min(b.getWidth(), b.getHeight()) * 0.5f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float angle = startAngle + sliderPos * (endAngle - startAngle);
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);
        const bool isBipolar = slider.getProperties().getWithDefault("bipolar", false);

        // Outer recessed halo ring
        const float ringR = r - 1.5f;
        juce::Path bg; bg.addCentredArc(cx, cy, ringR, ringR, 0.0f, startAngle, endAngle, true);
        g.setColour(juce::Colours::white.withAlpha(0.11f));
        g.strokePath(bg, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Active glowing arc (bipolar from 12 o'clock for Gain)
        juce::Path arc;
        if (isBipolar)
        {
            const float midA = 0.5f * (startAngle + endAngle);
            arc.addCentredArc(cx, cy, ringR, ringR, 0.0f, std::min(midA, angle), std::max(midA, angle), true);
        }
        else
        {
            arc.addCentredArc(cx, cy, ringR, ringR, 0.0f, startAngle, angle, true);
        }
        g.setColour(accent.withAlpha(0.32f));
        g.strokePath(arc, juce::PathStrokeType(5.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(accent);
        g.strokePath(arc, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Flat matte Pro-Q 4 dark body
        const float bodyR = r - 4.5f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff25252d), cx, cy - bodyR,
                                               juce::Colour(0xff141419), cx, cy + bodyR, false));
        g.fillEllipse(cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawEllipse(cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.0f);

        // Crisp Pro-Q 4 indicator tick
        juce::Path tick;
        tick.addRoundedRectangle(-1.2f, -bodyR + 3.0f, 2.4f, bodyR * 0.36f, 1.2f);
        tick.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
        g.setColour(juce::Colours::white.withAlpha(0.92f));
        g.fillPath(tick);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& btn, const juce::Colour& bg, bool hover, bool down) override
    {
        auto r = btn.getLocalBounds().toFloat().reduced(0.5f);
        auto c = down ? bg.brighter(0.15f) : (hover ? bg.brighter(0.08f) : bg);
        g.setColour(c);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawRoundedRectangle(r, 6.0f, 0.8f);
    }
};

// ==============================================================================
// Trap·Q⁴ — Widescreen FabFilter Pro-Q 4 Replica Component
// ==============================================================================
class TrapQ4Component : public juce::Component
{
public:
    static constexpr int NumBands = 8;

    TrapQ4Component(juce::AudioProcessorValueTreeState& state,
                    std::function<void(float*, float*)> getPrePostFFTBlocks,
                    std::function<std::pair<float, float>()> getOutputPeaks,
                    std::function<double()> getSampleRate,
                    std::function<void()> onExitToHome)
        : apvts(state),
          fetchFFT(std::move(getPrePostFFTBlocks)),
          fetchPeaks(std::move(getOutputPeaks)),
          fetchSR(std::move(getSampleRate)),
          exitToHome(std::move(onExitToHome)),
          hud(*this)
    {
        setLookAndFeel(&lnf);
        smoothedPre.fill(-100.0f);
        smoothedPost.fill(-100.0f);

        auto styleTopBtn = [this](juce::TextButton& b, const juce::String& t)
        {
            b.setButtonText(t);
            b.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
            b.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcbd5e1));
            addAndMakeVisible(b);
        };

        styleTopBtn(abBtn, "A/B");
        abBtn.onClick = [this] { toggleAB(); };

        styleTopBtn(copyBtn, "Copy");
        copyBtn.onClick = [this] { copyAB(); };

        styleTopBtn(prevPresetBtn, "<");
        prevPresetBtn.onClick = [this] { loadEqPreset((presetIdx + 5) % 6); };

        styleTopBtn(nextPresetBtn, ">");
        nextPresetBtn.onClick = [this] { loadEqPreset((presetIdx + 1) % 6); };

        styleTopBtn(rangeBtn, "12 dB");
        rangeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff232128));
        rangeBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xfffacc15));
        rangeBtn.onClick = [this]
        {
            rangeIdx = (rangeIdx + 1) % 3;
            const float ranges[3] = { 6.0f, 12.0f, 30.0f };
            displayRangeDb = ranges[rangeIdx];
            rangeBtn.setButtonText(juce::String(static_cast<int>(displayRangeDb)) + " dB");
            repaint();
        };

        styleTopBtn(homeBtn, "Phone Home");
        homeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff27252e));
        homeBtn.onClick = [this] { if (exitToHome) exitToHome(); };

        styleTopBtn(pianoBtn, "Keys");
        pianoBtn.onClick = [this] { showPiano = !showPiano; resized(); repaint(); };

        styleTopBtn(analyzerBtn, "Analyzer: Pre+Post");
        analyzerBtn.onClick = [this]
        {
            analyzerMode = (analyzerMode + 1) % 4;
            const char* labels[4] = { "Analyzer: Pre+Post", "Analyzer: Post", "Analyzer: Pre", "Analyzer: Off" };
            analyzerBtn.setButtonText(labels[analyzerMode]);
            repaint();
        };

        styleTopBtn(eqBypassBtn, "EQ: ON");
        eqBypassBtn.onClick = [this]
        {
            if (auto* p = apvts.getParameter("eq_on"))
            {
                const bool next = apvts.getRawParameterValue("eq_on")->load() < 0.5f;
                p->setValueNotifyingHost(next ? 1.0f : 0.0f);
                eqBypassBtn.setButtonText(next ? "EQ: ON" : "EQ: BYP");
            }
        };

        addAndMakeVisible(hud);
        captureSnapshot(slotB);
        selectBand(0);
    }

    ~TrapQ4Component() override { setLookAndFeel(nullptr); }

    static juce::Colour getBandColour(int idx)
    {
        static const juce::uint32 cols[8] = {
            0xff4ade80, 0xff38bdf8, 0xfff472b6, 0xfffbbf24,
            0xffa78bfa, 0xfffb7185, 0xffa3e635, 0xff22d3ee
        };
        return juce::Colour(cols[idx % 8]);
    }

    void tick()
    {
        if (fetchFFT && analyzerMode != 3)
        {
            float preBuf[TrapFFT1024::N], postBuf[TrapFFT1024::N];
            float preDb[TrapFFT1024::N / 2], postDb[TrapFFT1024::N / 2];
            fetchFFT(preBuf, postBuf);
            const double sr = fetchSR ? fetchSR() : 44100.0;
            TrapFFT1024::computeMagnitudes(preBuf, preDb, sr, true);
            TrapFFT1024::computeMagnitudes(postBuf, postDb, sr, true);

            for (int i = 0; i < TrapFFT1024::N / 2; ++i)
            {
                smoothedPre[i]  = (preDb[i]  > smoothedPre[i])  ? (smoothedPre[i]  * 0.35f + preDb[i]  * 0.65f) : (smoothedPre[i]  * 0.88f + preDb[i]  * 0.12f);
                smoothedPost[i] = (postDb[i] > smoothedPost[i]) ? (smoothedPost[i] * 0.35f + postDb[i] * 0.65f) : (smoothedPost[i] * 0.88f + postDb[i] * 0.12f);
            }
        }
        if (fetchPeaks)
        {
            auto [pL, pR] = fetchPeaks();
            meterL = std::max(pL, meterL * 0.84f);
            meterR = std::max(pR, meterR * 0.84f);
            const float peakDb = juce::Decibels::gainToDecibels(std::max(1e-4f, std::max(pL, pR)));
            if (peakDb > peakHoldDb) peakHoldDb = peakDb;
            else peakHoldDb = std::max(-60.0f, peakHoldDb - 0.18f);
        }
        hud.refreshReadouts();
        repaint();
    }

    void resized() override
    {
        const int w = getWidth(), h = getHeight();
        abBtn.setBounds(342, 8, 38, 22);
        copyBtn.setBounds(384, 8, 42, 22);
        prevPresetBtn.setBounds(448, 8, 24, 22);
        nextPresetBtn.setBounds(650, 8, 24, 22);
        homeBtn.setBounds(w - 96, 8, 84, 22);

        rangeBtn.setBounds(w - 96, 48, 44, 22);

        pianoBtn.setBounds(10, h - 24, 46, 20);
        eqBypassBtn.setBounds(64, h - 24, 66, 20);
        analyzerBtn.setBounds(w - 255, h - 24, 134, 20);

        const int hudW = 396, hudH = 128;
        const int hudY = h - (showPiano ? 174 : 152);
        hud.setBounds((w - 50) / 2 - hudW / 2, hudY, hudW, hudH);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        const float topH = 38.0f, botH = 28.0f, meterW = 46.0f;
        const float pianoH = showPiano ? 24.0f : 0.0f;
        graphRect = juce::Rectangle<float>(8.0f, topH + 2.0f, b.getWidth() - meterW - 14.0f, b.getHeight() - topH - botH - pianoH - 6.0f);

        // Obsidian Background
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff18171d), 0.0f, 0.0f,
                                               juce::Colour(0xff111015), 0.0f, b.getHeight(), false));
        g.fillRect(b);

        // 1. Top Bar + FabFilter-style Curved Wing Emblem
        g.setColour(juce::Colour(0xff131217));
        g.fillRect(0.0f, 0.0f, b.getWidth(), topH);

        juce::Path wing;
        wing.startNewSubPath(0.0f, 0.0f);
        wing.lineTo(315.0f, 0.0f);
        wing.cubicTo(295.0f, 36.0f, 275.0f, 38.0f, 240.0f, 38.0f);
        wing.lineTo(0.0f, 38.0f);
        wing.closeSubPath();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff23212c), 0.0f, 0.0f,
                                               juce::Colour(0xff17161d), 0.0f, 38.0f, false));
        g.fillPath(wing);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.strokePath(wing, juce::PathStrokeType(1.0f));

        // Binary 10101 emblem + trapfilter Trap·Q⁴
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 8.0f, juce::Font::bold));
        g.drawMultiLineText("10101\n01101\n11001", 34, 13, 40, juce::Justification::left);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
        g.drawText("trapfilter", 78, 4, 88, 20, juce::Justification::left);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.setFont(juce::FontOptions(8.5f));
        g.drawText("trapphone instruments", 78, 22, 100, 12, juce::Justification::left);

        g.setColour(juce::Colour(0xfff59e0b));
        g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
        g.drawText("Trap·Q", 174, 6, 78, 26, juce::Justification::left);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("4", 248, 5, 16, 16, juce::Justification::left);

        // Center Preset Name
        static const char* presetNames[6] = { "Default Setting", "Vocal Air", "808 Clean Sub", "Phone Box", "Master Smile", "Harshness Cut" };
        g.setColour(juce::Colours::white.withAlpha(0.82f));
        g.setFont(juce::FontOptions(12.5f));
        g.drawText(presetNames[presetIdx], 472, 8, 178, 22, juce::Justification::centred);

        // 2. Main Frequency & dB Grid
        drawGrid(g);

        // 3. Pre+Post Smooth Tilted FFT Spectrum Analyzer
        drawAnalyzer(g);

        // 4. Rebuild local UI DSP snapshot & Draw Individual + Combined Gold EQ Curve
        updateUiDspSnapshot();
        drawEqCurvesAndNodes(g);

        // 5. Right-Side Stereo Output Peak Meter
        drawOutputMeter(g, juce::Rectangle<float>(b.getRight() - meterW + 4.0f, topH + 8.0f, meterW - 10.0f, graphRect.getHeight() - 8.0f));

        // 6. Optional Musical Piano Keyboard Strip
        if (showPiano)
            drawPianoStrip(g, juce::Rectangle<float>(graphRect.getX(), graphRect.getBottom() + 2.0f, graphRect.getWidth(), pianoH - 2.0f));

        // 7. Bottom Status Bar
        g.setColour(juce::Colour(0xff121116));
        g.fillRect(0.0f, b.getBottom() - botH, b.getWidth(), botH);
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawHorizontalLine(static_cast<int>(b.getBottom() - botH), 0.0f, b.getWidth());

        g.setColour(juce::Colours::white.withAlpha(0.68f));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText("Zero Latency", 150, static_cast<int>(b.getBottom() - 24), 100, 20, juce::Justification::left);

        // Center Insert pill
        auto pill = juce::Rectangle<float>(b.getCentreX() - 74.0f, b.getBottom() - 24.0f, 148.0f, 20.0f);
        g.setColour(juce::Colour(0xff1e1d24)); g.fillRoundedRectangle(pill, 8.0f);
        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.drawText("TrapPhone · Insert 1", pill.toNearestInt(), juce::Justification::centred);

        const float outDb = apvts.getRawParameterValue("eq_out")->load();
        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.drawText("100%   " + juce::String(outDb, 1) + " dB", static_cast<int>(b.getRight() - 115), static_cast<int>(b.getBottom() - 24), 108, 20, juce::Justification::right);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (showPiano && e.position.y >= graphRect.getBottom() && e.position.y <= graphRect.getBottom() + 26.0f)
        {
            const float freq = xToFreq(e.position.x);
            const int midi = static_cast<int>(std::round(69.0 + 12.0 * std::log2(freq / 440.0)));
            const float snappedFreq = static_cast<float>(440.0 * std::pow(2.0, (midi - 69) / 12.0));
            setBandParam(selectedBand, "eq_f", snappedFreq);
            repaint();
            return;
        }

        if (!graphRect.contains(e.position)) return;

        int hit = findBandNodeAt(e.position);
        if (hit >= 0)
        {
            if (e.mods.isRightButtonDown())
            {
                setBandParam(hit, "eq_en", 0.0f);
                selectFirstActiveBand();
                repaint();
                return;
            }
            selectBand(hit);
            draggingBand = hit;
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (!graphRect.contains(e.position)) return;
        int hit = findBandNodeAt(e.position);
        int target = hit;
        if (target < 0)
        {
            for (int i = 0; i < NumBands; ++i)
                if (apvts.getRawParameterValue("eq_en" + juce::String(i))->load() < 0.5f) { target = i; break; }
            if (target < 0) target = selectedBand;
        }
        setBandParam(target, "eq_en", 1.0f);
        setBandParam(target, "eq_f", xToFreq(e.position.x));
        setBandParam(target, "eq_g", yToDb(e.position.y));
        selectBand(target);
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (draggingBand < 0) return;
        setBandParam(draggingBand, "eq_f", xToFreq(e.position.x));
        setBandParam(draggingBand, "eq_g", yToDb(e.position.y));
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override { draggingBand = -1; }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (!graphRect.contains(e.position)) return;
        const int target = (findBandNodeAt(e.position) >= 0) ? findBandNodeAt(e.position) : selectedBand;
        const float curQ = apvts.getRawParameterValue("eq_q" + juce::String(target))->load();
        const float factor = (wheel.deltaY > 0.0f) ? 1.14f : (1.0f / 1.14f);
        setBandParam(target, "eq_q", juce::jlimit(0.1f, 18.0f, curQ * factor));
        repaint();
    }

    // --- Band Management Helpers (Used by HUD) ---
    void selectBand(int b)
    {
        selectedBand = juce::jlimit(0, NumBands - 1, b);
        hud.bindToBand(selectedBand);
        hud.setVisible(apvts.getRawParameterValue("eq_en" + juce::String(selectedBand))->load() > 0.5f);
        repaint();
    }

    void selectFirstActiveBand()
    {
        for (int i = 0; i < NumBands; ++i)
            if (apvts.getRawParameterValue("eq_en" + juce::String(i))->load() > 0.5f) { selectBand(i); return; }
        hud.setVisible(false);
    }

    void setBandParam(int b, const juce::String& prefix, float val)
    {
        if (auto* p = apvts.getParameter(prefix + juce::String(b)))
            p->setValueNotifyingHost(p->convertTo0to1(val));
    }

private:
    // ==========================================================================
    // Floating Curved HUD Panel (Exact Pro-Q 4 Arch Over Gain Knob)
    // ==========================================================================
    class FloatingBandHUD : public juce::Component
    {
    public:
        explicit FloatingBandHUD(TrapQ4Component& o) : owner(o)
        {
            setInterceptsMouseClicks(true, true);

            auto setupKnob = [this](juce::Slider& s, bool bipolar)
            {
                s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                if (bipolar) s.getProperties().set("bipolar", true);
                addAndMakeVisible(s);
            };
            setupKnob(freqKnob, false);
            setupKnob(gainKnob, true);
            setupKnob(qKnob, false);

            auto setupPill = [this](juce::TextButton& b, const juce::String& txt)
            {
                b.setButtonText(txt);
                b.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff22212b));
                b.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffe2e8f0));
                addAndMakeVisible(b);
            };

            setupPill(powerBtn, "O");
            powerBtn.onClick = [this] { owner.setBandParam(bandIdx, "eq_en", 0.0f); owner.selectFirstActiveBand(); };

            setupPill(shapeBtn, "Bell");
            shapeBtn.onClick = [this]
            {
                const int cur = static_cast<int>(owner.apvts.getRawParameterValue("eq_t" + juce::String(bandIdx))->load());
                owner.setBandParam(bandIdx, "eq_t", static_cast<float>((cur + 1) % 7));
                refreshReadouts();
            };

            setupPill(slopeBtn, "12 dB/oct");
            slopeBtn.onClick = [this]
            {
                const int cur = static_cast<int>(owner.apvts.getRawParameterValue("eq_sl" + juce::String(bandIdx))->load());
                owner.setBandParam(bandIdx, "eq_sl", static_cast<float>((cur + 1) % 2));
                refreshReadouts();
            };

            setupPill(placeBtn, "Stereo");
            placeBtn.onClick = [this]
            {
                const int cur = static_cast<int>(owner.apvts.getRawParameterValue("eq_pl" + juce::String(bandIdx))->load());
                owner.setBandParam(bandIdx, "eq_pl", static_cast<float>((cur + 1) % 5));
                refreshReadouts();
            };

            setupPill(prevBandBtn, "<");
            prevBandBtn.onClick = [this] { owner.selectBand((bandIdx + NumBands - 1) % NumBands); owner.setBandParam(owner.selectedBand, "eq_en", 1.0f); owner.selectBand(owner.selectedBand); };

            setupPill(nextBandBtn, ">");
            nextBandBtn.onClick = [this] { owner.selectBand((bandIdx + 1) % NumBands); owner.setBandParam(owner.selectedBand, "eq_en", 1.0f); owner.selectBand(owner.selectedBand); };

            setupPill(deleteBtn, "X");
            deleteBtn.onClick = [this] { owner.setBandParam(bandIdx, "eq_en", 0.0f); owner.selectFirstActiveBand(); };

            setupPill(invertBtn, "Invert");
            invertBtn.onClick = [this]
            {
                const float g = owner.apvts.getRawParameterValue("eq_g" + juce::String(bandIdx))->load();
                owner.setBandParam(bandIdx, "eq_g", -g);
            };
        }

        void bindToBand(int b)
        {
            bandIdx = b;
            const auto col = TrapQ4Component::getBandColour(b);
            freqKnob.setColour(juce::Slider::rotarySliderFillColourId, col);
            gainKnob.setColour(juce::Slider::rotarySliderFillColourId, col);
            qKnob.setColour(juce::Slider::rotarySliderFillColourId, col);

            freqAtt.reset(); gainAtt.reset(); qAtt.reset();
            const juce::String idx(b);
            freqAtt = std::make_unique<SliderAtt>(owner.apvts, "eq_f" + idx, freqKnob);
            gainAtt = std::make_unique<SliderAtt>(owner.apvts, "eq_g" + idx, gainKnob);
            qAtt    = std::make_unique<SliderAtt>(owner.apvts, "eq_q" + idx, qKnob);
            refreshReadouts();
        }

        void refreshReadouts()
        {
            static const char* shapes[7] = { "Bell", "Low Shelf", "Low Cut", "High Shelf", "High Cut", "Notch", "Band Pass" };
            static const char* slopes[2] = { "12 dB/oct", "24 dB/oct" };
            static const char* places[5] = { "Stereo", "Left", "Right", "Mid", "Side" };

            const juce::String idx(bandIdx);
            shapeBtn.setButtonText(shapes[juce::jlimit(0, 6, static_cast<int>(owner.apvts.getRawParameterValue("eq_t" + idx)->load()))]);
            slopeBtn.setButtonText(slopes[juce::jlimit(0, 1, static_cast<int>(owner.apvts.getRawParameterValue("eq_sl" + idx)->load()))]);
            placeBtn.setButtonText(places[juce::jlimit(0, 4, static_cast<int>(owner.apvts.getRawParameterValue("eq_pl" + idx)->load()))]);
            repaint();
        }

        void resized() override
        {
            powerBtn.setBounds(10, 30, 22, 20);
            shapeBtn.setBounds(10, 56, 76, 24);
            slopeBtn.setBounds(10, 86, 76, 20);

            freqKnob.setBounds(96, 44, 54, 54);
            gainKnob.setBounds(160, 28, 76, 76);
            qKnob.setBounds(246, 44, 54, 54);

            prevBandBtn.setBounds(312, 30, 18, 18);
            nextBandBtn.setBounds(350, 30, 18, 18);
            deleteBtn.setBounds(370, 30, 18, 18);
            placeBtn.setBounds(312, 56, 74, 24);
            invertBtn.setBounds(322, 86, 54, 20);
        }

        void paint(juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            const float cx = b.getCentreX();
            const auto col = TrapQ4Component::getBandColour(bandIdx);

            // Signature Pro-Q 4 Arched HUD Silhouette
            juce::Path hudPath;
            hudPath.startNewSubPath(14.0f, 24.0f);
            hudPath.lineTo(cx - 88.0f, 24.0f);
            hudPath.cubicTo(cx - 42.0f, 24.0f, cx - 36.0f, 4.0f, cx, 4.0f);
            hudPath.cubicTo(cx + 36.0f, 4.0f, cx + 42.0f, 24.0f, cx + 88.0f, 24.0f);
            hudPath.lineTo(b.getRight() - 14.0f, 24.0f);
            hudPath.quadraticTo(b.getRight(), 24.0f, b.getRight(), 38.0f);
            hudPath.lineTo(b.getRight(), b.getBottom() - 14.0f);
            hudPath.quadraticTo(b.getRight(), b.getBottom(), b.getRight() - 14.0f, b.getBottom());
            hudPath.lineTo(14.0f, b.getBottom());
            hudPath.quadraticTo(0.0f, b.getBottom(), 0.0f, b.getBottom() - 14.0f);
            hudPath.lineTo(0.0f, 38.0f);
            hudPath.quadraticTo(0.0f, 24.0f, 14.0f, 24.0f);
            hudPath.closeSubPath();

            g.setGradientFill(juce::ColourGradient(juce::Colour(0xe8242230), cx, 4.0f,
                                                   juce::Colour(0xf216151d), cx, b.getBottom(), false));
            g.fillPath(hudPath);

            // Subtle band-colored ambient dome glow
            g.setGradientFill(juce::ColourGradient(col.withAlpha(0.22f), cx, 8.0f,
                                                   juce::Colours::transparentBlack, cx, 70.0f, true));
            g.fillPath(hudPath);

            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.strokePath(hudPath, juce::PathStrokeType(1.1f));

            // Readouts & Labels
            const juce::String idx(bandIdx);
            const float fVal = owner.apvts.getRawParameterValue("eq_f" + idx)->load();
            const float gVal = owner.apvts.getRawParameterValue("eq_g" + idx)->load();
            const float qVal = owner.apvts.getRawParameterValue("eq_q" + idx)->load();

            g.setColour(juce::Colours::white.withAlpha(0.75f));
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText(juce::String(gVal, 1) + " dB", static_cast<int>(cx - 35), 12, 70, 14, juce::Justification::centred);
            g.drawText(juce::String(bandIdx + 1), 330, 30, 20, 18, juce::Justification::centred);
            g.drawText(juce::String(qVal, 2), 246, 30, 54, 14, juce::Justification::centred);

            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.setColour(juce::Colours::white.withAlpha(0.65f));
            g.drawText(fVal >= 1000.0f ? (juce::String(fVal / 1000.0f, 2) + "k") : (juce::String(static_cast<int>(fVal)) + " Hz"),
                       90, 99, 66, 13, juce::Justification::centred);
            g.drawText("GAIN", 160, 106, 76, 13, juce::Justification::centred);
            g.drawText("Q", 246, 99, 54, 13, juce::Justification::centred);
        }

    private:
        TrapQ4Component& owner;
        int bandIdx = 0;
        juce::Slider freqKnob, gainKnob, qKnob;
        juce::TextButton powerBtn, shapeBtn, slopeBtn, placeBtn, prevBandBtn, nextBandBtn, deleteBtn, invertBtn;
        using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
        std::unique_ptr<SliderAtt> freqAtt, gainAtt, qAtt;
    };

    // --- Coordinate Conversions ---
    float freqToX(float f) const { return graphRect.getX() + (std::log10(juce::jlimit(20.0f, 20000.0f, f) / 20.0f) / 3.0f) * graphRect.getWidth(); }
    float xToFreq(float x) const { return 20.0f * std::pow(1000.0f, juce::jlimit(0.0f, 1.0f, (x - graphRect.getX()) / graphRect.getWidth())); }
    float dbToY(float db) const { return graphRect.getCentreY() - (db / displayRangeDb) * (graphRect.getHeight() * 0.45f); }
    float yToDb(float y) const { return juce::jlimit(-30.0f, 30.0f, (graphRect.getCentreY() - y) / (graphRect.getHeight() * 0.45f) * displayRangeDb); }

    int findBandNodeAt(juce::Point<float> pt) const
    {
        int best = -1; float bestDist = 18.0f;
        for (int i = 0; i < NumBands; ++i)
        {
            const juce::String idx(i);
            if (apvts.getRawParameterValue("eq_en" + idx)->load() < 0.5f) continue;
            const float x = freqToX(apvts.getRawParameterValue("eq_f" + idx)->load());
            const float y = dbToY(apvts.getRawParameterValue("eq_g" + idx)->load());
            const float d = pt.getDistanceFrom({ x, y });
            if (d < bestDist) { bestDist = d; best = i; }
        }
        return best;
    }

    void drawGrid(juce::Graphics& g)
    {
        // Vertical log grid lines
        static constexpr float majorFreqs[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        static const char* freqLabels[]     = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };

        g.setFont(juce::FontOptions(10.5f));
        for (int i = 0; i < 10; ++i)
        {
            const float x = freqToX(majorFreqs[i]);
            g.setColour(juce::Colours::white.withAlpha(0.06f));
            g.drawVerticalLine(static_cast<int>(x), graphRect.getY(), graphRect.getBottom());
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.drawText(freqLabels[i], static_cast<int>(x - 18), static_cast<int>(graphRect.getBottom() - 16), 36, 14, juce::Justification::centred);
        }

        // Horizontal dB lines + Gold EQ Scale + Grey Analyzer Scale
        const float step = (displayRangeDb <= 6.0f) ? 2.0f : (displayRangeDb <= 12.0f ? 3.0f : 6.0f);
        for (float db = -displayRangeDb; db <= displayRangeDb + 0.1f; db += step)
        {
            const float y = dbToY(db);
            g.setColour(juce::Colours::white.withAlpha(std::abs(db) < 0.01f ? 0.14f : 0.045f));
            g.drawHorizontalLine(static_cast<int>(y), graphRect.getX(), graphRect.getRight());

            g.setColour(juce::Colour(0xffeab308).withAlpha(0.85f));
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            const juce::String txt = (db > 0.0f ? "+" : "") + juce::String(static_cast<int>(db));
            g.drawText(txt, static_cast<int>(graphRect.getRight() - 62), static_cast<int>(y - 7), 28, 14, juce::Justification::right);
        }

        g.setColour(juce::Colours::white.withAlpha(0.35f));
        g.setFont(juce::FontOptions(9.5f));
        for (int aDb = 0; aDb >= -100; aDb -= 10)
        {
            const float norm = static_cast<float>(aDb + 100) / 100.0f;
            const float y = graphRect.getBottom() - 16.0f - norm * (graphRect.getHeight() - 30.0f);
            g.drawText(juce::String(aDb), static_cast<int>(graphRect.getRight() - 28), static_cast<int>(y - 6), 24, 12, juce::Justification::right);
        }
    }

    void drawAnalyzer(juce::Graphics& g)
    {
        if (analyzerMode == 3) return;
        const double sr = fetchSR ? fetchSR() : 44100.0;

        auto drawSpec = [&](const std::array<float, TrapFFT1024::N / 2>& data, juce::Colour fillCol, juce::Colour lineCol)
        {
            juce::Path p; bool started = false;
            for (int bin = 1; bin < TrapFFT1024::N / 2; ++bin)
            {
                const float f = static_cast<float>(bin * sr / TrapFFT1024::N);
                if (f < 20.0f || f > 20000.0f) continue;
                const float x = freqToX(f);
                const float normY = juce::jlimit(0.0f, 1.0f, (data[bin] + 100.0f) / 100.0f);
                const float y = graphRect.getBottom() - 16.0f - normY * (graphRect.getHeight() - 30.0f);
                if (!started) { p.startNewSubPath(x, graphRect.getBottom()); p.lineTo(x, y); started = true; }
                else p.lineTo(x, y);
            }
            if (started)
            {
                p.lineTo(graphRect.getRight(), graphRect.getBottom()); p.closeSubPath();
                g.setColour(fillCol); g.fillPath(p);
                g.setColour(lineCol); g.strokePath(p, juce::PathStrokeType(1.1f));
            }
        };

        if (analyzerMode == 0 || analyzerMode == 2)
            drawSpec(smoothedPre, juce::Colour(0xff94a3b8).withAlpha(0.10f), juce::Colour(0xff94a3b8).withAlpha(0.28f));
        if (analyzerMode == 0 || analyzerMode == 1)
            drawSpec(smoothedPost, juce::Colour(0xffe2e8f0).withAlpha(0.14f), juce::Colour(0xfff8fafc).withAlpha(0.42f));
    }

    void updateUiDspSnapshot()
    {
        const double sr = fetchSR ? fetchSR() : 44100.0;
        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;
        for (int b = 0; b < NumBands; ++b)
        {
            const juce::String idx(b);
            uiBands[b].update(eqOn && (apvts.getRawParameterValue("eq_en" + idx)->load() > 0.5f),
                              static_cast<int>(apvts.getRawParameterValue("eq_t" + idx)->load()),
                              static_cast<int>(apvts.getRawParameterValue("eq_sl" + idx)->load()),
                              static_cast<int>(apvts.getRawParameterValue("eq_pl" + idx)->load()),
                              sr,
                              apvts.getRawParameterValue("eq_f" + idx)->load(),
                              apvts.getRawParameterValue("eq_q" + idx)->load(),
                              apvts.getRawParameterValue("eq_g" + idx)->load());
        }
    }

    void drawEqCurvesAndNodes(juce::Graphics& g)
    {
        const double sr = fetchSR ? fetchSR() : 44100.0;
        const float zeroY = dbToY(0.0f);
        const int steps = 220;

        // Selected band tinted translucent fill (exact Pro-Q 4 green glow in screenshot)
        if (uiBands[selectedBand].active)
        {
            juce::Path bandFill;
            for (int i = 0; i <= steps; ++i)
            {
                const float norm = static_cast<float>(i) / steps;
                const double freq = 20.0 * std::pow(1000.0, norm);
                const float x = graphRect.getX() + norm * graphRect.getWidth();
                const float y = dbToY(static_cast<float>(juce::jlimit(-36.0, 36.0, uiBands[selectedBand].getMagDb(freq, sr))));
                if (i == 0) { bandFill.startNewSubPath(x, zeroY); bandFill.lineTo(x, y); }
                else bandFill.lineTo(x, y);
            }
            bandFill.lineTo(graphRect.getRight(), zeroY);
            bandFill.closeSubPath();
            const auto bCol = getBandColour(selectedBand);
            g.setGradientFill(juce::ColourGradient(bCol.withAlpha(0.24f), 0.0f, graphRect.getY(),
                                                   bCol.withAlpha(0.03f), 0.0f, zeroY, false));
            g.fillPath(bandFill);
        }

        // Overall Combined Gold Curve
        juce::Path totalCurve;
        for (int i = 0; i <= steps; ++i)
        {
            const float norm = static_cast<float>(i) / steps;
            const double freq = 20.0 * std::pow(1000.0, norm);
            double sumDb = 0.0;
            for (int b = 0; b < NumBands; ++b) sumDb += uiBands[b].getMagDb(freq, sr);
            const float x = graphRect.getX() + norm * graphRect.getWidth();
            const float y = dbToY(static_cast<float>(juce::jlimit(-36.0, 36.0, sumDb)));
            if (i == 0) totalCurve.startNewSubPath(x, y); else totalCurve.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.32f));
        g.strokePath(totalCurve, juce::PathStrokeType(5.0f));
        g.setColour(juce::Colour(0xfffacc15));
        g.strokePath(totalCurve, juce::PathStrokeType(2.2f));

        // Band Nodes (Pro-Q 4 Glowing Colored Dots with White Halo)
        for (int i = 0; i < NumBands; ++i)
        {
            const juce::String idx(i);
            if (apvts.getRawParameterValue("eq_en" + idx)->load() < 0.5f) continue;
            const float x = freqToX(apvts.getRawParameterValue("eq_f" + idx)->load());
            const float y = dbToY(apvts.getRawParameterValue("eq_g" + idx)->load());
            const auto col = getBandColour(i);
            const bool sel = (i == selectedBand);
            const float r = sel ? 8.0f : 6.0f;

            if (sel)
            {
                g.setColour(col.withAlpha(0.26f));
                g.fillEllipse(x - 15.0f, y - 15.0f, 30.0f, 30.0f);
                g.setColour(juce::Colours::white);
                g.fillEllipse(x - r - 2.0f, y - r - 2.0f, (r + 2.0f) * 2.0f, (r + 2.0f) * 2.0f);
            }
            g.setColour(col);
            g.fillEllipse(x - r, y - r, r * 2.0f, r * 2.0f);
        }
    }

    void drawOutputMeter(juce::Graphics& g, juce::Rectangle<float> area)
    {
        g.setColour(peakHoldDb > 0.0f ? juce::Colour(0xffef4444) : juce::Colour(0xfff97316));
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText((peakHoldDb >= 0.0f ? "+" : "") + juce::String(peakHoldDb, 1),
                   static_cast<int>(area.getX() - 4), static_cast<int>(area.getY() - 2), 38, 14, juce::Justification::centred);

        auto bars = area.withTrimmedTop(16.0f);
        const float bw = 5.5f;
        const float xL = bars.getCentreX() - bw - 1.5f, xR = bars.getCentreX() + 1.5f;

        auto drawBar = [&](float x, float amp)
        {
            g.setColour(juce::Colour(0xff0b0a0f));
            g.fillRoundedRectangle(x, bars.getY(), bw, bars.getHeight(), 2.0f);
            const float db = juce::Decibels::gainToDecibels(std::max(1e-4f, amp));
            const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
            const float h = norm * bars.getHeight();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff22c55e), x, bars.getBottom(),
                                                   juce::Colour(0xffef4444), x, bars.getY(), false));
            g.fillRoundedRectangle(x, bars.getBottom() - h, bw, h, 2.0f);
        };
        drawBar(xL, meterL);
        drawBar(xR, meterR);
    }

    void drawPianoStrip(juce::Graphics& g, juce::Rectangle<float> strip)
    {
        g.setColour(juce::Colour(0xff1e1d26));
        g.fillRect(strip);
        for (int m = 16; m <= 135; ++m)
        {
            const float f1 = static_cast<float>(440.0 * std::pow(2.0, (m - 69.5) / 12.0));
            const float f2 = static_cast<float>(440.0 * std::pow(2.0, (m - 68.5) / 12.0));
            const float x1 = freqToX(f1), x2 = freqToX(f2);
            const int note = m % 12;
            const bool isBlack = (note == 1 || note == 3 || note == 6 || note == 8 || note == 10);
            g.setColour(isBlack ? juce::Colour(0xff121118) : juce::Colour(0xffcbd5e1).withAlpha(0.75f));
            g.fillRect(x1, strip.getY(), std::max(1.5f, x2 - x1 - 0.5f), isBlack ? strip.getHeight() * 0.62f : strip.getHeight());
        }
    }

    // --- A/B Snapshot & Presets ---
    struct BandSnap { bool en; float f, g, q; int t, sl, pl; };
    using EqSnapshot = std::array<BandSnap, NumBands>;

    void captureSnapshot(EqSnapshot& dst)
    {
        for (int i = 0; i < NumBands; ++i)
        {
            const juce::String idx(i);
            dst[i] = { apvts.getRawParameterValue("eq_en" + idx)->load() > 0.5f,
                       apvts.getRawParameterValue("eq_f" + idx)->load(),
                       apvts.getRawParameterValue("eq_g" + idx)->load(),
                       apvts.getRawParameterValue("eq_q" + idx)->load(),
                       static_cast<int>(apvts.getRawParameterValue("eq_t" + idx)->load()),
                       static_cast<int>(apvts.getRawParameterValue("eq_sl" + idx)->load()),
                       static_cast<int>(apvts.getRawParameterValue("eq_pl" + idx)->load()) };
        }
    }

    void applySnapshot(const EqSnapshot& src)
    {
        for (int i = 0; i < NumBands; ++i)
        {
            setBandParam(i, "eq_en", src[i].en ? 1.0f : 0.0f);
            setBandParam(i, "eq_f", src[i].f); setBandParam(i, "eq_g", src[i].g); setBandParam(i, "eq_q", src[i].q);
            setBandParam(i, "eq_t", static_cast<float>(src[i].t));
            setBandParam(i, "eq_sl", static_cast<float>(src[i].sl));
            setBandParam(i, "eq_pl", static_cast<float>(src[i].pl));
        }
        selectFirstActiveBand();
    }

    void toggleAB()
    {
        if (onSlotA) { captureSnapshot(slotA); applySnapshot(slotB); }
        else         { captureSnapshot(slotB); applySnapshot(slotA); }
        onSlotA = !onSlotA;
        abBtn.setButtonText(onSlotA ? "A/b" : "a/B");
    }

    void copyAB()
    {
        if (onSlotA) captureSnapshot(slotB); else captureSnapshot(slotA);
    }

    void loadEqPreset(int idx)
    {
        presetIdx = idx;
        for (int i = 0; i < NumBands; ++i) { setBandParam(i, "eq_en", 0.0f); setBandParam(i, "eq_g", 0.0f); setBandParam(i, "eq_q", 1.0f); setBandParam(i, "eq_t", 0.0f); setBandParam(i, "eq_sl", 0.0f); setBandParam(i, "eq_pl", 0.0f); }
        if (idx == 0) { setBandParam(0, "eq_en", 1.0f); setBandParam(0, "eq_f", 160.0f); setBandParam(0, "eq_g", 4.5f); }
        else if (idx == 1) { setBandParam(0, "eq_en", 1.0f); setBandParam(0, "eq_f", 95.0f); setBandParam(0, "eq_t", 2.0f); setBandParam(0, "eq_sl", 1.0f); setBandParam(1, "eq_en", 1.0f); setBandParam(1, "eq_f", 8500.0f); setBandParam(1, "eq_g", 4.2f); setBandParam(1, "eq_t", 3.0f); }
        else if (idx == 2) { setBandParam(0, "eq_en", 1.0f); setBandParam(0, "eq_f", 32.0f); setBandParam(0, "eq_t", 2.0f); setBandParam(0, "eq_sl", 1.0f); setBandParam(1, "eq_en", 1.0f); setBandParam(1, "eq_f", 58.0f); setBandParam(1, "eq_g", 5.0f); setBandParam(2, "eq_en", 1.0f); setBandParam(2, "eq_f", 260.0f); setBandParam(2, "eq_g", -3.5f); }
        else if (idx == 3) { setBandParam(0, "eq_en", 1.0f); setBandParam(0, "eq_f", 380.0f); setBandParam(0, "eq_t", 2.0f); setBandParam(0, "eq_sl", 1.0f); setBandParam(1, "eq_en", 1.0f); setBandParam(1, "eq_f", 2800.0f); setBandParam(1, "eq_t", 4.0f); setBandParam(1, "eq_sl", 1.0f); }
        else if (idx == 4) { setBandParam(0, "eq_en", 1.0f); setBandParam(0, "eq_f", 75.0f); setBandParam(0, "eq_g", 2.5f); setBandParam(0, "eq_t", 1.0f); setBandParam(1, "eq_en", 1.0f); setBandParam(1, "eq_f", 10000.0f); setBandParam(1, "eq_g", 3.0f); setBandParam(1, "eq_t", 3.0f); }
        else if (idx == 5) { setBandParam(0, "eq_en", 1.0f); setBandParam(0, "eq_f", 3200.0f); setBandParam(0, "eq_g", -4.5f); setBandParam(0, "eq_q", 4.5f); setBandParam(1, "eq_en", 1.0f); setBandParam(1, "eq_f", 6800.0f); setBandParam(1, "eq_g", -3.5f); setBandParam(1, "eq_q", 5.0f); }
        selectFirstActiveBand();
    }

    TrapQ4LookAndFeel lnf;
    juce::AudioProcessorValueTreeState& apvts;
    std::function<void(float*, float*)> fetchFFT;
    std::function<std::pair<float, float>()> fetchPeaks;
    std::function<double()> fetchSR;
    std::function<void()> exitToHome;

    FloatingBandHUD hud;
    juce::TextButton abBtn, copyBtn, prevPresetBtn, nextPresetBtn, rangeBtn, homeBtn, pianoBtn, analyzerBtn, eqBypassBtn;
    juce::Rectangle<float> graphRect;

    std::array<TrapEqBandDSP, NumBands> uiBands;
    std::array<float, TrapFFT1024::N / 2> smoothedPre, smoothedPost;
    EqSnapshot slotA {}, slotB {};
    bool onSlotA = true, showPiano = false;
    int selectedBand = 0, draggingBand = -1, rangeIdx = 1, presetIdx = 0, analyzerMode = 0;
    float displayRangeDb = 12.0f, meterL = 0.0f, meterR = 0.0f, peakHoldDb = -60.0f;
};
