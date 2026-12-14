#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

// ==============================================================================
// Ultra-Fast Precomputed 1024-Point Radix-2 FFT (Zero Per-Frame Trig Overhead)
// ==============================================================================
struct TrapFFT1024
{
    static constexpr int N = 1024;

    struct Tables
    {
        std::array<float, N> hann {};
        std::array<int, N> bitRev {};
        std::array<std::complex<float>, N / 2> twiddles {};

        Tables()
        {
            const float twoPi = 2.0f * juce::MathConstants<float>::pi;
            for (int i = 0; i < N; ++i)
                hann[i] = 0.5f * (1.0f - std::cos(twoPi * static_cast<float>(i) / static_cast<float>(N - 1)));

            for (int i = 0; i < N; ++i)
            {
                int rev = 0, x = i;
                for (int b = 0; b < 10; ++b) { rev = (rev << 1) | (x & 1); x >>= 1; }
                bitRev[i] = rev;
            }
            for (int i = 0; i < N / 2; ++i)
            {
                const float ang = -twoPi * static_cast<float>(i) / static_cast<float>(N);
                twiddles[i] = { std::cos(ang), std::sin(ang) };
            }
        }
    };

    static const Tables& getTables()
    {
        static const Tables t;
        return t;
    }

    static void computeMagnitudes(const float* timeDomain, float* outMagDb, double sampleRate, bool tilt = true)
    {
        const auto& tbl = getTables();
        std::array<std::complex<float>, N> data;

        for (int i = 0; i < N; ++i)
            data[tbl.bitRev[i]] = { timeDomain[i] * tbl.hann[i], 0.0f };

        for (int len = 2; len <= N; len <<= 1)
        {
            const int half = len >> 1;
            const int step = N / len;
            for (int i = 0; i < N; i += len)
            {
                for (int j = 0; j < half; ++j)
                {
                    const auto u = data[i + j];
                    const auto v = data[i + j + half] * tbl.twiddles[j * step];
                    data[i + j]        = u + v;
                    data[i + j + half] = u - v;
                }
            }
        }

        const float sr = static_cast<float>((sampleRate > 0.0) ? sampleRate : 44100.0);
        const float invScale = 1.0f / (static_cast<float>(N) * 0.25f);
        const float binHz = sr / static_cast<float>(N);

        for (int i = 0; i < N / 2; ++i)
        {
            const float re = data[i].real(), im = data[i].imag();
            const float magSq = re * re + im * im;
            float db = 10.0f * std::log10(std::max(1e-12f, magSq * invScale * invScale));
            if (tilt && i > 0)
                db += 4.5f * std::log2(std::max(20.0f, static_cast<float>(i) * binHz) * 0.001f);
            outMagDb[i] = juce::jlimit(-100.0f, 6.0f, db);
        }
    }
};

// ==============================================================================
// Pure C++ Biquad Filter (7 Shapes + Fast Precomputed Cos/Cos2 Magnitude Eval)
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
        const double invA0 = 1.0 / a0;
        b0 *= invA0; b1 *= invA0; b2 *= invA0; a1 *= invA0; a2 *= invA0;
    }

    inline float process(int ch, float in)
    {
        const double x = static_cast<double>(in), y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch]; z2[ch] = b2 * x - a2 * y;
        return static_cast<float>(y);
    }

    inline double getMagnitudeDbFast(double cosW, double cos2W) const
    {
        const double num = b0 * b0 + b1 * b1 + b2 * b2 + 2.0 * (b0 * b1 + b1 * b2) * cosW + 2.0 * b0 * b2 * cos2W;
        const double den = 1.0 + a1 * a1 + a2 * a2 + 2.0 * (a1 + a1 * a2) * cosW + 2.0 * a2 * cos2W;
        return 10.0 * std::log10(std::max(1e-12, num / std::max(1e-12, den)));
    }

    double getMagnitudeDb(double freq, double sr) const
    {
        if (sr <= 0.0) return 0.0;
        const double w = 2.0 * juce::MathConstants<double>::pi * freq / sr;
        return getMagnitudeDbFast(std::cos(w), std::cos(2.0 * w));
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

    inline double getMagDbFast(double cosW, double cos2W) const
    {
        if (!active) return 0.0;
        return s1.getMagnitudeDbFast(cosW, cos2W) + (use24 ? s2.getMagnitudeDbFast(cosW, cos2W) : 0.0);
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

        const float ringR = r - 1.5f;
        juce::Path bg; bg.addCentredArc(cx, cy, ringR, ringR, 0.0f, startAngle, endAngle, true);
        g.setColour(juce::Colours::white.withAlpha(0.12f));
        g.strokePath(bg, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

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
        g.strokePath(arc, juce::PathStrokeType(5.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(accent);
        g.strokePath(arc, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float bodyR = r - 4.5f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff272631), cx, cy - bodyR,
                                               juce::Colour(0xff131318), cx, cy + bodyR, false));
        g.fillEllipse(cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.11f));
        g.drawEllipse(cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.0f);

        juce::Path tick;
        tick.addRoundedRectangle(-1.2f, -bodyR + 3.0f, 2.4f, bodyR * 0.36f, 1.2f);
        tick.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
        g.setColour(juce::Colours::white.withAlpha(0.94f));
        g.fillPath(tick);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& btn, const juce::Colour& bg, bool hover, bool down) override
    {
        auto r = btn.getLocalBounds().toFloat().reduced(0.5f);
        auto c = down ? bg.brighter(0.16f) : (hover ? bg.brighter(0.08f) : bg);
        g.setColour(c);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(juce::Colours::white.withAlpha(0.11f));
        g.drawRoundedRectangle(r, 6.0f, 0.8f);
    }
};

// ==============================================================================
// Trap·Q⁴ — Smooth 60fps Animated FabFilter Pro-Q 4 Replica
// ==============================================================================
class TrapQ4Component : public juce::Component
{
public:
    static constexpr int NumBands = 8;
    static constexpr int CurvePts = 160;
    static constexpr int SpecPts  = 112;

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
        setBufferedToImage(false);

        smoothedPre.fill(-100.0f);
        smoothedPost.fill(-100.0f);
        peakHoldPost.fill(-100.0f);
        animNodeRadius.fill(6.0f);
        animNodeGlow.fill(0.0f);

        rebuildCurveLUT(44100.0);

        auto styleTopBtn = [this](juce::TextButton& b, const juce::String& t)
        {
            b.setButtonText(t);
            b.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
            b.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcbd5e1));
            addAndMakeVisible(b);
        };

        styleTopBtn(abBtn, "A/b");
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
            static constexpr float ranges[3] = { 6.0f, 12.0f, 30.0f };
            targetRangeDb = ranges[rangeIdx];
            rangeBtn.setButtonText(juce::String(static_cast<int>(targetRangeDb)) + " dB");
        };

        styleTopBtn(homeBtn, "Phone Home");
        homeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff27252e));
        homeBtn.onClick = [this] { if (exitToHome) exitToHome(); };

        styleTopBtn(sketchBtn, "Sketch");
        sketchBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff231e30));
        sketchBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffc084fc));
        sketchBtn.onClick = [this]
        {
            sketchMode = !sketchMode;
            sketchPoints.clear();
            sketchBtn.setColour(juce::TextButton::buttonColourId,
                                sketchMode ? juce::Colour(0xff7e22ce) : juce::Colour(0xff231e30));
            repaint();
        };

        styleTopBtn(pianoBtn, "Keys");
        pianoBtn.onClick = [this] { showPiano = !showPiano; resized(); repaint(); };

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

        styleTopBtn(analyzerBtn, "Analyzer: Pre+Post");
        analyzerBtn.onClick = [this]
        {
            analyzerMode = (analyzerMode + 1) % 4;
            static const char* labels[4] = { "Analyzer: Pre+Post", "Analyzer: Post", "Analyzer: Pre", "Analyzer: Off" };
            analyzerBtn.setButtonText(labels[analyzerMode]);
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

    static juce::String freqToNoteName(float freq)
    {
        if (freq < 16.0f) return {};
        const int midi = juce::jlimit(0, 127, static_cast<int>(std::round(69.0 + 12.0 * std::log2(freq / 440.0))));
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String(names[midi % 12]) + juce::String((midi / 12) - 1);
    }

    void tick()
    {
        animPhase += 0.06f;

        // 1. Rebuild trig LUT only if sample rate changed
        const double sr = fetchSR ? fetchSR() : 44100.0;
        if (std::abs(sr - cachedSr) > 1.0)
            rebuildCurveLUT(sr);

        // 2. Smoothly morph display range (6 / 12 / 30 dB)
        displayRangeDb += (targetRangeDb - displayRangeDb) * 0.22f;

        // 3. Smoothly glide floating HUD horizontally toward selected band (spring physics)
        if (graphRect.getWidth() > 50.0f && hud.isVisible())
        {
            const float bandX = freqToX(apvts.getRawParameterValue("eq_f" + juce::String(selectedBand))->load());
            const float halfHud = hud.getWidth() * 0.5f;
            const float targetHudX = juce::jlimit(graphRect.getX() + 8.0f,
                                                  graphRect.getRight() - hud.getWidth() - 18.0f,
                                                  bandX - halfHud);
            hudAnimX += (targetHudX - hudAnimX) * 0.22f;
            const int hudY = getHeight() - (showPiano ? 170 : 148);
            hud.setTopLeftPosition(static_cast<int>(std::round(hudAnimX)), hudY);
        }

        // 4. Animate node hover/selection radii & hover preview opacity
        for (int i = 0; i < NumBands; ++i)
        {
            const bool isSel = (i == selectedBand);
            const bool isHov = (i == hoveredBand);
            const float targetR = (draggingBand == i) ? 9.5f : (isSel ? 8.0f : (isHov ? 7.8f : 5.8f));
            const float targetG = (isSel || isHov) ? 1.0f : 0.0f;
            animNodeRadius[i] += (targetR - animNodeRadius[i]) * 0.28f;
            animNodeGlow[i]   += (targetG - animNodeGlow[i]) * 0.24f;
        }
        const float targetPrevAlpha = (hoverInsideGraph && hoveredBand < 0 && draggingBand < 0 && !sketchMode) ? 1.0f : 0.0f;
        hoverPreviewAlpha += (targetPrevAlpha - hoverPreviewAlpha) * 0.22f;

        // 5. Fast Precomputed Pre+Post FFT (runs every other 60Hz tick = 30Hz FFT, 60Hz silky smoothing!)
        if (fetchFFT && analyzerMode != 3)
        {
            if ((fftTickDiv++ & 1) == 0)
            {
                float preBuf[TrapFFT1024::N], postBuf[TrapFFT1024::N];
                fetchFFT(preBuf, postBuf);
                TrapFFT1024::computeMagnitudes(preBuf, latestPreDb.data(), sr, true);
                TrapFFT1024::computeMagnitudes(postBuf, latestPostDb.data(), sr, true);
            }

            // Silky 60fps exponential ballistics + floating peak-hold trace
            for (int i = 0; i < TrapFFT1024::N / 2; ++i)
            {
                const float preT = latestPreDb[i], postT = latestPostDb[i];
                smoothedPre[i]  += (preT  - smoothedPre[i])  * (preT  > smoothedPre[i]  ? 0.42f : 0.11f);
                smoothedPost[i] += (postT - smoothedPost[i]) * (postT > smoothedPost[i] ? 0.46f : 0.12f);

                if (smoothedPost[i] > peakHoldPost[i])
                    peakHoldPost[i] = smoothedPost[i];
                else
                    peakHoldPost[i] = std::max(-100.0f, peakHoldPost[i] - 0.14f);
            }
        }

        // 6. Smooth Stereo Output Meter Ballistics
        if (fetchPeaks)
        {
            auto [pL, pR] = fetchPeaks();
            meterL = (pL > meterL) ? (meterL * 0.35f + pL * 0.65f) : (meterL * 0.88f);
            meterR = (pR > meterR) ? (meterR * 0.35f + pR * 0.65f) : (meterR * 0.88f);
            const float peakDb = juce::Decibels::gainToDecibels(std::max(1e-4f, std::max(pL, pR)));
            if (peakDb > peakHoldDb) peakHoldDb = peakDb;
            else peakHoldDb = std::max(-60.0f, peakHoldDb - 0.12f);
        }

        hud.syncLabelsOnly();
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

        sketchBtn.setBounds(10, h - 54, 52, 22);
        pianoBtn.setBounds(10, h - 24, 46, 20);
        eqBypassBtn.setBounds(64, h - 24, 66, 20);
        analyzerBtn.setBounds(w - 255, h - 24, 134, 20);

        const int hudW = 396, hudH = 124;
        const int hudY = h - (showPiano ? 170 : 148);
        if (hudAnimX <= 1.0f)
            hudAnimX = static_cast<float>((w - 50) / 2 - hudW / 2);
        hud.setBounds(static_cast<int>(hudAnimX), hudY, hudW, hudH);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        const float topH = 38.0f, botH = 28.0f, meterW = 46.0f;
        const float pianoH = showPiano ? 24.0f : 0.0f;
        graphRect = juce::Rectangle<float>(8.0f, topH + 2.0f, b.getWidth() - meterW - 14.0f, b.getHeight() - topH - botH - pianoH - 6.0f);

        // Obsidian Background
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff19181f), 0.0f, 0.0f,
                                               juce::Colour(0xff100f15), 0.0f, b.getHeight(), false));
        g.fillRect(b);

        // 1. Top Header Wing
        g.setColour(juce::Colour(0xff131217));
        g.fillRect(0.0f, 0.0f, b.getWidth(), topH);

        juce::Path wing;
        wing.startNewSubPath(0.0f, 0.0f);
        wing.lineTo(315.0f, 0.0f);
        wing.cubicTo(295.0f, 36.0f, 275.0f, 38.0f, 240.0f, 38.0f);
        wing.lineTo(0.0f, 38.0f);
        wing.closeSubPath();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff252330), 0.0f, 0.0f,
                                               juce::Colour(0xff17161d), 0.0f, 38.0f, false));
        g.fillPath(wing);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.strokePath(wing, juce::PathStrokeType(1.0f));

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

        static const char* presetNames[6] = { "Default Setting", "Vocal Air", "808 Clean Sub", "Phone Box", "Master Smile", "Harshness Cut" };
        g.setColour(juce::Colours::white.withAlpha(0.84f));
        g.setFont(juce::FontOptions(12.5f));
        g.drawText(presetNames[presetIdx], 472, 8, 178, 22, juce::Justification::centred);

        // 2. Grid
        drawGrid(g);

        // 3. Smooth Quadratic-Spline Pre+Post FFT + Floating Peak Hold
        drawSmoothAnalyzer(g);

        // 4. Fast LUT-Evaluated EQ Curves, Hover Ghost Curve, Sketch Stroke, Nodes & Tooltip
        updateUiDspSnapshot();
        drawEqCurvesAndNodes(g);

        // 5. Right-Side Stereo Output Meter
        drawOutputMeter(g, juce::Rectangle<float>(b.getRight() - meterW + 4.0f, topH + 8.0f, meterW - 10.0f, graphRect.getHeight() - 8.0f));

        // 6. Optional Piano Keyboard Strip
        if (showPiano)
            drawPianoStrip(g, juce::Rectangle<float>(graphRect.getX(), graphRect.getBottom() + 2.0f, graphRect.getWidth(), pianoH - 2.0f));

        // 7. Bottom Status Bar
        g.setColour(juce::Colour(0xff121116));
        g.fillRect(0.0f, b.getBottom() - botH, b.getWidth(), botH);
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawHorizontalLine(static_cast<int>(b.getBottom() - botH), 0.0f, b.getWidth());

        g.setColour(juce::Colours::white.withAlpha(0.68f));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(sketchMode ? "EQ Sketch Active (Draw!)" : "Zero Latency", 150, static_cast<int>(b.getBottom() - 24), 160, 20, juce::Justification::left);

        auto pill = juce::Rectangle<float>(b.getCentreX() - 74.0f, b.getBottom() - 24.0f, 148.0f, 20.0f);
        g.setColour(juce::Colour(0xff1e1d24)); g.fillRoundedRectangle(pill, 8.0f);
        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.drawText("TrapPhone · Insert 1", pill.toNearestInt(), juce::Justification::centred);

        const float outDb = apvts.getRawParameterValue("eq_out")->load();
        g.drawText("100%   " + juce::String(outDb, 1) + " dB", static_cast<int>(b.getRight() - 115), static_cast<int>(b.getBottom() - 24), 108, 20, juce::Justification::right);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        hoverPos = e.position;
        hoverInsideGraph = graphRect.contains(e.position);
        hoveredBand = hoverInsideGraph ? findBandNodeAt(e.position) : -1;
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hoverInsideGraph = false;
        hoveredBand = -1;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (showPiano && e.position.y >= graphRect.getBottom() && e.position.y <= graphRect.getBottom() + 26.0f)
        {
            const float freq = xToFreq(e.position.x);
            const int midi = static_cast<int>(std::round(69.0 + 12.0 * std::log2(freq / 440.0)));
            setBandParam(selectedBand, "eq_f", static_cast<float>(440.0 * std::pow(2.0, (midi - 69) / 12.0)));
            return;
        }

        if (!graphRect.contains(e.position)) return;

        if (sketchMode)
        {
            sketchPoints.clear();
            sketchPoints.push_back(e.position);
            return;
        }

        const int hit = findBandNodeAt(e.position);
        if (hit >= 0)
        {
            if (e.mods.isRightButtonDown())
            {
                setBandParam(hit, "eq_en", 0.0f);
                selectFirstActiveBand();
                return;
            }
            selectBand(hit);
            draggingBand = hit;
        }
        else if (!e.mods.isRightButtonDown())
        {
            // Pro-Q 4 One-Motion Curve Drag: clicking on the golden line creates & drags a new band!
            const float curveY = dbToY(evaluateTotalDbAtFreq(xToFreq(e.position.x)));
            if (std::abs(e.position.y - curveY) < 22.0f)
            {
                const int slot = findFreeOrSelectedBand();
                setBandParam(slot, "eq_en", 1.0f);
                setBandParam(slot, "eq_f", xToFreq(e.position.x));
                setBandParam(slot, "eq_g", yToDb(e.position.y));
                selectBand(slot);
                draggingBand = slot;
            }
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (!graphRect.contains(e.position) || sketchMode) return;
        int target = findBandNodeAt(e.position);
        if (target < 0) target = findFreeOrSelectedBand();
        setBandParam(target, "eq_en", 1.0f);
        setBandParam(target, "eq_f", xToFreq(e.position.x));
        setBandParam(target, "eq_g", yToDb(e.position.y));
        selectBand(target);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        hoverPos = e.position;
        if (sketchMode)
        {
            if (graphRect.contains(e.position)) sketchPoints.push_back(e.position);
            return;
        }
        if (draggingBand < 0) return;
        setBandParam(draggingBand, "eq_f", xToFreq(e.position.x));
        setBandParam(draggingBand, "eq_g", yToDb(e.position.y));
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (sketchMode && sketchPoints.size() >= 6)
        {
            fitBandsToSketch();
            sketchPoints.clear();
            sketchMode = false;
            sketchBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff231e30));
        }
        draggingBand = -1;
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (!graphRect.contains(e.position)) return;
        const int hit = findBandNodeAt(e.position);
        const int target = (hit >= 0) ? hit : selectedBand;
        const float curQ = apvts.getRawParameterValue("eq_q" + juce::String(target))->load();
        const float factor = (wheel.deltaY > 0.0f) ? 1.14f : (1.0f / 1.14f);
        setBandParam(target, "eq_q", juce::jlimit(0.1f, 18.0f, curQ * factor));
    }

    void selectBand(int b)
    {
        selectedBand = juce::jlimit(0, NumBands - 1, b);
        hud.bindToBand(selectedBand);
        hud.setVisible(apvts.getRawParameterValue("eq_en" + juce::String(selectedBand))->load() > 0.5f);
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
    // Floating Curved HUD Panel (Glides Smoothly Under Active Band)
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
            };

            setupPill(slopeBtn, "12 dB/oct");
            slopeBtn.onClick = [this]
            {
                const int cur = static_cast<int>(owner.apvts.getRawParameterValue("eq_sl" + juce::String(bandIdx))->load());
                owner.setBandParam(bandIdx, "eq_sl", static_cast<float>((cur + 1) % 2));
            };

            setupPill(placeBtn, "Stereo");
            placeBtn.onClick = [this]
            {
                const int cur = static_cast<int>(owner.apvts.getRawParameterValue("eq_pl" + juce::String(bandIdx))->load());
                owner.setBandParam(bandIdx, "eq_pl", static_cast<float>((cur + 1) % 5));
            };

            setupPill(prevBandBtn, "<");
            prevBandBtn.onClick = [this] { int n = (bandIdx + NumBands - 1) % NumBands; owner.setBandParam(n, "eq_en", 1.0f); owner.selectBand(n); };

            setupPill(nextBandBtn, ">");
            nextBandBtn.onClick = [this] { int n = (bandIdx + 1) % NumBands; owner.setBandParam(n, "eq_en", 1.0f); owner.selectBand(n); };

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
            syncLabelsOnly();
        }

        void syncLabelsOnly()
        {
            static const char* shapes[7] = { "Bell", "Low Shelf", "Low Cut", "High Shelf", "High Cut", "Notch", "Band Pass" };
            static const char* slopes[2] = { "12 dB/oct", "24 dB/oct" };
            static const char* places[5] = { "Stereo", "Left", "Right", "Mid", "Side" };

            const juce::String idx(bandIdx);
            const juce::String sTxt = shapes[juce::jlimit(0, 6, static_cast<int>(owner.apvts.getRawParameterValue("eq_t" + idx)->load()))];
            const juce::String lTxt = slopes[juce::jlimit(0, 1, static_cast<int>(owner.apvts.getRawParameterValue("eq_sl" + idx)->load()))];
            const juce::String pTxt = places[juce::jlimit(0, 4, static_cast<int>(owner.apvts.getRawParameterValue("eq_pl" + idx)->load()))];
            if (shapeBtn.getButtonText() != sTxt) shapeBtn.setButtonText(sTxt);
            if (slopeBtn.getButtonText() != lTxt) slopeBtn.setButtonText(lTxt);
            if (placeBtn.getButtonText() != pTxt) placeBtn.setButtonText(pTxt);
        }

        void resized() override
        {
            powerBtn.setBounds(10, 28, 22, 20);
            shapeBtn.setBounds(10, 54, 76, 24);
            slopeBtn.setBounds(10, 84, 76, 20);

            freqKnob.setBounds(96, 42, 54, 54);
            gainKnob.setBounds(160, 26, 76, 76);
            qKnob.setBounds(246, 42, 54, 54);

            prevBandBtn.setBounds(312, 28, 18, 18);
            nextBandBtn.setBounds(350, 28, 18, 18);
            deleteBtn.setBounds(370, 28, 18, 18);
            placeBtn.setBounds(312, 54, 74, 24);
            invertBtn.setBounds(322, 84, 54, 20);
        }

        void paint(juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            const float cx = b.getCentreX();
            const auto col = TrapQ4Component::getBandColour(bandIdx);

            juce::Path hudPath;
            hudPath.startNewSubPath(14.0f, 22.0f);
            hudPath.lineTo(cx - 88.0f, 22.0f);
            hudPath.cubicTo(cx - 42.0f, 22.0f, cx - 36.0f, 3.0f, cx, 3.0f);
            hudPath.cubicTo(cx + 36.0f, 3.0f, cx + 42.0f, 22.0f, cx + 88.0f, 22.0f);
            hudPath.lineTo(b.getRight() - 14.0f, 22.0f);
            hudPath.quadraticTo(b.getRight(), 22.0f, b.getRight(), 36.0f);
            hudPath.lineTo(b.getRight(), b.getBottom() - 14.0f);
            hudPath.quadraticTo(b.getRight(), b.getBottom(), b.getRight() - 14.0f, b.getBottom());
            hudPath.lineTo(14.0f, b.getBottom());
            hudPath.quadraticTo(0.0f, b.getBottom(), 0.0f, b.getBottom() - 14.0f);
            hudPath.lineTo(0.0f, 36.0f);
            hudPath.quadraticTo(0.0f, 22.0f, 14.0f, 22.0f);
            hudPath.closeSubPath();

            g.setGradientFill(juce::ColourGradient(juce::Colour(0xe8242230), cx, 3.0f,
                                                   juce::Colour(0xf215141c), cx, b.getBottom(), false));
            g.fillPath(hudPath);
            g.setGradientFill(juce::ColourGradient(col.withAlpha(0.24f), cx, 6.0f,
                                                   juce::Colours::transparentBlack, cx, 68.0f, true));
            g.fillPath(hudPath);
            g.setColour(juce::Colours::white.withAlpha(0.15f));
            g.strokePath(hudPath, juce::PathStrokeType(1.1f));

            const juce::String idx(bandIdx);
            const float fVal = owner.apvts.getRawParameterValue("eq_f" + idx)->load();
            const float gVal = owner.apvts.getRawParameterValue("eq_g" + idx)->load();
            const float qVal = owner.apvts.getRawParameterValue("eq_q" + idx)->load();

            g.setColour(juce::Colours::white.withAlpha(0.78f));
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText(juce::String(gVal, 1) + " dB", static_cast<int>(cx - 35), 10, 70, 14, juce::Justification::centred);
            g.drawText(juce::String(bandIdx + 1), 330, 28, 20, 18, juce::Justification::centred);
            g.drawText(juce::String(qVal, 2), 246, 28, 54, 14, juce::Justification::centred);

            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.setColour(juce::Colours::white.withAlpha(0.66f));
            g.drawText(fVal >= 1000.0f ? (juce::String(fVal / 1000.0f, 2) + "k") : (juce::String(static_cast<int>(fVal)) + " Hz"),
                       90, 97, 66, 13, juce::Justification::centred);
            g.drawText("GAIN", 160, 103, 76, 13, juce::Justification::centred);
            g.drawText("Q", 246, 97, 54, 13, juce::Justification::centred);
        }

    private:
        TrapQ4Component& owner;
        int bandIdx = 0;
        juce::Slider freqKnob, gainKnob, qKnob;
        juce::TextButton powerBtn, shapeBtn, slopeBtn, placeBtn, prevBandBtn, nextBandBtn, deleteBtn, invertBtn;
        using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
        std::unique_ptr<SliderAtt> freqAtt, gainAtt, qAtt;
    };

    // --- Precomputed LUT for Zero-Lag Curve & Analyzer Rendering ---
    void rebuildCurveLUT(double sr)
    {
        cachedSr = (sr > 0.0) ? sr : 44100.0;
        const double twoPiOverSr = 2.0 * juce::MathConstants<double>::pi / cachedSr;
        for (int i = 0; i <= CurvePts; ++i)
        {
            const double norm = static_cast<double>(i) / CurvePts;
            const double f = 20.0 * std::pow(1000.0, norm);
            const double w = f * twoPiOverSr;
            curveFreqLUT[i] = f;
            curveCosW[i]    = std::cos(w);
            curveCos2W[i]   = std::cos(2.0 * w);
        }
        // Precompute smooth log-spaced FFT bin indices for 112-point spline analyzer
        for (int i = 0; i < SpecPts; ++i)
        {
            const double norm = static_cast<double>(i) / (SpecPts - 1);
            const double f = 20.0 * std::pow(1000.0, norm);
            specBinFloat[i] = static_cast<float>(juce::jlimit(1.0, static_cast<double>(TrapFFT1024::N / 2 - 2),
                                                              f * TrapFFT1024::N / cachedSr));
        }
    }

    float freqToX(float f) const { return graphRect.getX() + (std::log10(juce::jlimit(20.0f, 20000.0f, f) * 0.05f) * 0.3333333f) * graphRect.getWidth(); }
    float xToFreq(float x) const { return 20.0f * std::pow(1000.0f, juce::jlimit(0.0f, 1.0f, (x - graphRect.getX()) / std::max(1.0f, graphRect.getWidth()))); }
    float dbToY(float db) const { return graphRect.getCentreY() - (db / std::max(1.0f, displayRangeDb)) * (graphRect.getHeight() * 0.45f); }
    float yToDb(float y) const { return juce::jlimit(-30.0f, 30.0f, (graphRect.getCentreY() - y) / std::max(1.0f, graphRect.getHeight() * 0.45f) * displayRangeDb); }

    int findFreeOrSelectedBand() const
    {
        for (int i = 0; i < NumBands; ++i)
            if (apvts.getRawParameterValue("eq_en" + juce::String(i))->load() < 0.5f) return i;
        return selectedBand;
    }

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

    float evaluateTotalDbAtFreq(float f) const
    {
        double sum = 0.0;
        for (int b = 0; b < NumBands; ++b) sum += uiBands[b].getMagDb(f, cachedSr);
        return static_cast<float>(juce::jlimit(-36.0, 36.0, sum));
    }

    void fitBandsToSketch()
    {
        // Fit 5 clean Bell bands evenly sampled along the user's drawn sketch!
        const int numFit = 5;
        for (int i = 0; i < NumBands; ++i) setBandParam(i, "eq_en", 0.0f);
        for (int b = 0; b < numFit; ++b)
        {
            const size_t idx = (b * (sketchPoints.size() - 1)) / (numFit - 1);
            const auto pt = sketchPoints[idx];
            setBandParam(b, "eq_en", 1.0f);
            setBandParam(b, "eq_t", 0.0f);
            setBandParam(b, "eq_f", xToFreq(pt.x));
            setBandParam(b, "eq_g", juce::jlimit(-18.0f, 18.0f, yToDb(pt.y)));
            setBandParam(b, "eq_q", 1.2f);
        }
        selectBand(2);
    }

    void drawGrid(juce::Graphics& g)
    {
        static constexpr float majorFreqs[10] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        static const char* freqLabels[10]     = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };

        g.setFont(juce::FontOptions(10.5f));
        for (int i = 0; i < 10; ++i)
        {
            const float x = freqToX(majorFreqs[i]);
            g.setColour(juce::Colours::white.withAlpha(0.06f));
            g.drawVerticalLine(static_cast<int>(x), graphRect.getY(), graphRect.getBottom());
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.drawText(freqLabels[i], static_cast<int>(x - 18), static_cast<int>(graphRect.getBottom() - 16), 36, 14, juce::Justification::centred);
        }

        const float step = (targetRangeDb <= 6.0f) ? 2.0f : (targetRangeDb <= 12.0f ? 3.0f : 6.0f);
        for (float db = -targetRangeDb; db <= targetRangeDb + 0.1f; db += step)
        {
            const float y = dbToY(db);
            if (y < graphRect.getY() || y > graphRect.getBottom()) continue;
            g.setColour(juce::Colours::white.withAlpha(std::abs(db) < 0.01f ? 0.15f : 0.045f));
            g.drawHorizontalLine(static_cast<int>(y), graphRect.getX(), graphRect.getRight());

            g.setColour(juce::Colour(0xffeab308).withAlpha(0.85f));
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            const juce::String txt = (db > 0.0f ? "+" : "") + juce::String(static_cast<int>(db));
            g.drawText(txt, static_cast<int>(graphRect.getRight() - 62), static_cast<int>(y - 7), 28, 14, juce::Justification::right);
        }

        g.setColour(juce::Colours::white.withAlpha(0.34f));
        g.setFont(juce::FontOptions(9.5f));
        for (int aDb = 0; aDb >= -100; aDb -= 10)
        {
            const float norm = static_cast<float>(aDb + 100) * 0.01f;
            const float y = graphRect.getBottom() - 16.0f - norm * (graphRect.getHeight() - 30.0f);
            g.drawText(juce::String(aDb), static_cast<int>(graphRect.getRight() - 28), static_cast<int>(y - 6), 24, 12, juce::Justification::right);
        }
    }

    void drawSmoothAnalyzer(juce::Graphics& g)
    {
        if (analyzerMode == 3) return;

        auto buildSpline = [&](const std::array<float, TrapFFT1024::N / 2>& data, bool closeFill) -> juce::Path
        {
            juce::Path p;
            float prevX = graphRect.getX(), prevY = graphRect.getBottom();
            for (int i = 0; i < SpecPts; ++i)
            {
                const float bf = specBinFloat[i];
                const int b0 = static_cast<int>(bf);
                const float frac = bf - static_cast<float>(b0);
                // Sample smoothly across neighboring bins for silky Pro-Q 4 shape
                const float db = data[b0] * (1.0f - frac) + data[b0 + 1] * frac;
                const float normX = static_cast<float>(i) / static_cast<float>(SpecPts - 1);
                const float x = graphRect.getX() + normX * graphRect.getWidth();
                const float normY = juce::jlimit(0.0f, 1.0f, (db + 100.0f) * 0.01f);
                const float y = graphRect.getBottom() - 16.0f - normY * (graphRect.getHeight() - 30.0f);

                if (i == 0)
                {
                    if (closeFill) { p.startNewSubPath(x, graphRect.getBottom()); p.lineTo(x, y); }
                    else p.startNewSubPath(x, y);
                }
                else
                {
                    const float midX = 0.5f * (prevX + x), midY = 0.5f * (prevY + y);
                    p.quadraticTo(prevX, prevY, midX, midY);
                }
                prevX = x; prevY = y;
            }
            p.lineTo(prevX, prevY);
            if (closeFill) { p.lineTo(graphRect.getRight(), graphRect.getBottom()); p.closeSubPath(); }
            return p;
        };

        if (analyzerMode == 0 || analyzerMode == 2)
        {
            auto prePath = buildSpline(smoothedPre, true);
            g.setColour(juce::Colour(0xff94a3b8).withAlpha(0.08f)); g.fillPath(prePath);
            g.setColour(juce::Colour(0xff94a3b8).withAlpha(0.24f)); g.strokePath(prePath, juce::PathStrokeType(1.0f));
        }
        if (analyzerMode == 0 || analyzerMode == 1)
        {
            auto postPath = buildSpline(smoothedPost, true);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe2e8f0).withAlpha(0.20f), 0.0f, graphRect.getY() + 40.0f,
                                                   juce::Colour(0xffe2e8f0).withAlpha(0.02f), 0.0f, graphRect.getBottom(), false));
            g.fillPath(postPath);
            g.setColour(juce::Colour(0xfff8fafc).withAlpha(0.45f));
            g.strokePath(postPath, juce::PathStrokeType(1.25f));

            // Translucent floating Peak Hold ghost line (Pro-Q 4 signature)
            auto holdLine = buildSpline(peakHoldPost, false);
            g.setColour(juce::Colour(0xfffacc15).withAlpha(0.20f));
            g.strokePath(holdLine, juce::PathStrokeType(1.0f));
        }
    }

    void updateUiDspSnapshot()
    {
        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;
        for (int b = 0; b < NumBands; ++b)
        {
            const juce::String idx(b);
            uiBands[b].update(eqOn && (apvts.getRawParameterValue("eq_en" + idx)->load() > 0.5f),
                              static_cast<int>(apvts.getRawParameterValue("eq_t" + idx)->load()),
                              static_cast<int>(apvts.getRawParameterValue("eq_sl" + idx)->load()),
                              static_cast<int>(apvts.getRawParameterValue("eq_pl" + idx)->load()),
                              cachedSr,
                              apvts.getRawParameterValue("eq_f" + idx)->load(),
                              apvts.getRawParameterValue("eq_q" + idx)->load(),
                              apvts.getRawParameterValue("eq_g" + idx)->load());
        }
    }

    void drawEqCurvesAndNodes(juce::Graphics& g)
    {
        const float zeroY = dbToY(0.0f);

        // 1. Selected band translucent colored fill + faint individual band curves
        for (int b = 0; b < NumBands; ++b)
        {
            if (!uiBands[b].active) continue;
            const bool sel = (b == selectedBand);
            juce::Path bp;
            for (int i = 0; i <= CurvePts; ++i)
            {
                const float x = graphRect.getX() + (static_cast<float>(i) / CurvePts) * graphRect.getWidth();
                const float y = dbToY(static_cast<float>(juce::jlimit(-36.0, 36.0, uiBands[b].getMagDbFast(curveCosW[i], curveCos2W[i]))));
                if (i == 0) { if (sel) { bp.startNewSubPath(x, zeroY); bp.lineTo(x, y); } else bp.startNewSubPath(x, y); }
                else bp.lineTo(x, y);
            }
            const auto col = getBandColour(b);
            if (sel)
            {
                bp.lineTo(graphRect.getRight(), zeroY);
                bp.closeSubPath();
                g.setGradientFill(juce::ColourGradient(col.withAlpha(0.28f), 0.0f, graphRect.getY(),
                                                       col.withAlpha(0.02f), 0.0f, zeroY, false));
                g.fillPath(bp);
            }
            else
            {
                g.setColour(col.withAlpha(0.26f));
                g.strokePath(bp, juce::PathStrokeType(1.1f));
            }
        }

        // 2. Pro-Q 4 Hover Preview Ghost Dot + Subtle Preview Curve along the line
        if (hoverPreviewAlpha > 0.02f)
        {
            const float hf = xToFreq(hoverPos.x);
            const float hCurveY = dbToY(evaluateTotalDbAtFreq(hf));
            g.setColour(juce::Colour(0xfffacc15).withAlpha(0.25f * hoverPreviewAlpha));
            g.fillEllipse(hoverPos.x - 11.0f, hCurveY - 11.0f, 22.0f, 22.0f);
            g.setColour(juce::Colour(0xfffacc15).withAlpha(0.90f * hoverPreviewAlpha));
            g.fillEllipse(hoverPos.x - 4.0f, hCurveY - 4.0f, 8.0f, 8.0f);
        }

        // 3. Combined Gold EQ Master Curve (Evaluated via fast LUT — zero trig!)
        juce::Path totalCurve;
        for (int i = 0; i <= CurvePts; ++i)
        {
            double sumDb = 0.0;
            for (int b = 0; b < NumBands; ++b)
                if (uiBands[b].active)
                    sumDb += uiBands[b].getMagDbFast(curveCosW[i], curveCos2W[i]);
            const float x = graphRect.getX() + (static_cast<float>(i) / CurvePts) * graphRect.getWidth();
            const float y = dbToY(static_cast<float>(juce::jlimit(-36.0, 36.0, sumDb)));
            if (i == 0) totalCurve.startNewSubPath(x, y); else totalCurve.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.32f));
        g.strokePath(totalCurve, juce::PathStrokeType(5.4f));
        g.setColour(juce::Colour(0xfffacc15));
        g.strokePath(totalCurve, juce::PathStrokeType(2.2f));

        // 4. Freehand EQ Sketch Stroke
        if (sketchMode && sketchPoints.size() > 1)
        {
            juce::Path sk;
            sk.startNewSubPath(sketchPoints[0]);
            for (size_t i = 1; i < sketchPoints.size(); ++i) sk.lineTo(sketchPoints[i]);
            g.setColour(juce::Colour(0xffc084fc));
            g.strokePath(sk, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // 5. Animated Band Nodes + Pro-Q 4 Hover/Drag Tooltip Pill
        for (int i = 0; i < NumBands; ++i)
        {
            const juce::String idx(i);
            if (apvts.getRawParameterValue("eq_en" + idx)->load() < 0.5f) continue;
            const float fVal = apvts.getRawParameterValue("eq_f" + idx)->load();
            const float gVal = apvts.getRawParameterValue("eq_g" + idx)->load();
            const float x = freqToX(fVal), y = dbToY(gVal);
            const auto col = getBandColour(i);
            const float r = animNodeRadius[i];
            const float glow = animNodeGlow[i];

            if (glow > 0.02f)
            {
                const float pulse = 1.0f + 0.12f * std::sin(animPhase * 2.5f);
                g.setColour(col.withAlpha(0.26f * glow));
                g.fillEllipse(x - 15.0f * pulse, y - 15.0f * pulse, 30.0f * pulse, 30.0f * pulse);
                g.setColour(juce::Colours::white.withAlpha(0.95f * glow));
                g.fillEllipse(x - r - 2.0f, y - r - 2.0f, (r + 2.0f) * 2.0f, (r + 2.0f) * 2.0f);
            }
            g.setColour(col);
            g.fillEllipse(x - r, y - r, r * 2.0f, r * 2.0f);

            // Floating Pro-Q 4 Tooltip Pill on Hover or Drag
            if (i == draggingBand || i == hoveredBand)
            {
                const juce::String fStr = (fVal >= 1000.0f) ? (juce::String(fVal * 0.001f, 2) + " kHz")
                                                            : (juce::String(static_cast<int>(fVal)) + " Hz");
                const juce::String tip = fStr + "  |  " + (gVal >= 0.0f ? "+" : "") + juce::String(gVal, 1) + " dB  |  " + freqToNoteName(fVal);
                const float tipW = 148.0f, tipH = 22.0f;
                const float tx = juce::jlimit(graphRect.getX() + 6.0f, graphRect.getRight() - tipW - 6.0f, x - tipW * 0.5f);
                const float ty = (y > graphRect.getY() + 36.0f) ? (y - 34.0f) : (y + 16.0f);
                auto tipBox = juce::Rectangle<float>(tx, ty, tipW, tipH);
                g.setColour(juce::Colour(0xec14131c)); g.fillRoundedRectangle(tipBox, 6.0f);
                g.setColour(col.withAlpha(0.75f)); g.drawRoundedRectangle(tipBox, 6.0f, 1.0f);
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                g.drawText(tip, tipBox.toNearestInt(), juce::Justification::centred);
            }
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

    void copyAB() { if (onSlotA) captureSnapshot(slotB); else captureSnapshot(slotA); }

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
    juce::TextButton abBtn, copyBtn, prevPresetBtn, nextPresetBtn, rangeBtn, homeBtn, sketchBtn, pianoBtn, analyzerBtn, eqBypassBtn;
    juce::Rectangle<float> graphRect;

    // Precomputed LUTs
    double cachedSr = 44100.0;
    std::array<double, CurvePts + 1> curveFreqLUT {}, curveCosW {}, curveCos2W {};
    std::array<float, SpecPts> specBinFloat {};

    std::array<TrapEqBandDSP, NumBands> uiBands;
    std::array<float, TrapFFT1024::N / 2> latestPreDb {}, latestPostDb {}, smoothedPre {}, smoothedPost {}, peakHoldPost {};
    std::array<float, NumBands> animNodeRadius {}, animNodeGlow {};

    EqSnapshot slotA {}, slotB {};
    bool onSlotA = true, showPiano = false, sketchMode = false, hoverInsideGraph = false;
    int selectedBand = 0, hoveredBand = -1, draggingBand = -1, rangeIdx = 1, presetIdx = 0, analyzerMode = 0, fftTickDiv = 0;
    float displayRangeDb = 12.0f, targetRangeDb = 12.0f, hudAnimX = 0.0f;
    float animPhase = 0.0f, hoverPreviewAlpha = 0.0f, meterL = 0.0f, meterR = 0.0f, peakHoldDb = -60.0f;
    juce::Point<float> hoverPos;
    std::vector<juce::Point<float>> sketchPoints;
};
