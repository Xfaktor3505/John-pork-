#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <deque>
#include <vector>

// ==============================================================================
// Synthesized Phone + Arcade SFX Engine
// ==============================================================================
struct PhoneSfxSynth
{
    enum SfxType
    {
        None = 0, Answer = 1, Decline = 2, HangUp = 3, Voicemail = 4,
        FlappyFlap = 5, FlappyScore = 6, FlappyCrash = 7, CheatUnlock = 8,
        DtmfBase = 100
    };

    std::atomic<int> pendingSfx { None };
    std::atomic<bool> ringtoneOn { false };

    int activeSfx = None;
    double sfxTime = 0.0;
    double ph1 = 0.0, ph2 = 0.0;
    double ringPh1 = 0.0, ringPh2 = 0.0, ringCadence = 0.0;
    double dtmfF1 = 697.0, dtmfF2 = 1209.0;
    uint32_t noiseState = 22222u;

    void trigger(int type) { pendingSfx.store(type, std::memory_order_release); }
    void triggerDtmf(int keyIndex0to11) { pendingSfx.store(DtmfBase + juce::jlimit(0, 11, keyIndex0to11), std::memory_order_release); }

    void reset()
    {
        activeSfx = None; sfxTime = 0.0; ph1 = ph2 = 0.0;
        ringPh1 = ringPh2 = ringCadence = 0.0;
    }

    float nextNoise()
    {
        noiseState = noiseState * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<int32_t>(noiseState)) / 2147483648.0f;
    }

    float nextSample(double sr)
    {
        if (sr <= 0.0) return 0.0f;
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;

        const int req = pendingSfx.exchange(None, std::memory_order_acq_rel);
        if (req != None)
        {
            activeSfx = req; sfxTime = 0.0; ph1 = ph2 = 0.0;
            if (req >= DtmfBase && req < DtmfBase + 12)
            {
                const int k = req - DtmfBase;
                static constexpr double rows[4] = { 697.0, 770.0, 852.0, 941.0 };
                static constexpr double cols[3] = { 1209.0, 1336.0, 1477.0 };
                dtmfF1 = rows[k / 3]; dtmfF2 = cols[k % 3];
            }
        }

        float out = 0.0f;

        if (ringtoneOn.load(std::memory_order_relaxed))
        {
            ringCadence += 1.0 / sr;
            if (ringCadence >= 2.8) ringCadence -= 2.8;
            if (ringCadence < 0.95)
            {
                ringPh1 += twoPi * 440.0 / sr; ringPh2 += twoPi * 480.0 / sr;
                const float mod = 0.85f + 0.15f * static_cast<float>(std::sin(twoPi * 20.0 * ringCadence));
                out += 0.11f * mod * static_cast<float>(std::sin(ringPh1) + std::sin(ringPh2));
            }
        }

        if (activeSfx != None)
        {
            sfxTime += 1.0 / sr;

            if (activeSfx == Answer)
            {
                if (sfxTime < 0.26)
                {
                    const double freq = (sfxTime < 0.11) ? 587.33 : 880.0;
                    const double segT = (sfxTime < 0.11) ? sfxTime : (sfxTime - 0.11);
                    ph1 += twoPi * freq / sr;
                    out += 0.22f * static_cast<float>(std::exp(-segT * 18.0) * std::sin(ph1));
                }
                else activeSfx = None;
            }
            else if (activeSfx == Decline)
            {
                if (sfxTime < 0.72)
                {
                    if (std::fmod(sfxTime, 0.24) < 0.14)
                    {
                        ph1 += twoPi * 480.0 / sr; ph2 += twoPi * 620.0 / sr;
                        out += 0.13f * static_cast<float>(std::sin(ph1) + std::sin(ph2));
                    }
                }
                else activeSfx = None;
            }
            else if (activeSfx == HangUp)
            {
                if (sfxTime < 0.36)
                {
                    const double freq = (sfxTime < 0.11) ? 659.25 : (sfxTime < 0.22 ? 493.88 : 369.99);
                    const double segT = std::fmod(sfxTime, 0.11);
                    ph1 += twoPi * freq / sr;
                    out += 0.22f * static_cast<float>(std::exp(-segT * 16.0) * std::sin(ph1));
                }
                else activeSfx = None;
            }
            else if (activeSfx == Voicemail)
            {
                if (sfxTime < 0.42)
                {
                    const float env = (sfxTime < 0.01) ? static_cast<float>(sfxTime / 0.01)
                                    : (sfxTime > 0.38 ? static_cast<float>((0.42 - sfxTime) / 0.04) : 1.0f);
                    ph1 += twoPi * 1000.0 / sr;
                    out += 0.18f * env * static_cast<float>(std::sin(ph1));
                }
                else activeSfx = None;
            }
            else if (activeSfx == CheatUnlock)
            {
                if (sfxTime < 0.44)
                {
                    static constexpr double notes[4] = { 523.25, 659.25, 783.99, 1046.50 };
                    const int idx = juce::jlimit(0, 3, static_cast<int>(sfxTime / 0.11));
                    const double segT = std::fmod(sfxTime, 0.11);
                    ph1 += twoPi * notes[idx] / sr;
                    out += 0.22f * static_cast<float>(std::exp(-segT * 14.0) * std::sin(ph1));
                }
                else activeSfx = None;
            }
            else if (activeSfx == FlappyFlap)
            {
                if (sfxTime < 0.09)
                {
                    ph1 += twoPi * (260.0 + (sfxTime / 0.09) * 420.0) / sr;
                    out += 0.18f * static_cast<float>(std::exp(-sfxTime * 28.0) * std::sin(ph1));
                }
                else activeSfx = None;
            }
            else if (activeSfx == FlappyScore)
            {
                if (sfxTime < 0.22)
                {
                    const double freq = (sfxTime < 0.08) ? 987.77 : 1318.51;
                    const double segT = (sfxTime < 0.08) ? sfxTime : (sfxTime - 0.08);
                    ph1 += twoPi * freq / sr;
                    out += 0.18f * static_cast<float>(std::exp(-segT * 18.0) * std::sin(ph1));
                }
                else activeSfx = None;
            }
            else if (activeSfx == FlappyCrash)
            {
                if (sfxTime < 0.28)
                {
                    ph1 += twoPi * (170.0 * std::exp(-sfxTime * 6.0)) / sr;
                    const float env = static_cast<float>(std::exp(-sfxTime * 11.0));
                    out += 0.24f * env * (0.6f * static_cast<float>(std::sin(ph1)) + 0.4f * nextNoise());
                }
                else activeSfx = None;
            }
            else if (activeSfx >= DtmfBase && activeSfx < DtmfBase + 12)
            {
                if (sfxTime < 0.18)
                {
                    ph1 += twoPi * dtmfF1 / sr; ph2 += twoPi * dtmfF2 / sr;
                    out += 0.14f * static_cast<float>(std::sin(ph1) + std::sin(ph2));
                }
                else activeSfx = None;
            }
        }
        return out;
    }
};

// ==============================================================================
// Ultra Studio Hardware + iOS LookAndFeel
// ==============================================================================
class StudioLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height)).reduced(5.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const float cx = bounds.getCentreX(), cy = bounds.getCentreY();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);

        for (int i = 0; i < 11; ++i)
        {
            const float norm = static_cast<float>(i) / 10.0f;
            const float a = rotaryStartAngle + norm * (rotaryEndAngle - rotaryStartAngle) - juce::MathConstants<float>::halfPi;
            const bool lit = norm <= sliderPos + 0.01f;
            g.setColour(lit ? accent.withAlpha(0.85f) : juce::Colours::white.withAlpha(0.15f));
            g.drawLine(cx + std::cos(a) * (radius - 0.5f), cy + std::sin(a) * (radius - 0.5f),
                       cx + std::cos(a) * (radius - 4.0f), cy + std::sin(a) * (radius - 4.0f), lit ? 1.6f : 1.0f);
        }

        const float trackR = radius - 7.5f;
        juce::Path bgArc; bgArc.addCentredArc(cx, cy, trackR, trackR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff07090e));
        g.strokePath(bgArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (sliderPos > 0.001f)
        {
            juce::Path valArc; valArc.addCentredArc(cx, cy, trackR, trackR, 0.0f, rotaryStartAngle, angle, true);
            g.setColour(accent.withAlpha(0.3f));
            g.strokePath(valArc, juce::PathStrokeType(7.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(accent);
            g.strokePath(valArc, juce::PathStrokeType(3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float knobR = radius * 0.66f;
        g.setColour(juce::Colours::black.withAlpha(0.72f));
        g.fillEllipse(cx - knobR, cy - knobR + 3.5f, knobR * 2.0f, knobR * 2.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff64748b), cx, cy - knobR,
                                               juce::Colour(0xff111318), cx, cy + knobR, false));
        g.fillEllipse(cx - knobR, cy - knobR, knobR * 2.0f, knobR * 2.0f);

        const float capR = knobR * 0.85f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff333947), cx - capR * 0.35f, cy - capR * 0.35f,
                                               juce::Colour(0xff0f1218), cx + capR * 0.5f, cy + capR * 0.6f, true));
        g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 0.9f);

        juce::Path pointer; pointer.addRoundedRectangle(-1.8f, -capR + 3.5f, 3.6f, capR * 0.58f, 1.8f);
        pointer.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
        g.setColour(accent); g.fillPath(pointer);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float, float, const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, 0, 0, style, slider);
            return;
        }
        const float cx = x + width * 0.5f;
        const float trackTop = static_cast<float>(y + 10), trackBot = static_cast<float>(y + height - 10);
        const auto accent = slider.findColour(juce::Slider::trackColourId);

        g.setColour(juce::Colours::white.withAlpha(0.18f));
        for (int i = 0; i <= 10; ++i)
        {
            const float ty = trackTop + (trackBot - trackTop) * (i / 10.0f);
            const float tw = (i % 5 == 0) ? 16.0f : 9.0f;
            g.drawHorizontalLine(static_cast<int>(ty), cx - 10.0f - tw, cx - 10.0f);
            g.drawHorizontalLine(static_cast<int>(ty), cx + 10.0f, cx + 10.0f + tw);
        }

        g.setColour(juce::Colour(0xff06080c));
        g.fillRoundedRectangle(cx - 4.0f, trackTop, 8.0f, trackBot - trackTop, 4.0f);
        g.setColour(accent.withAlpha(0.8f));
        g.fillRoundedRectangle(cx - 2.5f, sliderPos, 5.0f, std::max(0.0f, trackBot - sliderPos), 2.5f);

        auto cap = juce::Rectangle<float>(cx - 20.0f, sliderPos - 13.0f, 40.0f, 26.0f);
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.fillRoundedRectangle(cap.translated(0.0f, 3.0f), 5.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff64748b), cap.getTopLeft(), juce::Colour(0xff1e293b), cap.getBottomLeft(), false));
        g.fillRoundedRectangle(cap, 5.0f);
        g.setColour(juce::Colours::white.withAlpha(0.28f)); g.drawRoundedRectangle(cap, 5.0f, 1.0f);
        g.setColour(accent); g.fillRect(cap.getX() + 4.0f, cap.getCentreY() - 1.2f, cap.getWidth() - 8.0f, 2.4f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool, bool) override
    {
        auto b = button.getLocalBounds().toFloat();
        const bool on = button.getToggleState();
        const float swW = 44.0f, swH = 24.0f;
        auto sw = juce::Rectangle<float>(b.getX() + 2.0f, b.getCentreY() - swH * 0.5f, swW, swH);

        g.setColour(on ? juce::Colour(0xff22c55e) : juce::Colour(0xff334155));
        g.fillRoundedRectangle(sw, swH * 0.5f);
        const float thumbR = swH - 4.0f;
        const float thumbX = on ? (sw.getRight() - thumbR - 2.0f) : (sw.getX() + 2.0f);
        g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillEllipse(thumbX, sw.getY() + 3.0f, thumbR, thumbR);
        g.setColour(juce::Colours::white); g.fillEllipse(thumbX, sw.getY() + 2.0f, thumbR, thumbR);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(button.getButtonText(), static_cast<int>(sw.getRight() + 10.0f), 0,
                   static_cast<int>(b.getWidth() - swW - 12.0f), static_cast<int>(b.getHeight()),
                   juce::Justification::centredLeft);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& bg, bool hover, bool down) override
    {
        auto r = button.getLocalBounds().toFloat().reduced(1.0f);
        auto c = down ? bg.darker(0.2f) : (hover ? bg.brighter(0.12f) : bg);
        g.setGradientFill(juce::ColourGradient(c.brighter(0.1f), r.getTopLeft(), c.darker(0.15f), r.getBottomLeft(), false));
        g.fillRoundedRectangle(r, 10.0f);
        g.setColour(juce::Colours::white.withAlpha(0.16f)); g.drawRoundedRectangle(r, 10.0f, 1.0f);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox&) override
    {
        auto r = juce::Rectangle<float>(0, 0, static_cast<float>(width), static_cast<float>(height)).reduced(1.0f);
        g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(r, 9.0f);
        g.setColour(juce::Colour(0xff475569)); g.drawRoundedRectangle(r, 9.0f, 1.0f);
        juce::Path arrow;
        const float ax = width - 16.0f, ay = height * 0.5f;
        arrow.startNewSubPath(ax - 4.0f, ay - 2.0f); arrow.lineTo(ax, ay + 3.0f); arrow.lineTo(ax + 4.0f, ay - 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.85f)); g.strokePath(arrow, juce::PathStrokeType(1.8f));
    }
};

// ==============================================================================
// Call Circle Button & DTMF Keypad Button
// ==============================================================================
class CallCircleButton : public juce::Button
{
public:
    CallCircleButton(const juce::String& label, juce::Colour color, bool isAnswerStyle)
        : juce::Button(label), col(color), answerStyle(isAnswerStyle) {}

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto b = getLocalBounds().toFloat();
        auto circle = b.removeFromTop(64.0f).withSizeKeepingCentre(64.0f, 64.0f);
        if (down) circle = circle.reduced(2.0f);

        g.setColour(col.withAlpha(0.32f)); g.fillEllipse(circle.expanded(4.0f));
        auto c = hover ? col.brighter(0.12f) : col;
        g.setGradientFill(juce::ColourGradient(c.brighter(0.15f), circle.getTopLeft(), c.darker(0.15f), circle.getBottomRight(), false));
        g.fillEllipse(circle);

        g.setColour(juce::Colours::white);
        juce::Path handset;
        handset.addRoundedRectangle(-14.0f, -4.5f, 28.0f, 9.0f, 4.5f);
        handset.addRoundedRectangle(-14.0f, 0.0f, 8.0f, 9.0f, 3.0f);
        handset.addRoundedRectangle(6.0f, 0.0f, 8.0f, 9.0f, 3.0f);
        handset.applyTransform(juce::AffineTransform::rotation(answerStyle ? -0.65f : 0.0f).translated(circle.getCentreX(), circle.getCentreY() - (answerStyle ? 0.0f : 2.0f)));
        g.fillPath(handset);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(getButtonText(), b.toNearestInt(), juce::Justification::centred);
    }

private:
    juce::Colour col; bool answerStyle;
};

class DtmfKeyButton : public juce::Button
{
public:
    DtmfKeyButton() : juce::Button("") {}
    void setup(const juce::String& d, const juce::String& sub) { digit = d; subText = sub; repaint(); }

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto b = getLocalBounds().toFloat().reduced(4.0f);
        const float sz = std::min(b.getWidth(), b.getHeight());
        auto circle = b.withSizeKeepingCentre(sz, sz);

        g.setColour(down ? juce::Colours::white.withAlpha(0.38f)
                         : (hover ? juce::Colours::white.withAlpha(0.22f) : juce::Colours::white.withAlpha(0.13f)));
        g.fillEllipse(circle);
        g.setColour(juce::Colours::white.withAlpha(0.16f)); g.drawEllipse(circle, 1.0f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        g.drawText(digit, circle.withTrimmedBottom(subText.isEmpty() ? 0.0f : 12.0f).toNearestInt(), juce::Justification::centred);

        if (subText.isNotEmpty())
        {
            g.setColour(juce::Colours::white.withAlpha(0.65f)); g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText(subText, circle.withTrimmedTop(36.0f).toNearestInt(), juce::Justification::centred);
        }
    }

private:
    juce::String digit, subText;
};

// ==============================================================================
// Pure C++ 512-Point Radix-2 FFT & Biquad Filter
// ==============================================================================
struct SimpleFFT512
{
    static constexpr int N = 512;
    static void computeMagnitudes(const float* timeDomain, float* outMagDb)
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
        for (int i = 0; i < N / 2; ++i)
            outMagDb[i] = juce::jlimit(-72.0f, 6.0f, 20.0f * std::log10(std::max(1e-6f, std::abs(data[i]) / (N * 0.25f))));
    }
};

struct BiquadFilter
{
    enum Type { LowCut = 0, LowShelf, Bell, HighShelf, HighCut };
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1[2] = { 0.0, 0.0 }, z2[2] = { 0.0, 0.0 };
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

    void update(int type, double sampleRate, double freq, double q, double gainDb)
    {
        if (sampleRate <= 0.0) return;
        freq = juce::jlimit(20.0, sampleRate * 0.45, freq); q = juce::jlimit(0.1, 18.0, q);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
        const double cosW0 = std::cos(w0), sinW0 = std::sin(w0), alpha = sinW0 / (2.0 * q), A = std::pow(10.0, gainDb / 40.0);
        double a0 = 1.0;
        switch (type)
        {
            case LowCut: b0 = (1.0 + cosW0) * 0.5; b1 = -(1.0 + cosW0); b2 = (1.0 + cosW0) * 0.5; a0 = 1.0 + alpha; a1 = -2.0 * cosW0; a2 = 1.0 - alpha; break;
            case HighCut: b0 = (1.0 - cosW0) * 0.5; b1 = 1.0 - cosW0; b2 = (1.0 - cosW0) * 0.5; a0 = 1.0 + alpha; a1 = -2.0 * cosW0; a2 = 1.0 - alpha; break;
            case LowShelf: { const double beta = 2.0 * std::sqrt(A) * alpha; b0 = A * ((A + 1.0) - (A - 1.0) * cosW0 + beta); b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosW0); b2 = A * ((A + 1.0) - (A - 1.0) * cosW0 - beta); a0 = (A + 1.0) + (A - 1.0) * cosW0 + beta; a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosW0); a2 = (A + 1.0) + (A - 1.0) * cosW0 - beta; break; }
            case HighShelf: { const double beta = 2.0 * std::sqrt(A) * alpha; b0 = A * ((A + 1.0) + (A - 1.0) * cosW0 + beta); b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosW0); b2 = A * ((A + 1.0) + (A - 1.0) * cosW0 - beta); a0 = (A + 1.0) - (A - 1.0) * cosW0 + beta; a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosW0); a2 = (A + 1.0) - (A - 1.0) * cosW0 - beta; break; }
            default: b0 = 1.0 + alpha * A; b1 = -2.0 * cosW0; b2 = 1.0 - alpha * A; a0 = 1.0 + alpha / A; a1 = -2.0 * cosW0; a2 = 1.0 - alpha / A; break;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }

    inline float process(int ch, float in)
    {
        const double x = static_cast<double>(in), y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch]; z2[ch] = b2 * x - a2 * y;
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

    void prepareToPlay(double sampleRate, int) override
    {
        currentSampleRate = sampleRate;
        reverb.setSampleRate(sampleRate); reverb.reset();
        phoneSfx.reset();
        for (auto& f : eqFilters) f.reset();
        phoneHP.reset(); phoneLP.reset();
        phoneHP.update(BiquadFilter::LowCut, sampleRate, 320.0, 0.8, 0.0);
        phoneLP.update(BiquadFilter::HighCut, sampleRate, 3200.0, 0.8, 0.0);
        instaLow.reset(); instaHigh.reset(); ozLow.reset(); ozHigh.reset();

        const int maxDelay = static_cast<int>(sampleRate * 2.5) + 32;
        delayBuf[0].assign(maxDelay, 0.0f); delayBuf[1].assign(maxDelay, 0.0f); delayWriteIdx = 0;
        smBuf[0].assign(maxDelay, 0.0f); smBuf[1].assign(maxDelay, 0.0f); smWriteIdx = 0; smLfoPhase = 0.0;

        const int maxHalf = static_cast<int>(sampleRate * 4.0) + 32;
        htBuf[0].assign(maxHalf, 0.0f); htBuf[1].assign(maxHalf, 0.0f);
        htWriteIdx = 0; htReadPos = 0.0; htLoopCounter = 0;

        rvoxEnv = 0.0f; rvoxGateEnv = 1.0f;
        crushCounter = 0; crushHold[0] = crushHold[1] = 0.0f; shaperPhase = 0.0;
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

        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;
        if (eqOn)
            for (int b = 0; b < 5; ++b)
                eqFilters[b].update(static_cast<int>(apvts.getRawParameterValue("eq_t" + juce::String(b))->load()),
                                    currentSampleRate,
                                    apvts.getRawParameterValue("eq_f" + juce::String(b))->load(),
                                    apvts.getRawParameterValue("eq_q" + juce::String(b))->load(),
                                    apvts.getRawParameterValue("eq_g" + juce::String(b))->load());

        const float instaAmt = juce::jlimit(0.0f, 1.0f, apvts.getRawParameterValue("insta_scroll")->load() / 100.0f);
        if (instaAmt > 0.001f)
        {
            instaLow.update(BiquadFilter::LowShelf, currentSampleRate, 115.0, 0.7, instaAmt * 4.8);
            instaHigh.update(BiquadFilter::HighShelf, currentSampleRate, 7500.0, 0.7, instaAmt * 4.2);
        }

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

        const bool rvoxOn = apvts.getRawParameterValue("rvox_on")->load() > 0.5f;
        const float rvoxGateThresh = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gate")->load());
        const float rvoxCompDb = apvts.getRawParameterValue("rvox_comp")->load();
        const float rvoxCompThresh = juce::Decibels::decibelsToGain(rvoxCompDb);
        const float rvoxOutGain = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gain")->load());
        const float rvoxMakeup = juce::Decibels::decibelsToGain(-rvoxCompDb * 0.55f);

        const bool htOn = apvts.getRawParameterValue("ht_on")->load() > 0.5f;
        const float htMix = apvts.getRawParameterValue("ht_mix")->load();
        const int htLoopIdx = static_cast<int>(apvts.getRawParameterValue("ht_loop")->load());
        const double htBeats[3] = { 1.0, 2.0, 4.0 };
        const int htBufLen = static_cast<int>(htBuf[0].size());
        const int htLoopSamples = juce::jlimit(512, std::max(513, htBufLen - 64),
                                               static_cast<int>((60.0 / bpm) * htBeats[juce::jlimit(0, 2, htLoopIdx)] * currentSampleRate));

        const bool smOn = apvts.getRawParameterValue("sm_on")->load() > 0.5f;
        const float smMix = apvts.getRawParameterValue("sm_mix")->load();
        const float smDelayMs = apvts.getRawParameterValue("sm_delay")->load();
        const float smWarp = apvts.getRawParameterValue("sm_warp")->load();
        const float smFb = apvts.getRawParameterValue("sm_fb")->load();
        const int smBufLen = static_cast<int>(smBuf[0].size());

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

        float maxRvoxGR = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            const float sfxSample = phoneSfx.nextSample(currentSampleRate);

            shaperPhase += shaperInc;
            if (shaperPhase >= 1.0) shaperPhase -= 1.0;
            const float shpGain = shpOn ? (1.0f - shpMix + shpMix * sampleShaperCurve(static_cast<float>(shaperPhase))) : 1.0f;

            const bool updateCrush = (++crushCounter >= downsample);
            if (updateCrush) crushCounter = 0;

            float s[2] = { buffer.getSample(0, i) + sfxSample,
                           (numCh > 1 ? buffer.getSample(1, i) : buffer.getSample(0, i)) + sfxSample };

            if (htBufLen > 0)
            {
                htBuf[0][htWriteIdx] = s[0]; htBuf[1][htWriteIdx] = s[1];
                if (htOn)
                {
                    const int r0 = static_cast<int>(htReadPos) % htBufLen, r1 = (r0 + 1) % htBufLen;
                    const float frac = static_cast<float>(htReadPos - std::floor(htReadPos));
                    float hL = htBuf[0][r0] * (1.0f - frac) + htBuf[0][r1] * frac;
                    float hR = htBuf[1][r0] * (1.0f - frac) + htBuf[1][r1] * frac;
                    float env = 1.0f; const int fade = 128;
                    if (htLoopCounter < fade) env = static_cast<float>(htLoopCounter) / fade;
                    else if (htLoopCounter > htLoopSamples - fade) env = static_cast<float>(htLoopSamples - htLoopCounter) / fade;
                    env = juce::jlimit(0.0f, 1.0f, env);
                    s[0] = s[0] * (1.0f - htMix) + (hL * env) * htMix;
                    s[1] = s[1] * (1.0f - htMix) + (hR * env) * htMix;
                }
                htWriteIdx = (htWriteIdx + 1) % htBufLen;
                htReadPos += 0.5;
                if (htReadPos >= htBufLen) htReadPos -= htBufLen;
                if (++htLoopCounter >= htLoopSamples) { htLoopCounter = 0; htReadPos = static_cast<double>((htWriteIdx - htLoopSamples + htBufLen) % htBufLen); }
            }

            if (eqOn)
                for (int ch = 0; ch < 2; ++ch)
                    for (int b = 0; b < 5; ++b) s[ch] = eqFilters[b].process(ch, s[ch]);

            if (rvoxOn)
            {
                const float peak = std::max(std::abs(s[0]), std::abs(s[1]));
                rvoxEnv = (peak > rvoxEnv) ? (rvoxEnv * 0.92f + peak * 0.08f) : (rvoxEnv * 0.9992f + peak * 0.0008f);
                rvoxGateEnv = rvoxGateEnv * 0.995f + ((rvoxEnv < rvoxGateThresh) ? 0.02f : 1.0f) * 0.005f;
                float compGain = 1.0f;
                if (rvoxEnv > rvoxCompThresh && rvoxCompThresh > 0.0001f)
                {
                    const float grDb = juce::Decibels::gainToDecibels(rvoxEnv / rvoxCompThresh) * 0.75f;
                    compGain = juce::Decibels::decibelsToGain(-grDb);
                    maxRvoxGR = std::max(maxRvoxGR, grDb);
                }
                const float total = rvoxGateEnv * compGain * rvoxMakeup * rvoxOutGain;
                s[0] = std::tanh(s[0] * total); s[1] = std::tanh(s[1] * total);
            }

            for (int ch = 0; ch < 2; ++ch)
            {
                if (bitOn)
                {
                    if (updateCrush) crushHold[ch] = std::round(s[ch] * levels) / std::max(1.0f, levels);
                    s[ch] = s[ch] * (1.0f - bitMix) + crushHold[ch] * bitMix;
                }
                if (satOn)
                {
                    const float dryS = s[ch]; float wetS = s[ch] * (1.0f + satDrive * 14.0f);
                    if (satMode == 0) wetS = std::tanh(wetS);
                    else if (satMode == 1) wetS = (wetS >= 0.0f) ? std::tanh(wetS * 1.2f) : (wetS / (1.0f + std::abs(wetS)));
                    else wetS = juce::jlimit(-0.85f, 0.85f, std::tanh(wetS * 2.5f) * 1.25f);
                    s[ch] = dryS * (1.0f - satMix) + wetS * satMix;
                }
                if (phoneFxOn) s[ch] = std::tanh(phoneLP.process(ch, phoneHP.process(ch, s[ch])) * 1.8f) * 0.85f;
                s[ch] *= shpGain;
            }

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
                    sumL += smBuf[0][rIdx]; sumR += smBuf[1][rIdx];
                }
                sumL *= 0.25f; sumR *= 0.25f;
                smBuf[0][smWriteIdx] = std::tanh(s[0] + sumR * smFb);
                smBuf[1][smWriteIdx] = std::tanh(s[1] + sumL * smFb);
                smWriteIdx = (smWriteIdx + 1) % smBufLen;
                s[0] = s[0] * (1.0f - smMix) + sumL * smMix;
                s[1] = s[1] * (1.0f - smMix) + sumR * smMix;
            }

            if (instaAmt > 0.001f)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    float g = instaHigh.process(ch, instaLow.process(ch, s[ch]));
                    g = std::tanh(g * (1.0f + instaAmt * 1.45f)) / (1.0f + instaAmt * 0.35f);
                    s[ch] = s[ch] * (1.0f - instaAmt * 0.78f) + g * (instaAmt * 0.78f);
                }
                const float mid = 0.5f * (s[0] + s[1]), side = 0.5f * (s[0] - s[1]) * (1.0f + instaAmt * 0.38f);
                s[0] = mid + side; s[1] = mid - side;
            }

            if (ozOn)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    s[ch] = ozHigh.process(ch, ozLow.process(ch, s[ch]));
                    if (ozExcite > 0.01f) s[ch] += ozExcite * 0.22f * std::tanh(s[ch] * 3.5f);
                }
                const float mid = 0.5f * (s[0] + s[1]), side = 0.5f * (s[0] - s[1]) * ozWidth;
                const float drive = juce::Decibels::decibelsToGain(ozMaxDb);
                s[0] = std::tanh((mid + side) * drive) * 0.96f;
                s[1] = std::tanh((mid - side) * drive) * 0.96f;
            }

            buffer.setSample(0, i, s[0] * masterGain);
            if (numCh > 1) buffer.setSample(1, i, s[1] * masterGain);
        }

        rvoxGRDb.store(maxRvoxGR);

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
        else if (idx == 2) { setP("insta_scroll", 100.0f); setP("oz_on", 1.0f); setP("oz_max", 6.0f); }
        else if (idx == 3) { setP("ht_on", 1.0f); setP("ht_mix", 0.85f); setP("sm_on", 1.0f); setP("sm_mix", 0.45f); }
        else if (idx == 4) { setP("rvox_on", 1.0f); setP("rvox_comp", -14.0f); setP("del_on", 1.0f); setP("del_mix", 0.2f); }
        else if (idx == 5) { setP("sat_on", 1.0f); setP("sat_mode", 2.0f); setP("sat_drive", 0.8f); setP("bit_on", 1.0f); }
    }

    juce::String tryCheatCode(const juce::String& code)
    {
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        if (code == "808")
        {
            applyFactoryPreset(0);
            setP("sat_on", 1.0f); setP("sat_mode", 2.0f); setP("sat_drive", 0.85f);
            setP("oz_on", 1.0f); setP("oz_punch", 0.95f); setP("oz_max", 8.0f);
            phoneSfx.trigger(PhoneSfxSynth::CheatUnlock);
            return "CHEAT: 808 GOD MODE!";
        }
        if (code == "420")
        {
            applyFactoryPreset(0);
            setP("ht_on", 1.0f); setP("ht_mix", 0.8f);
            setP("sm_on", 1.0f); setP("sm_mix", 0.55f); setP("sm_warp", 0.85f);
            setP("del_on", 1.0f); setP("del_mix", 0.3f);
            phoneSfx.trigger(PhoneSfxSynth::CheatUnlock);
            return "CHEAT: CLOUD 9!";
        }
        if (code == "911")
        {
            applyFactoryPreset(0);
            setP("bit_on", 1.0f); setP("bit_depth", 5.0f); setP("bit_rate", 10.0f);
            setP("phone_fx", 1.0f); setP("rev_wet", 0.6f);
            phoneSfx.trigger(PhoneSfxSynth::CheatUnlock);
            return "CHEAT: EMERGENCY LINE!";
        }
        if (code == "777")
        {
            applyFactoryPreset(0);
            setP("insta_scroll", 100.0f); setP("oz_on", 1.0f); setP("oz_max", 7.0f);
            setP("rvox_on", 1.0f); setP("rvox_comp", -12.0f);
            phoneSfx.trigger(PhoneSfxSynth::CheatUnlock);
            return "CHEAT: JACKPOT MIX!";
        }
        if (code == "000")
        {
            applyFactoryPreset(0);
            phoneSfx.trigger(PhoneSfxSynth::CheatUnlock);
            return "CHEAT: CLEAN SLATE!";
        }
        return {};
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
    PhoneSfxSynth phoneSfx;
    juce::String callerName = "John Pork", callerImagePath, wallpaperPath;
    int wallpaperIdx = 0;
    std::atomic<float> rvoxGRDb { 0.0f }, uiShaperPhase { 0.0f }, peakL { 0.0f }, peakR { 0.0f };
    std::array<std::atomic<float>, ShaperPoints> shaperCurve;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
    {
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
        p.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Airplane Mode", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("master_db", "Master", -24.0f, 12.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("insta_scroll", "InstaMix Scroll", 0.0f, 100.0f, 0.0f));

        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_wet", "Wet", 0.0f, 1.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_dry", "Dry", 0.0f, 1.0f, 0.85f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_size", "Size", 0.0f, 1.0f, 0.65f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_damp", "Damp", 0.0f, 1.0f, 0.4f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_width", "Width", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("phone_fx", "Phone FX", false));

        p.push_back(std::make_unique<juce::AudioParameterBool>("rvox_on", "R-Pork On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_gate", "Gate", -60.0f, 0.0f, -60.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_comp", "Comp", -30.0f, 0.0f, -8.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_gain", "Gain", -24.0f, 12.0f, 0.0f));

        p.push_back(std::make_unique<juce::AudioParameterBool>("oz_on", "iMaster On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_max", "Maximizer", 0.0f, 18.0f, 3.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_width", "Imager", 0.0f, 2.0f, 1.15f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_excite", "Exciter", 0.0f, 1.0f, 0.25f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_punch", "Bass Punch", 0.0f, 1.0f, 0.2f));

        p.push_back(std::make_unique<juce::AudioParameterBool>("ht_on", "HalfBaked On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ht_mix", "Half Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("ht_loop", "Loop", juce::StringArray{ "1/4 Note", "1/2 Note", "1 Bar" }, 1));

        p.push_back(std::make_unique<juce::AudioParameterBool>("sm_on", "SuperPork On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_mix", "Mix", 0.0f, 1.0f, 0.45f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_delay", "Delay (ms)", 20.0f, 500.0f, 180.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_warp", "Warp", 0.0f, 1.0f, 0.6f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_fb", "Feedback", 0.0f, 0.92f, 0.72f));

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
    double htReadPos = 0.0, smLfoPhase = 0.0, shaperPhase = 0.0;
    float rvoxEnv = 0.0f, rvoxGateEnv = 1.0f, crushHold[2] = { 0.0f, 0.0f };
    std::array<float, SimpleFFT512::N> scopeL, scopeR;
    std::atomic<int> scopeWriteIdx { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessor)
};

// ==============================================================================
// Upgraded InstaMix: 25 Neon ASCII Art Reels & Photos (0..100 Scrolls = Max Mixed)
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
        const int cardIdx = scroll % 25;

        static const char* handles[25] = {
            "@johnpork_beats", "@soundgoodizer_daily", "@flstudio_gremlin", "@808_mafia_intern", "@mixbus_crimes",
            "@pork_records", "@trap_hihats_247", "@ott_at_100pct", "@bedroom_grammy", "@sausage_fattener",
            "@type_beat_ceo", "@clipping_is_warmth", "@no_sleep_producers", "@synth_wizard99", "@sub_bass_cult",
            "@vocal_chain_god", "@lofi_potato_fm", "@plugin_hoarder", "@grossbeat_enjoyer", "@mastering_myth",
            "@delay_lama_fan", "@midnight_bounce", "@stem_dealer", "@gain_stage_police", "@final_final_v9"
        };
        static const char* captions[25] = {
            "John Pork is calling... do you answer?", "POV: 4 Soundgoodizers on the master bus",
            "When the 808 shakes the whole room", "Me: one quick EQ tweak (4 hours later)",
            "Redlining = Headlining (certified)", "Playing FlappyPork instead of mixing",
            "That hi-hat roll that saves the beat", "Scrolling reels while the loop plays 400x",
            "Is this muddy or just 'vintage warmth'?", "Exporting Final_Mix_v12_REAL.wav",
            "HalfTime turned a trash loop into a hit", "Supermassive at 100% wet = instant movie",
            "Just one more plugin and I'm famous", "My laptop fan sounds like a jet engine",
            "Client asked for 'more vibe'???", "Car test in a 2006 Honda Civic",
            "R-Vox on vocals is basically a cheat code", "Why does my beat slap at 3 AM?",
            "Muted the snare by accident -> fire", "Adding saturation until it screams",
            "Doomscrolling literally mixing my track", "Zero music theory, 100% vibes",
            "When the sidechain pump hits just right", "Who needs sleep at 140 BPM?",
            "100/100 MAX MIXED! Certified Soundgoodized!"
        };
        static const char* asciiArt[25] = {
            "       _.-''''-._       \n     .'  _    _  '.     \n    /   (o)  (o)   \\    \n   |    .------.    |   \n   |   (  o  o  )   |   \n    \\   '------'   /    \n     '.__________. '    \n   [ JOHN PORK CALLING ]\n   ( ANSWER )  ( DECL )",
            "      .----------.      \n    .'   _.._     '.    \n   /   .'    '.     \\   \n  |   |   /    |     |  \n  |   |  *     |     |  \n   \\   '.____.'     /   \n    '.  [A B C D] .'    \n      '----------'      \n    SOUNDGOODIZER 100%  ",
            "  +------------------+  \n  |   .----------.   |  \n  |  /   .----.   \\  |  \n  | |   | (()) |   | |  \n  |  \\   '----'   /  |  \n  |   '----------'   |  \n  |  (( BOOM 808 ))  |  \n  +------------------+  ",
            "  +--------------------+ \n  |       .-.          | \n  |     .'   '.   .-.  | \n  |----'-------'-'---'-| \n  |  (1)  (2)  (3) (4) | \n  |  20Hz   1kHz  20k  | \n  +--------------------+ \n   'JUST ONE EQ TWEAK'  ",
            "   CH1   CH2   CH3  MST \n   [#]   [#]   [!]  [!] \n   [#]   [#]   [#]  [!] \n   [#]   [=]   [#]  [#] \n   [=]   [=]   [#]  [#] \n   ===   ===   ===  === \n   +6dB CLIPPING = WARM ",
            "      |  |              \n      |__|      _       \n               (o)>     \n      ____    (   )     \n      |  |     '-'      \n      |  |              \n  ~~~~~~~~~~~~~~~~~~~~  \n   SCORE: 99  FLAPPY    ",
            "  STEP SEQUENCER 140BPM \n  KICK : [X]...[X]..... \n  SNARE: ....[X]...[X]. \n  HIHAT: [X][X][X][X][X]\n         tttttttttttttt \n  808  : [X]..[X]..[X]. \n  ====================== ",
            "      .----------.      \n      | [======] |      \n      |  REEL #7 |      \n      |  <3 99k  |      \n      |  ^^^^^^  |      \n      |  SWIPE!  |      \n      |   (__)   |      \n      '----------'      ",
            "  +------------------+  \n  | [====]    [====] |  \n  |  (O) ------ (O)  |  \n  |  LO-FI TAPE 90   |  \n  |   /----------\\   |  \n  |  /  o      o  \\  |  \n  +------------------+  ",
            "   __________________   \n  |  EXPORTING WAV   |  \n  | [############..] |  \n  |  Final_v12_REAL  |  \n  |  _FINAL_2.wav    |  \n  |__________________|  \n      CPU: 99.8%        ",
            "       .--------.       \n     .'    12    '.     \n    /       |      \\    \n   |   9    +--- 3  |   \n    \\              /    \n     '.    6     .'     \n       '--------'       \n    HALFTIME  0.5x      ",
            "        .  *  .         \n     *  .-'''-.  *      \n    ---(  (O)  )---     \n     *  '-...-'  *      \n        '  *  '         \n   VALHALLA CLOUD 100%  \n   INF DECAY ENGAGED    ",
            "   [EQ] [COMP] [SAT]    \n   [REV] [DLY] [LIM]    \n   [OTT] [OTT] [OTT]    \n   [BIT] [SHP] [VOX]    \n   TOTAL PLUGINS: 412   \n   FINISHED SONGS: 0    ",
            "     ______________     \n    |  FL STUDIO   |    \n    |  UNDERRUNS!  |    \n    |______________|    \n   /::::::::::::::::\\   \n  /__________________\\  \n  >>> FAN: 9000 RPM <<< ",
            "  +------------------+  \n  | CLIENT MESSAGE:  |  \n  | 'Can you make it |  \n  |  sound more blue |  \n  |  and expensive?' |  \n  +------------------+  \n       PRODUCER: ???    ",
            "       ________         \n     _/  |  |  \\_       \n    |____|__|____|      \n    (O)--------(O)      \n   2006 HONDA CIVIC     \n   OFFICIAL MIX TEST    ",
            "         .----.         \n        /######\\        \n       |########|       \n        \\######/        \n         '----'         \n           ||           \n         __||__         \n      R-PORK VOCAL      ",
            "          _.._          \n        .' .-'`   *     \n       /  /    *        \n      |  |        *     \n       \\  \\   3:00 AM   \n        '._'-._         \n     BEATS HIT HARDER   ",
            "      ___      ___      \n     (   )    (   )     \n       |  .__.  |       \n       | /    \\ |       \n       || KICK ||       \n       | \\____/ |       \n    MUTED SNARE = FIRE  ",
            "           )            \n          (  (          \n        )  )  )         \n       (  (  (          \n      ) \\ ) / (         \n     (   \\_/   )        \n    DEEPFRY SATURATION  ",
            "       |       |        \n     | | |   | | |      \n   | | | | | | | | |    \n --+-+-+-+-+-+-+-+-+--  \n   | | | | | | | | |    \n     | | |   | | |      \n   DOOMSCROLL MIXING    ",
            "  +-------------------+ \n  | |#| |#| | |#| |#| | \n  | |#| |#| | |#| |#| | \n  |  |   |   |  |  |  | \n  |__|___|___|__|__|__| \n   C MINOR ALL DAY      ",
            "  +-------------------+ \n  |      /|     /|    | \n  |     / |    / |    | \n  |   _/  |  _/  |    | \n  | _/    |_/    |    | \n  +-------------------+ \n   BEATBENDER PUMP      ",
            "       (  (  )          \n      +--------+        \n      | 140BPM |)       \n      | COFFEE |)       \n      +--------+        \n    NO SLEEP ALLOWED    ",
            "         .---.          \n        /     \\         \n       | (MAX) |        \n        \\     /         \n         '---'          \n          |||           \n       =========        \n   100/100 MAX MIXED!!  "
        };

        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b0d14)); g.fillRoundedRectangle(b, 16.0f);

        auto bar = juce::Rectangle<float>(14.0f, 12.0f, b.getWidth() - 28.0f, 22.0f);
        g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(bar, 8.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff58529), bar.getTopLeft(), juce::Colour(0xffdd2a7b), bar.getTopRight(), false));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (scroll / 100.0f)), 8.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText("DOOMSCROLL: " + juce::String(scroll) + "/100  |  MIXED: " + juce::String(scroll) + "%",
                   bar.toNearestInt(), juce::Justification::centred);

        auto accent = juce::Colour::fromHSV(cardIdx / 25.0f, 0.82f, 0.96f, 1.0f);
        auto bg1 = accent.withMultipliedBrightness(0.22f);
        auto bg2 = juce::Colour::fromHSV(std::fmod(cardIdx / 25.0f + 0.18f, 1.0f), 0.8f, 0.14f, 1.0f);

        g.setColour(accent); g.fillEllipse(16.0f, 44.0f, 24.0f, 24.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(handles[cardIdx], 48, 46, 220, 20, juce::Justification::left);

        auto media = juce::Rectangle<float>(14.0f, 76.0f, b.getWidth() - 28.0f, 260.0f);
        g.setGradientFill(juce::ColourGradient(bg1, media.getTopLeft(), bg2, media.getBottomRight(), false));
        g.fillRoundedRectangle(media, 14.0f);
        g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.18f), media.getCentre(),
                                               juce::Colours::transparentBlack, media.getTopLeft(), true));
        g.fillRoundedRectangle(media, 14.0f);
        g.setColour(accent.withAlpha(0.55f)); g.drawRoundedRectangle(media, 14.0f, 1.6f);

        g.setColour(juce::Colours::black.withAlpha(0.16f));
        for (float sy = media.getY() + 4.0f; sy < media.getBottom(); sy += 4.0f)
            g.drawHorizontalLine(static_cast<int>(sy), media.getX() + 2.0f, media.getRight() - 2.0f);

        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::bold));
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.drawMultiLineText(asciiArt[cardIdx], static_cast<int>(media.getX() + 36), static_cast<int>(media.getY() + 46),
                            static_cast<int>(media.getWidth() - 40), juce::Justification::left);
        g.setColour(accent.brighter(0.45f));
        g.drawMultiLineText(asciiArt[cardIdx], static_cast<int>(media.getX() + 34), static_cast<int>(media.getY() + 44),
                            static_cast<int>(media.getWidth() - 40), juce::Justification::left);

        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.fillRoundedRectangle(media.getRight() - 74.0f, media.getY() + 8.0f, 64.0f, 20.0f, 7.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText((cardIdx % 2 == 0) ? "REEL" : "PHOTO", static_cast<int>(media.getRight() - 74),
                   static_cast<int>(media.getY() + 8), 64, 20, juce::Justification::centred);

        g.setColour(juce::Colour(0xfff43f5e)); g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText("Likes: " + juce::String(1420 + cardIdx * 513 + scroll * 23) + "  |  Scroll or Swipe",
                   16, 346, getWidth() - 32, 20, juce::Justification::left);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText(captions[cardIdx], 16, 370, getWidth() - 32, 46, juce::Justification::topLeft, 3);
    }

private:
    void advanceScroll(int delta)
    {
        const int cur = static_cast<int>(std::round(proc.apvts.getRawParameterValue("insta_scroll")->load()));
        setScroll(juce::jlimit(0, 100, cur + delta));
    }
    void setScroll(int val)
    {
        if (auto* p = proc.apvts.getParameter("insta_scroll"))
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(val)));
        repaint();
    }
    PhoneVerbAudioProcessor& proc; juce::TextButton nextBtn, resetBtn; float dragStartY = 0.0f;
};

// ==============================================================================
// Second Game: PorkSnake (Neon Arcade Snake with On-Screen D-Pad & Keyboard)
// ==============================================================================
class PorkSnakeGame : public juce::Component
{
public:
    explicit PorkSnakeGame(PhoneVerbAudioProcessor& p) : proc(p)
    {
        setWantsKeyboardFocus(true);
        auto setupDir = [this](juce::TextButton& b, const juce::String& txt, int dx, int dy)
        {
            b.setButtonText(txt);
            b.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
            b.onClick = [this, dx, dy] { setDirection(dx, dy); };
            addAndMakeVisible(b);
        };
        setupDir(upBtn, "UP", 0, -1);
        setupDir(downBtn, "DOWN", 0, 1);
        setupDir(leftBtn, "LEFT", -1, 0);
        setupDir(rightBtn, "RIGHT", 1, 0);
        resetGame();
    }

    void resetGame()
    {
        snake.clear();
        snake.push_back({ 7, 7 }); snake.push_back({ 6, 7 }); snake.push_back({ 5, 7 });
        dirX = 1; dirY = 0; nextDirX = 1; nextDirY = 0;
        score = 0; gameOver = false; tickDiv = 0;
        spawnFood();
    }

    void setDirection(int dx, int dy)
    {
        if (gameOver) { resetGame(); return; }
        if (dx != -dirX || dy != -dirY) { nextDirX = dx; nextDirY = dy; }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::upKey || key.getTextCharacter() == 'w') { setDirection(0, -1); return true; }
        if (key == juce::KeyPress::downKey || key.getTextCharacter() == 's') { setDirection(0, 1); return true; }
        if (key == juce::KeyPress::leftKey || key.getTextCharacter() == 'a') { setDirection(-1, 0); return true; }
        if (key == juce::KeyPress::rightKey || key.getTextCharacter() == 'd') { setDirection(1, 0); return true; }
        return false;
    }

    void tick()
    {
        if (gameOver) return;
        if (++tickDiv < 4) return;
        tickDiv = 0;

        dirX = nextDirX; dirY = nextDirY;
        auto head = snake.front();
        head.x += dirX; head.y += dirY;

        if (head.x < 0 || head.x >= cols || head.y < 0 || head.y >= rows)
        {
            gameOver = true; proc.phoneSfx.trigger(PhoneSfxSynth::FlappyCrash); repaint(); return;
        }
        for (const auto& seg : snake)
            if (seg.x == head.x && seg.y == head.y)
            {
                gameOver = true; proc.phoneSfx.trigger(PhoneSfxSynth::FlappyCrash); repaint(); return;
            }

        snake.push_front(head);
        if (head.x == food.x && head.y == food.y)
        {
            if (++score > highScore) highScore = score;
            proc.phoneSfx.trigger(PhoneSfxSynth::FlappyScore);
            spawnFood();
        }
        else snake.pop_back();
        repaint();
    }

    void resized() override
    {
        const int cy = getHeight() - 78, cx = getWidth() / 2;
        upBtn.setBounds(cx - 38, cy - 38, 76, 34);
        downBtn.setBounds(cx - 38, cy + 40, 76, 34);
        leftBtn.setBounds(cx - 118, cy + 2, 76, 34);
        rightBtn.setBounds(cx + 42, cy + 2, 76, 34);
    }

    void paint(juce::Graphics& g) override
    {
        auto board = juce::Rectangle<float>(6.0f, 34.0f, getWidth() - 12.0f, getHeight() - 160.0f);
        g.setColour(juce::Colour(0xff070a12)); g.fillRoundedRectangle(board, 14.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(board, 14.0f, 1.2f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("SCORE: " + juce::String(score) + "   |   BEST: " + juce::String(highScore), 0, 4, getWidth(), 24, juce::Justification::centred);

        const float cw = board.getWidth() / cols, ch = board.getHeight() / rows;
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        for (int i = 1; i < cols; ++i) g.drawVerticalLine(static_cast<int>(board.getX() + i * cw), board.getY(), board.getBottom());
        for (int j = 1; j < rows; ++j) g.drawHorizontalLine(static_cast<int>(board.getY() + j * ch), board.getX(), board.getRight());

        g.setColour(juce::Colour(0xfff43f5e));
        g.fillEllipse(board.getX() + food.x * cw + 3.0f, board.getY() + food.y * ch + 3.0f, cw - 6.0f, ch - 6.0f);

        for (size_t i = 0; i < snake.size(); ++i)
        {
            const bool isHead = (i == 0);
            g.setColour(isHead ? juce::Colour(0xff4ade80) : juce::Colour(0xff16a34a));
            g.fillRoundedRectangle(board.getX() + snake[i].x * cw + 2.0f, board.getY() + snake[i].y * ch + 2.0f, cw - 4.0f, ch - 4.0f, 4.0f);
        }

        if (gameOver)
        {
            g.setColour(juce::Colours::black.withAlpha(0.65f));
            g.fillRoundedRectangle(board.reduced(35.0f, 110.0f), 12.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
            g.drawText("GAME OVER\nTap any button to Retry", board.reduced(35.0f, 110.0f).toNearestInt(), juce::Justification::centred);
        }
    }

private:
    void spawnFood()
    {
        auto& rng = juce::Random::getSystemRandom();
        food = { rng.nextInt(cols), rng.nextInt(rows) };
    }

    PhoneVerbAudioProcessor& proc;
    static constexpr int cols = 14, rows = 16;
    std::deque<juce::Point<int>> snake;
    juce::Point<int> food { 10, 8 };
    int dirX = 1, dirY = 0, nextDirX = 1, nextDirY = 0, score = 0, highScore = 0, tickDiv = 0;
    bool gameOver = false;
    juce::TextButton upBtn, downBtn, leftBtn, rightBtn;
};

// ==============================================================================
// 16 Layered Vector iPhone App Icons
// ==============================================================================
class AppIconButton : public juce::Button
{
public:
    enum IconType { Phone, Insta, EQ, Shaper, RVox, Ozone, Half, Super, Sat, Bit, Delay, Candy, Presets, Settings, Flappy, Snake };

    AppIconButton(const juce::String& label, IconType type, juce::Colour c1, juce::Colour c2)
        : juce::Button(label), iconType(type), col1(c1), col2(c2) {}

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

        auto drawGlyph = [&](juce::Rectangle<float> c, juce::Colour fg)
        {
            g.setColour(fg);
            switch (iconType)
            {
                case Phone:
                {
                    juce::Path hs;
                    hs.addRoundedRectangle(-13.0f, -4.0f, 26.0f, 8.0f, 4.0f);
                    hs.addRoundedRectangle(-13.0f, 0.0f, 7.5f, 8.5f, 3.0f);
                    hs.addRoundedRectangle(5.5f, 0.0f, 7.5f, 8.5f, 3.0f);
                    hs.applyTransform(juce::AffineTransform::rotation(-0.65f).translated(c.getCentreX(), c.getCentreY()));
                    g.fillPath(hs); break;
                }
                case Insta:
                    g.drawRoundedRectangle(c.reduced(1.0f), 8.0f, 2.8f); g.drawEllipse(c.reduced(8.0f), 2.8f);
                    g.fillEllipse(c.getRight() - 9.0f, c.getY() + 4.5f, 4.0f, 4.0f); break;
                case EQ:
                {
                    juce::Path p; p.startNewSubPath(c.getX(), c.getCentreY() + 6.0f);
                    p.cubicTo(c.getX() + 10.0f, c.getY() - 3.0f, c.getRight() - 10.0f, c.getBottom() + 3.0f, c.getRight(), c.getCentreY() - 5.0f);
                    g.strokePath(p, juce::PathStrokeType(3.0f));
                    g.fillEllipse(c.getX() + 7.0f, c.getCentreY() - 6.0f, 6.0f, 6.0f);
                    g.fillEllipse(c.getRight() - 13.0f, c.getCentreY() + 1.0f, 6.0f, 6.0f); break;
                }
                case Shaper:
                {
                    juce::Path p; p.startNewSubPath(c.getX(), c.getBottom());
                    p.quadraticTo(c.getX() + 6.0f, c.getY() + 4.0f, c.getCentreX(), c.getY() + 4.0f); p.lineTo(c.getCentreX(), c.getBottom());
                    p.quadraticTo(c.getCentreX() + 6.0f, c.getY() + 4.0f, c.getRight(), c.getY() + 4.0f);
                    g.strokePath(p, juce::PathStrokeType(2.8f)); break;
                }
                case RVox:
                {
                    g.fillRoundedRectangle(c.getCentreX() - 6.5f, c.getY(), 13.0f, 18.0f, 6.5f);
                    juce::Path arc;
                    arc.addArc(c.getCentreX() - 10.0f, c.getY() + 6.0f, 20.0f, 16.0f, 1.57f, 4.71f, true);
                    g.strokePath(arc, juce::PathStrokeType(2.4f));
                    g.drawLine(c.getCentreX(), c.getY() + 22.0f, c.getCentreX(), c.getBottom(), 2.5f);
                    g.drawLine(c.getCentreX() - 7.0f, c.getBottom(), c.getCentreX() + 7.0f, c.getBottom(), 2.5f);
                    break;
                }
                case Ozone:
                    g.drawEllipse(c.reduced(1.0f), 2.5f); g.drawEllipse(c.reduced(7.0f, 1.0f), 2.0f);
                    g.drawHorizontalLine(static_cast<int>(c.getCentreY()), c.getX() + 1.0f, c.getRight() - 1.0f);
                    g.fillEllipse(c.getCentreX() - 3.0f, c.getCentreY() - 3.0f, 6.0f, 6.0f); break;
                case Half:
                    g.drawEllipse(c.reduced(1.0f), 2.8f);
                    g.drawLine(c.getCentreX(), c.getCentreY(), c.getCentreX(), c.getY() + 6.0f, 2.8f);
                    g.drawLine(c.getCentreX(), c.getCentreY(), c.getRight() - 6.0f, c.getCentreY() + 4.0f, 2.8f); break;
                case Super:
                    g.fillEllipse(c.reduced(8.0f)); g.drawEllipse(c.getX() - 3.0f, c.getCentreY() - 6.0f, c.getWidth() + 6.0f, 12.0f, 2.4f);
                    g.fillEllipse(c.getRight() - 5.0f, c.getY() + 3.0f, 4.0f, 4.0f); break;
                case Sat:
                {
                    juce::Path fl; fl.startNewSubPath(c.getCentreX(), c.getY());
                    fl.cubicTo(c.getRight() + 2.0f, c.getCentreY() + 4.0f, c.getCentreX() + 6.0f, c.getBottom(), c.getCentreX(), c.getBottom());
                    fl.cubicTo(c.getCentreX() - 6.0f, c.getBottom(), c.getX() - 2.0f, c.getCentreY() + 4.0f, c.getCentreX(), c.getY());
                    g.fillPath(fl); break;
                }
                case Bit:
                    for (int r = 0; r < 3; ++r)
                        for (int col = 0; col < 3; ++col)
                            if ((r + col) % 2 == 0) g.fillRoundedRectangle(c.getX() + col * 9.5f, c.getY() + r * 9.5f, 8.0f, 8.0f, 2.0f);
                    break;
                case Delay:
                    g.drawEllipse(c.reduced(1.0f), 2.4f); g.drawEllipse(c.reduced(6.5f), 2.0f);
                    g.fillEllipse(c.getCentreX() - 3.0f, c.getCentreY() - 3.0f, 6.0f, 6.0f); break;
                case Candy:
                {
                    juce::Path w; w.startNewSubPath(c.getX(), c.getCentreY());
                    w.cubicTo(c.getX() + c.getWidth() * 0.3f, c.getY() - 2.0f, c.getX() + c.getWidth() * 0.7f, c.getBottom() + 2.0f, c.getRight(), c.getCentreY());
                    g.strokePath(w, juce::PathStrokeType(3.0f)); break;
                }
                case Presets:
                    g.fillEllipse(c.getX(), c.getCentreY() - 4.0f, 14.0f, 14.0f);
                    g.fillEllipse(c.getCentreX() - 6.0f, c.getY() + 3.0f, 15.0f, 15.0f);
                    g.fillEllipse(c.getRight() - 14.0f, c.getCentreY() - 3.0f, 13.0f, 13.0f);
                    g.fillRect(c.getX() + 6.0f, c.getCentreY() + 1.0f, c.getWidth() - 12.0f, 9.0f); break;
                case Settings:
                    g.drawEllipse(c.reduced(5.5f), 4.2f); g.fillEllipse(c.getCentreX() - 3.5f, c.getCentreY() - 3.5f, 7.0f, 7.0f);
                    for (int k = 0; k < 8; ++k) { float a = k * 0.7854f; g.fillEllipse(c.getCentreX() + std::cos(a) * 11.5f - 2.3f, c.getCentreY() + std::sin(a) * 11.5f - 2.3f, 4.6f, 4.6f); } break;
                case Flappy:
                    g.fillEllipse(c.reduced(2.0f));
                    if (fg == juce::Colours::white)
                    {
                        g.setColour(juce::Colour(0xff111827)); g.fillEllipse(c.getCentreX() + 3.0f, c.getCentreY() - 5.0f, 5.0f, 5.0f);
                        g.setColour(juce::Colour(0xfff97316)); g.fillRoundedRectangle(c.getRight() - 5.0f, c.getCentreY(), 8.0f, 5.0f, 2.0f);
                    } break;
                case Snake:
                {
                    juce::Path sn; sn.startNewSubPath(c.getX() + 3.0f, c.getBottom() - 4.0f);
                    sn.lineTo(c.getRight() - 4.0f, c.getBottom() - 4.0f); sn.lineTo(c.getRight() - 4.0f, c.getCentreY());
                    sn.lineTo(c.getX() + 4.0f, c.getCentreY()); sn.lineTo(c.getX() + 4.0f, c.getY() + 4.0f); sn.lineTo(c.getRight() - 4.0f, c.getY() + 4.0f);
                    g.strokePath(sn, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); break;
                }
            }
        };

        auto c = iconBox.reduced(12.5f);
        drawGlyph(c.translated(0.0f, 1.8f), juce::Colours::black.withAlpha(0.32f));
        drawGlyph(c, juce::Colours::white);

        if (isActiveDot)
        {
            g.setColour(juce::Colour(0xff22c55e));
            g.fillEllipse(iconBox.getRight() - 9.0f, iconBox.getY() + 2.0f, 7.5f, 7.5f);
        }

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(getButtonText(), area.toNearestInt(), juce::Justification::centred);
    }

private:
    IconType iconType; juce::Colour col1, col2;
};

// ==============================================================================
// Shaper, CandyCam, EQGraph, FlappyPork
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
            float x = b.getX() + (static_cast<float>(i) / (PhoneVerbAudioProcessor::ShaperPoints - 1)) * b.getWidth();
            float y = b.getBottom() - 8.0f - proc.shaperCurve[i].load(std::memory_order_relaxed) * (b.getHeight() - 16.0f);
            if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xfff472b6)); g.strokePath(curve, juce::PathStrokeType(2.5f));
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.drawVerticalLine(static_cast<int>(b.getX() + proc.uiShaperPhase.load() * b.getWidth()), b.getY() + 4.0f, b.getBottom() - 4.0f);
    }
    void mouseDown(const juce::MouseEvent& e) override { lastIdx = -1; drawAt(e.position); }
    void mouseDrag(const juce::MouseEvent& e) override { drawAt(e.position); }
    void mouseUp(const juce::MouseEvent&) override { lastIdx = -1; }
private:
    void drawAt(juce::Point<float> pt)
    {
        auto b = getLocalBounds().toFloat();
        float normX = juce::jlimit(0.0f, 1.0f, (pt.x - b.getX()) / b.getWidth());
        float val = juce::jlimit(0.0f, 1.0f, (b.getBottom() - 8.0f - pt.y) / (b.getHeight() - 16.0f));
        int idx = juce::jlimit(0, PhoneVerbAudioProcessor::ShaperPoints - 1, static_cast<int>(std::round(normX * (PhoneVerbAudioProcessor::ShaperPoints - 1))));
        if (lastIdx >= 0 && lastIdx != idx)
        {
            int step = (idx > lastIdx) ? 1 : -1, dist = std::abs(idx - lastIdx);
            for (int k = 0; k <= dist; ++k)
                proc.shaperCurve[lastIdx + k * step].store(lastVal + (static_cast<float>(k) / dist) * (val - lastVal), std::memory_order_relaxed);
        }
        else proc.shaperCurve[idx].store(val, std::memory_order_relaxed);
        lastIdx = idx; lastVal = val; repaint();
    }
    PhoneVerbAudioProcessor& proc; int lastIdx = -1; float lastVal = 1.0f;
};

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
    PhoneVerbAudioProcessor& proc; std::array<float, SimpleFFT512::N> bufL, bufR; std::array<float, SimpleFFT512::N / 2> smoothedDb;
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
            float norm = i / 120.0f, x = b.getX() + norm * b.getWidth();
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
            g.setColour(bandCols[i]); g.fillEllipse(x - r, y - r, r * 2.0f, r * 2.0f);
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
    PhoneVerbAudioProcessor& proc; std::function<void(int)> onBandSelected; int draggingBand = -1; std::array<float, SimpleFFT512::N / 2> smoothedDb;
};

class FlappyPorkGame : public juce::Component
{
public:
    explicit FlappyPorkGame(PhoneVerbAudioProcessor& p) : proc(p) { resetGame(); }
    void resetGame() { birdY = 210.0f; birdVel = 0.0f; pipeX = 350.0f; pipeGapY = 195.0f; score = 0; gameOver = false; started = false; passedPipe = false; }

    void tick()
    {
        if (!gameOver) { scrollOffset = std::fmod(scrollOffset + 2.8f, 32.0f); cloudOffset = std::fmod(cloudOffset + 0.55f, 380.0f); wingPhase += 0.45f; }
        if (!started || gameOver) { repaint(); return; }
        birdVel += 0.52f; birdY += birdVel; pipeX -= 3.6f;
        if (!passedPipe && pipeX + 52.0f < 85.0f) { passedPipe = true; if (++score > highScore) highScore = score; proc.phoneSfx.trigger(PhoneSfxSynth::FlappyScore); }
        if (pipeX < -64.0f) { pipeX = static_cast<float>(getWidth()) + 24.0f; pipeGapY = 105.0f + juce::Random::getSystemRandom().nextFloat() * (getHeight() - 255.0f); passedPipe = false; }
        const float groundY = static_cast<float>(getHeight()) - 46.0f;
        if (birdY < 16.0f || birdY > groundY - 14.0f || (98.0f > pipeX && 72.0f < pipeX + 52.0f && (birdY - 12.0f < pipeGapY - 64.0f || birdY + 12.0f > pipeGapY + 64.0f)))
        {
            gameOver = true; proc.phoneSfx.trigger(PhoneSfxSynth::FlappyCrash);
        }
        repaint();
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        if (gameOver) resetGame();
        started = true; birdVel = -8.0f; proc.phoneSfx.trigger(PhoneSfxSynth::FlappyFlap); repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat(); const float groundY = b.getBottom() - 46.0f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8), 0.0f, 0.0f, juce::Colour(0xff0369a1), 0.0f, groundY, false));
        g.fillRoundedRectangle(b, 16.0f);
        juce::Path clip; clip.addRoundedRectangle(b, 16.0f); g.saveState(); g.reduceClipRegion(clip);

        g.setColour(juce::Colours::white.withAlpha(0.75f));
        for (int i = 0; i < 3; ++i)
        {
            float cx = std::fmod(i * 140.0f - cloudOffset + 420.0f, 420.0f) - 40.0f, cy = 55.0f + (i % 2) * 35.0f;
            g.fillEllipse(cx, cy, 52.0f, 24.0f); g.fillEllipse(cx + 18.0f, cy - 10.0f, 36.0f, 26.0f);
        }
        g.setColour(juce::Colour(0xff0c4a6e).withAlpha(0.55f));
        const int bHeights[9] = { 55, 85, 42, 105, 68, 92, 48, 76, 60 };
        for (int i = 0; i < 9; ++i) g.fillRect(i * 42.0f, groundY - bHeights[i], 38.0f, static_cast<float>(bHeights[i]));

        auto drawPipe = [&](float x, float y, float w, float h, bool isTop)
        {
            if (h <= 0.0f) return;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4ade80), x, y, juce::Colour(0xff15803d), x + w, y, false));
            g.fillRect(x, y, w, h); g.setColour(juce::Colours::white.withAlpha(0.28f)); g.fillRect(x + 7.0f, y, 7.0f, h);
            g.setColour(juce::Colour(0xff052e16)); g.drawRect(x, y, w, h, 1.8f);
            const float capY = isTop ? (y + h - 22.0f) : y;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff86efac), x - 4.0f, capY, juce::Colour(0xff166534), x + w + 4.0f, capY, false));
            g.fillRoundedRectangle(x - 4.0f, capY, w + 8.0f, 22.0f, 4.0f);
            g.setColour(juce::Colour(0xff052e16)); g.drawRoundedRectangle(x - 4.0f, capY, w + 8.0f, 22.0f, 4.0f, 1.8f);
        };
        drawPipe(pipeX, 0.0f, 52.0f, pipeGapY - 64.0f, true);
        drawPipe(pipeX, pipeGapY + 64.0f, 52.0f, groundY - (pipeGapY + 64.0f), false);

        g.setColour(juce::Colour(0xffb45309)); g.fillRect(0.0f, groundY + 14.0f, b.getWidth(), 32.0f);
        g.setColour(juce::Colour(0xff22c55e)); g.fillRect(0.0f, groundY, b.getWidth(), 14.0f);
        g.setColour(juce::Colour(0xff15803d));
        for (float gx = -32.0f; gx < b.getWidth() + 32.0f; gx += 32.0f) g.fillRect(gx - scrollOffset, groundY, 16.0f, 14.0f);

        g.saveState();
        g.addTransform(juce::AffineTransform::rotation(juce::jlimit(-0.45f, 0.75f, birdVel * 0.06f), 85.0f, birdY));
        g.setColour(juce::Colour(0xffec4899)); g.fillEllipse(72.0f, birdY - 19.0f, 9.0f, 10.0f); g.fillEllipse(84.0f, birdY - 19.0f, 9.0f, 10.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff9a8d4), 70.0f, birdY - 15.0f, juce::Colour(0xffdb2777), 100.0f, birdY + 15.0f, false));
        g.fillEllipse(69.0f, birdY - 14.0f, 32.0f, 28.0f);
        g.setColour(juce::Colour(0xfffce7f3)); g.fillEllipse(71.0f, birdY + std::sin(wingPhase) * 4.5f - 2.0f, 15.0f, 10.0f);
        g.setColour(juce::Colour(0xfffda4af)); g.fillEllipse(95.0f, birdY - 4.0f, 12.0f, 9.0f);
        g.setColour(juce::Colours::white); g.fillEllipse(86.0f, birdY - 9.0f, 9.0f, 9.0f);
        g.setColour(juce::Colours::black);
        if (gameOver) { g.drawLine(88.0f, birdY - 7.0f, 93.0f, birdY - 2.0f, 1.8f); g.drawLine(93.0f, birdY - 7.0f, 88.0f, birdY - 2.0f, 1.8f); }
        else g.fillEllipse(90.0f, birdY - 6.5f, 4.0f, 4.0f);
        g.restoreState();

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(32.0f, juce::Font::bold));
        g.drawText(juce::String(score), 0, 14, getWidth(), 36, juce::Justification::centred);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText("BEST: " + juce::String(highScore), 0, 48, getWidth(), 20, juce::Justification::centred);
        if (!started) g.drawText("TAP TO FLAP", 0, static_cast<int>(b.getCentreY() - 22), getWidth(), 40, juce::Justification::centred);
        else if (gameOver) g.drawText("GAME OVER - TAP", 0, static_cast<int>(b.getCentreY() - 22), getWidth(), 40, juce::Justification::centred);
        g.restoreState();
    }
private:
    PhoneVerbAudioProcessor& proc;
    float birdY = 210.0f, birdVel = 0.0f, pipeX = 350.0f, pipeGapY = 195.0f, scrollOffset = 0.0f, cloudOffset = 0.0f, wingPhase = 0.0f;
    int score = 0, highScore = 0; bool started = false, gameOver = false, passedPipe = false;
};

// ==============================================================================
// Main PhoneVerb OS 8.0 Editor
// ==============================================================================
class PhoneVerbAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    enum Screen { Home, CallIncoming, CallAnswered, CallDeclined, CallKeypad, AppInsta, AppEQ, AppRVox, AppOzone, AppHalf, AppSuper, AppSat, AppBit, AppDel, AppShp, AppCandy, AppPresets, AppSettings, AppFlappy, AppSnake };

    explicit PhoneVerbAudioProcessorEditor(PhoneVerbAudioProcessor& p)
        : AudioProcessorEditor(&p), proc(p),
          appPhone("PorkCall", AppIconButton::Phone, juce::Colour(0xff4ade80), juce::Colour(0xff15803d)),
          appInsta("InstaMix", AppIconButton::Insta, juce::Colour(0xfff58529), juce::Colour(0xffdd2a7b)),
          appEq("FreqTok", AppIconButton::EQ, juce::Colour(0xff38bdf8), juce::Colour(0xff1d4ed8)),
          appShp("BeatBender", AppIconButton::Shaper, juce::Colour(0xfff472b6), juce::Colour(0xffbe185d)),
          appRVox("R-Pork", AppIconButton::RVox, juce::Colour(0xff2dd4bf), juce::Colour(0xff0f766e)),
          appOzone("iMaster", AppIconButton::Ozone, juce::Colour(0xff60a5fa), juce::Colour(0xff1e3a8a)),
          appHalf("HalfBaked", AppIconButton::Half, juce::Colour(0xfffbbf24), juce::Colour(0xffb45309)),
          appSuper("SuperPork", AppIconButton::Super, juce::Colour(0xffa78bfa), juce::Colour(0xff4c1d95)),
          appSat("DeepFry", AppIconButton::Sat, juce::Colour(0xfffb923c), juce::Colour(0xffc2410c)),
          appBit("PotatoFi", AppIconButton::Bit, juce::Colour(0xffc084fc), juce::Colour(0xff6b21a8)),
          appDel("EchoGram", AppIconButton::Delay, juce::Colour(0xff818cf8), juce::Colour(0xff3730a3)),
          appCandy("CandyCam", AppIconButton::Candy, juce::Colour(0xff22d3ee), juce::Colour(0xff0369a1)),
          appPresets("CloudVault", AppIconButton::Presets, juce::Colour(0xff34d399), juce::Colour(0xff047857)),
          appSettings("iSettings", AppIconButton::Settings, juce::Colour(0xff94a3b8), juce::Colour(0xff334155)),
          appFlappy("FlappyPork", AppIconButton::Flappy, juce::Colour(0xfffacc15), juce::Colour(0xffa16207)),
          appSnake("PorkSnake", AppIconButton::Snake, juce::Colour(0xff4ade80), juce::Colour(0xff047857)),
          instaMix(p),
          answerBtn("Answer", juce::Colour(0xff22c55e), true),
          declineBtn("Decline", juce::Colour(0xffef4444), false),
          hangUpBtn("Hang Up", juce::Colour(0xffef4444), false),
          keypadCallBtn("Call", juce::Colour(0xff22c55e), true),
          eqGraph(p, [this](int b) { selectEqBand(b); }), shaperGraph(p), candyCam(p), flappyGame(p), snakeGame(p)
    {
        setLookAndFeel(&studioLnf);
        setSize(406, 780);

        if (proc.callerImagePath.isNotEmpty()) callerImage = juce::ImageFileFormat::loadFrom(juce::File(proc.callerImagePath));
        if (proc.wallpaperPath.isNotEmpty()) customWallpaper = juce::ImageFileFormat::loadFrom(juce::File(proc.wallpaperPath));

        sidePowerBtn.setButtonText(""); sidePowerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff71717a));
        sidePowerBtn.onClick = [this]
        {
            isLocked = !isLocked;
            if (auto* bp = proc.apvts.getParameter("bypass")) bp->setValueNotifyingHost(isLocked ? 1.0f : 0.0f);
            updateVisibility();
        };
        addAndMakeVisible(sidePowerBtn);

        auto bindApp = [this](AppIconButton& btn, Screen target) { btn.onClick = [this, target] { setScreen(target); }; addChildComponent(btn); };
        bindApp(appPhone, CallIncoming); bindApp(appInsta, AppInsta); bindApp(appEq, AppEQ); bindApp(appShp, AppShp);
        bindApp(appRVox, AppRVox); bindApp(appOzone, AppOzone); bindApp(appHalf, AppHalf); bindApp(appSuper, AppSuper);
        bindApp(appSat, AppSat); bindApp(appBit, AppBit); bindApp(appDel, AppDel); bindApp(appCandy, AppCandy);
        bindApp(appPresets, AppPresets); bindApp(appSettings, AppSettings); bindApp(appFlappy, AppFlappy); bindApp(appSnake, AppSnake);

        homeBarBtn.setButtonText(""); homeBarBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.85f));
        homeBarBtn.onClick = [this] { proc.phoneSfx.ringtoneOn.store(false); setScreen(Home); };
        addChildComponent(homeBarBtn);

        callerNameEditor.setText(proc.callerName); callerNameEditor.setJustification(juce::Justification::centred);
        callerNameEditor.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        callerNameEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        callerNameEditor.onTextChange = [this] { proc.callerName = callerNameEditor.getText(); };
        addChildComponent(callerNameEditor);

        choosePhotoBtn.setButtonText("Photo"); choosePhotoBtn.onClick = [this] { openPhotoChooser(false); }; addChildComponent(choosePhotoBtn);
        ringBtn.setButtonText("Ring: OFF");
        ringBtn.onClick = [this] { bool n = !proc.phoneSfx.ringtoneOn.load(); proc.phoneSfx.ringtoneOn.store(n); ringBtn.setButtonText(n ? "Ring: ON" : "Ring: OFF"); };
        addChildComponent(ringBtn);
        voicemailBtn.setButtonText("Voicemail"); voicemailBtn.onClick = [this] { proc.phoneSfx.trigger(PhoneSfxSynth::Voicemail); }; addChildComponent(voicemailBtn);
        keypadOpenBtn.setButtonText("Keypad"); keypadOpenBtn.onClick = [this] { cheatStatus.clear(); setScreen(CallKeypad); }; addChildComponent(keypadOpenBtn);

        const char* digits[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#" };
        const char* subs[12]   = { "", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", "" };
        for (int i = 0; i < 12; ++i)
        {
            dtmfKeys[i].setup(digits[i], subs[i]);
            dtmfKeys[i].onClick = [this, i, d = juce::String(digits[i])]
            {
                proc.phoneSfx.triggerDtmf(i);
                cheatStatus.clear();
                if (dialedNumber.length() < 14) dialedNumber += d;
                repaint();
            };
            addChildComponent(dtmfKeys[i]);
        }
        keypadClearBtn.setButtonText("Clear"); keypadClearBtn.onClick = [this] { dialedNumber.clear(); cheatStatus.clear(); repaint(); }; addChildComponent(keypadClearBtn);
        keypadBackBtn.setButtonText("Back"); keypadBackBtn.onClick = [this] { setScreen(CallIncoming); }; addChildComponent(keypadBackBtn);
        keypadCallBtn.onClick = [this]
        {
            auto msg = proc.tryCheatCode(dialedNumber);
            if (msg.isNotEmpty())
            {
                cheatStatus = msg;
                dialedNumber.clear();
                repaint();
            }
            else
            {
                proc.phoneSfx.trigger(PhoneSfxSynth::Answer);
                if (proc.apvts.getRawParameterValue("rev_wet")->load() <= 0.001f)
                    if (auto* pw = proc.apvts.getParameter("rev_wet")) pw->setValueNotifyingHost(0.35f);
                setScreen(CallAnswered);
            }
        };
        addChildComponent(keypadCallBtn);

        answerBtn.onClick = [this]
        {
            proc.phoneSfx.ringtoneOn.store(false); ringBtn.setButtonText("Ring: OFF");
            proc.phoneSfx.trigger(PhoneSfxSynth::Answer);
            if (proc.apvts.getRawParameterValue("rev_wet")->load() <= 0.001f)
                if (auto* pw = proc.apvts.getParameter("rev_wet")) pw->setValueNotifyingHost(0.35f);
            setScreen(CallAnswered);
        };
        addChildComponent(answerBtn);
        declineBtn.onClick = [this] { proc.phoneSfx.ringtoneOn.store(false); ringBtn.setButtonText("Ring: OFF"); proc.phoneSfx.trigger(PhoneSfxSynth::Decline); setScreen(CallDeclined); };
        addChildComponent(declineBtn);
        hangUpBtn.onClick = [this] { proc.phoneSfx.trigger(PhoneSfxSynth::HangUp); setScreen(CallIncoming); };
        addChildComponent(hangUpBtn);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag); s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            s.setColour(juce::Slider::rotarySliderFillColourId, accent); addChildComponent(s);
            l.setText(name, juce::dontSendNotification); l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(11.5f, juce::Font::bold)); l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1)); addChildComponent(l);
        };
        auto setupFader = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
        {
            s.setSliderStyle(juce::Slider::LinearVertical); s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
            s.setColour(juce::Slider::trackColourId, accent); addChildComponent(s);
            l.setText(name, juce::dontSendNotification); l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(11.5f, juce::Font::bold)); l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1)); addChildComponent(l);
        };

        setupKnob(wetSlider, wetLabel, "WET", juce::Colour(0xff22c55e)); setupKnob(drySlider, dryLabel, "DRY", juce::Colour(0xffef4444));
        setupKnob(sizeSlider, sizeLabel, "SIZE", juce::Colour(0xff38bdf8)); setupKnob(dampSlider, dampLabel, "DAMP", juce::Colour(0xff38bdf8));
        setupKnob(widthSlider, widthLabel, "WIDTH", juce::Colour(0xff38bdf8)); phoneFxToggle.setButtonText("Phone Line FX"); addChildComponent(phoneFxToggle);

        rvoxOnToggle.setButtonText("Enable R-Pork"); addChildComponent(rvoxOnToggle);
        setupFader(rvoxGateSlider, rvoxGateLabel, "GATE", juce::Colour(0xff2dd4bf));
        setupFader(rvoxCompSlider, rvoxCompLabel, "COMP", juce::Colour(0xfff59e0b));
        setupFader(rvoxGainSlider, rvoxGainLabel, "GAIN", juce::Colour(0xff38bdf8));

        ozOnToggle.setButtonText("Enable iMaster"); addChildComponent(ozOnToggle);
        setupKnob(ozMaxSlider, ozMaxLabel, "MAXIMIZER", juce::Colour(0xff60a5fa)); setupKnob(ozWidthSlider, ozWidthLabel, "IMAGER", juce::Colour(0xff60a5fa));
        setupKnob(ozExciteSlider, ozExciteLabel, "EXCITER", juce::Colour(0xff60a5fa)); setupKnob(ozPunchSlider, ozPunchLabel, "BASS PUNCH", juce::Colour(0xff60a5fa));

        htOnToggle.setButtonText("Enable HalfBaked"); addChildComponent(htOnToggle);
        htLoopBox.addItemList({ "1/4 Note", "1/2 Note", "1 Bar" }, 1); addChildComponent(htLoopBox);
        setupKnob(htMixSlider, htMixLabel, "MIX", juce::Colour(0xfffbbf24));

        smOnToggle.setButtonText("Enable SuperPork"); addChildComponent(smOnToggle);
        setupKnob(smMixSlider, smMixLabel, "MIX", juce::Colour(0xffa78bfa)); setupKnob(smDelaySlider, smDelayLabel, "DELAY (ms)", juce::Colour(0xffa78bfa));
        setupKnob(smWarpSlider, smWarpLabel, "WARP", juce::Colour(0xffa78bfa)); setupKnob(smFbSlider, smFbLabel, "FEEDBACK", juce::Colour(0xffa78bfa));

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

        addChildComponent(instaMix); addChildComponent(candyCam);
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

        bypassToggle.setButtonText("Airplane Mode (Bypass)"); addChildComponent(bypassToggle);
        setupKnob(masterSlider, masterLabel, "MASTER (dB)", juce::Colour(0xff38bdf8));
        wallpaperBox.addItemList({ "Midnight", "Sunset", "Cyberpunk", "Emerald", "Vaporwave", "Custom Image" }, 1);
        wallpaperBox.setSelectedId(proc.wallpaperIdx + 1, juce::dontSendNotification);
        wallpaperBox.onChange = [this] { proc.wallpaperIdx = wallpaperBox.getSelectedId() - 1; repaint(); };
        addChildComponent(wallpaperBox);
        loadWallpaperBtn.setButtonText("Choose Custom Wallpaper"); loadWallpaperBtn.onClick = [this] { openPhotoChooser(true); }; addChildComponent(loadWallpaperBtn);
        addChildComponent(flappyGame); addChildComponent(snakeGame);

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

    ~PhoneVerbAudioProcessorEditor() override { setLookAndFeel(nullptr); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff050507));

        g.setColour(juce::Colour(0xff71717a));
        g.fillRoundedRectangle(6.0f, 130.0f, 5.0f, 34.0f, 2.0f);
        g.fillRoundedRectangle(6.0f, 185.0f, 5.0f, 58.0f, 2.0f);
        g.fillRoundedRectangle(6.0f, 255.0f, 5.0f, 58.0f, 2.0f);

        auto phone = juce::Rectangle<float>(12.0f, 10.0f, getWidth() - 24.0f, getHeight() - 20.0f);

        if (isLocked)
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b0f1a), phone.getTopLeft(), juce::Colour(0xff030407), phone.getBottomRight(), false));
            g.fillRoundedRectangle(phone, 44.0f);
            g.setColour(juce::Colour(0xff71717a)); g.drawRoundedRectangle(phone, 44.0f, 3.8f);
            g.setColour(juce::Colours::black); g.drawRoundedRectangle(phone.reduced(3.2f), 41.0f, 2.5f);

            g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            g.drawText(juce::Time::getCurrentTime().formatted("%A, %B %d"), phone.withTrimmedTop(64.0f).removeFromTop(24.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colours::white.withAlpha(0.95f)); g.setFont(juce::FontOptions(66.0f, juce::Font::bold));
            g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), phone.withTrimmedTop(86.0f).removeFromTop(76.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawText("AIRPLANE MODE  |  ALL FX BYPASSED", phone.withTrimmedTop(168.0f).removeFromTop(22.0f).toNearestInt(), juce::Justification::centred);

            auto drawNotif = [&](float y, const juce::String& app, const juce::String& ago, const juce::String& title, const juce::String& body, juce::Colour dotCol)
            {
                auto card = juce::Rectangle<float>(32.0f, y, getWidth() - 64.0f, 74.0f);
                g.setColour(juce::Colours::white.withAlpha(0.10f)); g.fillRoundedRectangle(card, 18.0f);
                g.setColour(juce::Colours::white.withAlpha(0.14f)); g.drawRoundedRectangle(card, 18.0f, 1.0f);
                g.setColour(dotCol); g.fillRoundedRectangle(card.getX() + 12.0f, card.getY() + 12.0f, 16.0f, 16.0f, 5.0f);
                g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
                g.drawText(app, static_cast<int>(card.getX() + 34), static_cast<int>(card.getY() + 11), 160, 16, juce::Justification::left);
                g.drawText(ago, static_cast<int>(card.getRight() - 74), static_cast<int>(card.getY() + 11), 62, 16, juce::Justification::right);
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                g.drawText(title, static_cast<int>(card.getX() + 14), static_cast<int>(card.getY() + 32), static_cast<int>(card.getWidth() - 28), 18, juce::Justification::left);
                g.setColour(juce::Colours::white.withAlpha(0.78f)); g.setFont(juce::FontOptions(11.5f));
                g.drawText(body, static_cast<int>(card.getX() + 14), static_cast<int>(card.getY() + 50), static_cast<int>(card.getWidth() - 28), 16, juce::Justification::left);
            };
            drawNotif(225.0f, "PORKCALL", "3m ago", "Missed Call: " + proc.callerName, "Try dialing 808, 420, 911, or 777", juce::Colour(0xff22c55e));
            drawNotif(312.0f, "FL STUDIO", "1m ago", "CPU Load at 99% (42 Underruns)", "Too many Soundgoodizers on Master Bus", juce::Colour(0xfff97316));
            drawNotif(399.0f, "INSTAMIX", "now", "Your mix needs more doomscrolling", "Scroll to 100/100 for maximum loudness", juce::Colour(0xffdd2a7b));

            g.setColour(juce::Colours::white.withAlpha(0.45f)); g.setFont(juce::FontOptions(12.0f));
            g.drawText("Click Side Power Button -> to Wake", phone.withTrimmedTop(660.0f).removeFromTop(26.0f).toNearestInt(), juce::Justification::centred);
            return;
        }

        if (screen == Home)
        {
            if (proc.wallpaperIdx == 5 && customWallpaper.isValid())
            {
                juce::Path clip; clip.addRoundedRectangle(phone, 44.0f);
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
                g.fillRoundedRectangle(phone, 44.0f);
            }
        }
        else
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff141824), phone.getTopLeft(), juce::Colour(0xff090b11), phone.getBottomRight(), false));
            g.fillRoundedRectangle(phone, 44.0f);

            if (screen != CallIncoming && screen != CallKeypad && screen != AppInsta && screen != AppFlappy && screen != AppSnake)
            {
                auto card = juce::Rectangle<float>(26.0f, 96.0f, getWidth() - 52.0f, getHeight() - 156.0f);
                g.setColour(juce::Colours::white.withAlpha(0.035f)); g.fillRoundedRectangle(card, 22.0f);
                g.setColour(juce::Colours::white.withAlpha(0.08f)); g.drawRoundedRectangle(card, 22.0f, 1.0f);
            }
        }

        g.setColour(juce::Colour(0xff71717a)); g.drawRoundedRectangle(phone, 44.0f, 3.8f);
        g.setColour(juce::Colours::black); g.drawRoundedRectangle(phone.reduced(3.2f), 41.0f, 2.5f);

        // Dynamic Island
        const bool bypassed = proc.apvts.getRawParameterValue("bypass")->load() > 0.5f;
        const bool hasAudio = std::max(proc.peakL.load(), proc.peakR.load()) > 0.01f;
        auto island = juce::Rectangle<float>(phone.getCentreX() - 58.0f, phone.getY() + 14.0f, 116.0f, 24.0f);
        g.setColour(juce::Colours::black); g.fillRoundedRectangle(island, 12.0f);
        g.setColour(juce::Colour(0xff1e293b)); g.fillEllipse(island.getRight() - 18.0f, island.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.4f)); g.fillEllipse(island.getRight() - 16.0f, island.getCentreY() - 2.0f, 3.0f, 3.0f);

        if (bypassed)
        {
            g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText("AIRPLANE", island.withTrimmedRight(18.0f).toNearestInt(), juce::Justification::centred);
        }
        else if (hasAudio)
        {
            g.setColour(juce::Colour(0xff22c55e)); g.fillEllipse(island.getX() + 10.0f, island.getCentreY() - 3.5f, 7.0f, 7.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f)); g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText("LIVE FX", island.withTrimmedLeft(12.0f).withTrimmedRight(16.0f).toNearestInt(), juce::Justification::centred);
        }

        // Status Bar
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), 36, 19, 60, 20, juce::Justification::left);
        for (int i = 0; i < 4; ++i)
        {
            const float bh = 4.0f + i * 2.5f;
            g.setColour(bypassed ? juce::Colours::white.withAlpha(0.25f) : juce::Colours::white);
            g.fillRoundedRectangle(getWidth() - 96.0f + i * 4.5f, 33.0f - bh, 3.0f, bh, 1.0f);
        }
        auto bat = juce::Rectangle<float>(getWidth() - 68.0f, 22.0f, 24.0f, 12.0f);
        g.setColour(juce::Colours::white.withAlpha(0.6f)); g.drawRoundedRectangle(bat, 3.0f, 1.2f);
        g.fillRect(bat.getRight() + 1.0f, bat.getCentreY() - 2.5f, 2.0f, 5.0f);
        g.setColour(juce::Colour(0xff22c55e)); g.fillRoundedRectangle(bat.reduced(2.0f), 1.5f);

        if (screen == Home)
        {
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.fillRoundedRectangle(24.0f, getHeight() - 142.0f, getWidth() - 48.0f, 94.0f, 28.0f);
        }
        else if (screen == CallKeypad)
        {
            drawHeader(g, "PorkCall Keypad");
            if (cheatStatus.isNotEmpty())
            {
                g.setColour(juce::Colour(0xff4ade80)); g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
                g.drawText(cheatStatus, 32, 112, getWidth() - 64, 38, juce::Justification::centred);
            }
            else
            {
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(30.0f, juce::Font::bold));
                g.drawText(dialedNumber.isEmpty() ? "808 / 420 / 911 / 777" : dialedNumber, 32, 112, getWidth() - 64, 38, juce::Justification::centred);
            }
        }
        else if (screen == CallIncoming || screen == CallAnswered || screen == CallDeclined)
        {
            const float cx = getWidth() * 0.5f, cy = (screen == CallIncoming) ? 225.0f : 148.0f, r = (screen == CallIncoming) ? 66.0f : 40.0f;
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
            drawHeader(g, "R-Pork Vocal Comp");
            float gr = juce::jlimit(0.0f, 24.0f, proc.rvoxGRDb.load());
            auto meter = juce::Rectangle<float>(44.0f, 152.0f, getWidth() - 88.0f, 22.0f);
            g.setColour(juce::Colour(0xff090b10)); g.fillRoundedRectangle(meter, 6.0f);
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
        else if (screen == AppSnake) drawHeader(g, "PorkSnake");
    }

    void resized() override
    {
        sidePowerBtn.setBounds(getWidth() - 10, 200, 9, 86);
        homeBarBtn.setBounds(getWidth() / 2 - 65, getHeight() - 28, 130, 6);

        const int w = 78, h = 92, sx = 34, dx = 86;
        appPhone.setBounds(sx, 86, w, h); appInsta.setBounds(sx + dx, 86, w, h); appEq.setBounds(sx + dx * 2, 86, w, h); appShp.setBounds(sx + dx * 3, 86, w, h);
        appRVox.setBounds(sx, 198, w, h); appOzone.setBounds(sx + dx, 198, w, h); appHalf.setBounds(sx + dx * 2, 198, w, h); appSuper.setBounds(sx + dx * 3, 198, w, h);
        appSat.setBounds(sx, 310, w, h); appBit.setBounds(sx + dx, 310, w, h); appDel.setBounds(sx + dx * 2, 310, w, h); appCandy.setBounds(sx + dx * 3, 310, w, h);

        appPresets.setBounds(sx, getHeight() - 138, w, h);
        appSettings.setBounds(sx + dx, getHeight() - 138, w, h);
        appFlappy.setBounds(sx + dx * 2, getHeight() - 138, w, h);
        appSnake.setBounds(sx + dx * 3, getHeight() - 138, w, h);

        instaMix.setBounds(28, 102, getWidth() - 56, 520);

        callerNameEditor.setBounds(44, 325, getWidth() - 88, 36);
        choosePhotoBtn.setBounds(42, 380, 74, 32); ringBtn.setBounds(122, 380, 82, 32);
        voicemailBtn.setBounds(210, 380, 78, 32); keypadOpenBtn.setBounds(294, 380, 70, 32);
        answerBtn.setBounds(72, 540, 92, 88); declineBtn.setBounds(242, 540, 92, 88);

        const int kw = 82, kh = 82, ksx = 66, ksy = 185;
        for (int i = 0; i < 12; ++i) dtmfKeys[i].setBounds(ksx + (i % 3) * 96, ksy + (i / 3) * 86, kw, kh);
        keypadBackBtn.setBounds(58, 565, 76, 36); keypadCallBtn.setBounds(getWidth() / 2 - 46, 540, 92, 88); keypadClearBtn.setBounds(getWidth() - 134, 565, 76, 36);

        wetLabel.setBounds(143, 210, 120, 20); wetSlider.setBounds(128, 230, 150, 150);
        sizeLabel.setBounds(40, 405, 100, 20); sizeSlider.setBounds(40, 425, 100, 100); dampLabel.setBounds(153, 405, 100, 20); dampSlider.setBounds(153, 425, 100, 100); widthLabel.setBounds(266, 405, 100, 20); widthSlider.setBounds(266, 425, 100, 100);
        dryLabel.setBounds(143, 220, 120, 20); drySlider.setBounds(128, 240, 150, 150); phoneFxToggle.setBounds(115, 435, 190, 32);
        hangUpBtn.setBounds(getWidth() / 2 - 46, 550, 92, 88);

        rvoxOnToggle.setBounds(115, 110, 190, 28);
        rvoxGateLabel.setBounds(55, 195, 80, 20); rvoxGateSlider.setBounds(55, 220, 80, 310);
        rvoxCompLabel.setBounds(163, 195, 80, 20); rvoxCompSlider.setBounds(163, 220, 80, 310);
        rvoxGainLabel.setBounds(271, 195, 80, 20); rvoxGainSlider.setBounds(271, 220, 80, 310);

        ozOnToggle.setBounds(120, 110, 180, 28);
        ozMaxLabel.setBounds(50, 175, 130, 20); ozMaxSlider.setBounds(50, 200, 130, 130); ozWidthLabel.setBounds(226, 175, 130, 20); ozWidthSlider.setBounds(226, 200, 130, 130);
        ozExciteLabel.setBounds(50, 375, 130, 20); ozExciteSlider.setBounds(50, 400, 130, 130); ozPunchLabel.setBounds(226, 375, 130, 20); ozPunchSlider.setBounds(226, 400, 130, 130);

        htOnToggle.setBounds(110, 115, 200, 28); htLoopBox.setBounds(115, 170, 176, 34);
        htMixLabel.setBounds(128, 255, 150, 20); htMixSlider.setBounds(128, 280, 150, 150);

        smOnToggle.setBounds(110, 110, 200, 28);
        smMixLabel.setBounds(50, 175, 130, 20); smMixSlider.setBounds(50, 200, 130, 130); smDelayLabel.setBounds(226, 175, 130, 20); smDelaySlider.setBounds(226, 200, 130, 130);
        smWarpLabel.setBounds(50, 375, 130, 20); smWarpSlider.setBounds(50, 400, 130, 130); smFbLabel.setBounds(226, 375, 130, 20); smFbSlider.setBounds(226, 400, 130, 130);

        satOnToggle.setBounds(120, 110, 180, 28); satModeBox.setBounds(128, 155, 150, 32);
        satDriveLabel.setBounds(50, 235, 130, 20); satDriveSlider.setBounds(50, 260, 130, 130); satMixLabel.setBounds(226, 235, 130, 20); satMixSlider.setBounds(226, 260, 130, 130);

        bitOnToggle.setBounds(120, 110, 180, 28);
        bitDepthLabel.setBounds(50, 190, 130, 20); bitDepthSlider.setBounds(50, 215, 130, 130); bitRateLabel.setBounds(226, 190, 130, 20); bitRateSlider.setBounds(226, 215, 130, 130); bitMixLabel.setBounds(138, 380, 130, 20); bitMixSlider.setBounds(138, 405, 130, 130);

        delOnToggle.setBounds(115, 110, 190, 28); delPpToggle.setBounds(138, 145, 150, 28);
        delTimeLabel.setBounds(50, 205, 130, 20); delTimeSlider.setBounds(50, 230, 130, 130); delFbLabel.setBounds(226, 205, 130, 20); delFbSlider.setBounds(226, 230, 130, 130); delMixLabel.setBounds(138, 395, 130, 20); delMixSlider.setBounds(138, 420, 130, 130);

        shpOnToggle.setBounds(110, 108, 200, 28); shaperGraph.setBounds(36, 146, getWidth() - 72, 210);
        shpPresetBox.setBounds(38, 372, 175, 32); shpRateBox.setBounds(230, 372, 134, 32);
        shpMixLabel.setBounds(138, 430, 130, 20); shpMixSlider.setBounds(138, 452, 130, 130);

        eqOnToggle.setBounds(110, 106, 200, 28); eqGraph.setBounds(36, 144, getWidth() - 72, 240); eqTypeBox.setBounds(128, 400, 150, 30);
        eqFreqLabel.setBounds(40, 455, 100, 20); eqFreqSlider.setBounds(40, 475, 100, 100); eqGainLabel.setBounds(153, 455, 100, 20); eqGainSlider.setBounds(153, 475, 100, 100); eqQLabel.setBounds(266, 455, 100, 20); eqQSlider.setBounds(266, 475, 100, 100);

        candyModeBox.setBounds(93, 112, 220, 32); candyCam.setBounds(36, 160, getWidth() - 72, 450);
        for (int i = 0; i < 6; ++i) factoryPresetBtns[i].setBounds(48, 120 + i * 54, getWidth() - 96, 42);
        savePresetBtn.setBounds(48, 470, 146, 44); loadPresetBtn.setBounds(212, 470, 146, 44); presetStatusLbl.setBounds(30, 535, getWidth() - 60, 26);

        bypassToggle.setBounds(82, 120, 250, 30); masterLabel.setBounds(138, 180, 130, 20); masterSlider.setBounds(138, 202, 130, 130);
        wallpaperBox.setBounds(83, 370, 240, 34); loadWallpaperBtn.setBounds(83, 425, 240, 38);
        flappyGame.setBounds(30, 105, getWidth() - 60, getHeight() - 165);
        snakeGame.setBounds(30, 105, getWidth() - 60, getHeight() - 165);
    }

private:
    void drawHeader(juce::Graphics& g, const juce::String& title)
    {
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(18.5f, juce::Font::bold));
        g.drawText(title, 28, 60, getWidth() - 56, 28, juce::Justification::centred);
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
        else if (screen == AppSnake) { snakeGame.tick(); }
        else repaint();
    }

    void setScreen(Screen s) { screen = s; updateVisibility(); if (s == AppSnake) snakeGame.grabKeyboardFocus(); }

    void updateVisibility()
    {
        const bool u = !isLocked; homeBarBtn.setVisible(u);
        auto show = [u](bool cond) { return u && cond; };

        const bool isHome = show(screen == Home), isInc = show(screen == CallIncoming), isAns = show(screen == CallAnswered);
        const bool isDec = show(screen == CallDeclined), isKey = show(screen == CallKeypad);
        const bool isInsta = show(screen == AppInsta), isEQ = show(screen == AppEQ), isRVox = show(screen == AppRVox), isOz = show(screen == AppOzone);
        const bool isHt = show(screen == AppHalf), isSm = show(screen == AppSuper), isSat = show(screen == AppSat), isBit = show(screen == AppBit);
        const bool isDel = show(screen == AppDel), isShp = show(screen == AppShp), isCandy = show(screen == AppCandy);
        const bool isPre = show(screen == AppPresets), isSet = show(screen == AppSettings), isFlap = show(screen == AppFlappy), isSnk = show(screen == AppSnake);

        appPhone.setVisible(isHome); appInsta.setVisible(isHome); appEq.setVisible(isHome); appShp.setVisible(isHome);
        appRVox.setVisible(isHome); appOzone.setVisible(isHome); appHalf.setVisible(isHome); appSuper.setVisible(isHome);
        appSat.setVisible(isHome); appBit.setVisible(isHome); appDel.setVisible(isHome); appCandy.setVisible(isHome);
        appPresets.setVisible(isHome); appSettings.setVisible(isHome); appFlappy.setVisible(isHome); appSnake.setVisible(isHome);

        instaMix.setVisible(isInsta);
        callerNameEditor.setVisible(isInc); choosePhotoBtn.setVisible(isInc); ringBtn.setVisible(isInc);
        voicemailBtn.setVisible(isInc); keypadOpenBtn.setVisible(isInc); answerBtn.setVisible(isInc); declineBtn.setVisible(isInc);

        for (auto& k : dtmfKeys) k.setVisible(isKey);
        keypadClearBtn.setVisible(isKey); keypadBackBtn.setVisible(isKey); keypadCallBtn.setVisible(isKey);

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
        flappyGame.setVisible(isFlap); snakeGame.setVisible(isSnk);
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

    StudioLookAndFeel studioLnf;
    PhoneVerbAudioProcessor& proc;
    Screen screen = CallIncoming;
    bool isLocked = false;
    float pulsePhase = 0.0f;
    juce::String dialedNumber, cheatStatus;
    juce::Image callerImage, customWallpaper;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::TextButton sidePowerBtn, homeBarBtn;
    AppIconButton appPhone, appInsta, appEq, appShp, appRVox, appOzone, appHalf, appSuper, appSat, appBit, appDel, appCandy, appPresets, appSettings, appFlappy, appSnake;
    InstaMixComponent instaMix;

    juce::TextEditor callerNameEditor;
    juce::TextButton choosePhotoBtn, ringBtn, voicemailBtn, keypadOpenBtn, keypadClearBtn, keypadBackBtn;
    CallCircleButton answerBtn, declineBtn, hangUpBtn, keypadCallBtn;
    std::array<DtmfKeyButton, 12> dtmfKeys;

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
    PorkSnakeGame snakeGame;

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
