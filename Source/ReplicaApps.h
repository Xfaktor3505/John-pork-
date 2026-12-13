#pragma once
#include "TrapQ4.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>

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
    double sfxTime = 0.0, ph1 = 0.0, ph2 = 0.0;
    double ringPh1 = 0.0, ringPh2 = 0.0, ringCad = 0.0;
    double dtmfF1 = 697.0, dtmfF2 = 1209.0;
    uint32_t rngState = 22222u;

    void trigger(int t) { pendingSfx.store(t, std::memory_order_release); }
    void triggerDtmf(int k) { pendingSfx.store(DtmfBase + juce::jlimit(0, 11, k), std::memory_order_release); }
    void reset() { activeSfx = None; sfxTime = ph1 = ph2 = ringPh1 = ringPh2 = ringCad = 0.0; }

    float nextNoise()
    {
        rngState = rngState * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<int32_t>(rngState)) / 2147483648.0f;
    }

    float nextSample(double sr)
    {
        if (sr <= 0.0) return 0.0f;
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;

        const int req = pendingSfx.exchange(None, std::memory_order_acq_rel);
        if (req != None)
        {
            activeSfx = req; sfxTime = ph1 = ph2 = 0.0;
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
            ringCad += 1.0 / sr;
            if (ringCad >= 2.8) ringCad -= 2.8;
            if (ringCad < 0.95)
            {
                ringPh1 += twoPi * 440.0 / sr; ringPh2 += twoPi * 480.0 / sr;
                const float mod = 0.85f + 0.15f * static_cast<float>(std::sin(twoPi * 20.0 * ringCad));
                out += 0.11f * mod * static_cast<float>(std::sin(ringPh1) + std::sin(ringPh2));
            }
        }

        if (activeSfx != None)
        {
            sfxTime += 1.0 / sr;
            if (activeSfx == Answer && sfxTime < 0.26)
            {
                ph1 += twoPi * (sfxTime < 0.11 ? 587.33 : 880.0) / sr;
                out += 0.22f * static_cast<float>(std::exp(-std::fmod(sfxTime, 0.11) * 18.0) * std::sin(ph1));
            }
            else if (activeSfx == Decline && sfxTime < 0.72)
            {
                if (std::fmod(sfxTime, 0.24) < 0.14)
                {
                    ph1 += twoPi * 480.0 / sr; ph2 += twoPi * 620.0 / sr;
                    out += 0.13f * static_cast<float>(std::sin(ph1) + std::sin(ph2));
                }
            }
            else if (activeSfx == HangUp && sfxTime < 0.36)
            {
                const double f = (sfxTime < 0.11) ? 659.25 : (sfxTime < 0.22 ? 493.88 : 369.99);
                ph1 += twoPi * f / sr;
                out += 0.22f * static_cast<float>(std::exp(-std::fmod(sfxTime, 0.11) * 16.0) * std::sin(ph1));
            }
            else if (activeSfx == Voicemail && sfxTime < 0.42)
            {
                const float env = (sfxTime < 0.01) ? static_cast<float>(sfxTime / 0.01)
                                : (sfxTime > 0.38 ? static_cast<float>((0.42 - sfxTime) / 0.04) : 1.0f);
                ph1 += twoPi * 1000.0 / sr;
                out += 0.18f * env * static_cast<float>(std::sin(ph1));
            }
            else if (activeSfx == CheatUnlock && sfxTime < 0.44)
            {
                static constexpr double ns[4] = { 523.25, 659.25, 783.99, 1046.5 };
                ph1 += twoPi * ns[juce::jlimit(0, 3, static_cast<int>(sfxTime / 0.11))] / sr;
                out += 0.22f * static_cast<float>(std::exp(-std::fmod(sfxTime, 0.11) * 14.0) * std::sin(ph1));
            }
            else if (activeSfx == FlappyFlap && sfxTime < 0.09)
            {
                ph1 += twoPi * (260.0 + (sfxTime / 0.09) * 420.0) / sr;
                out += 0.18f * static_cast<float>(std::exp(-sfxTime * 28.0) * std::sin(ph1));
            }
            else if (activeSfx == FlappyScore && sfxTime < 0.22)
            {
                ph1 += twoPi * (sfxTime < 0.08 ? 987.77 : 1318.51) / sr;
                out += 0.18f * static_cast<float>(std::exp(-std::fmod(sfxTime, 0.08) * 18.0) * std::sin(ph1));
            }
            else if (activeSfx == FlappyCrash && sfxTime < 0.28)
            {
                ph1 += twoPi * (170.0 * std::exp(-sfxTime * 6.0)) / sr;
                out += 0.24f * static_cast<float>(std::exp(-sfxTime * 11.0)) * (0.6f * static_cast<float>(std::sin(ph1)) + 0.4f * nextNoise());
            }
            else if (activeSfx >= DtmfBase && activeSfx < DtmfBase + 12 && sfxTime < 0.18)
            {
                ph1 += twoPi * dtmfF1 / sr; ph2 += twoPi * dtmfF2 / sr;
                out += 0.14f * static_cast<float>(std::sin(ph1) + std::sin(ph2));
            }
            else activeSfx = None;
        }
        return out;
    }
};

// ==============================================================================
// Machined Studio Hardware + iOS LookAndFeel
// ==============================================================================
class StudioLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float startAngle, float endAngle, juce::Slider& slider) override
    {
        auto b = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                        static_cast<float>(width), static_cast<float>(height)).reduced(5.0f);
        const float r = std::min(b.getWidth(), b.getHeight()) * 0.5f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float angle = startAngle + sliderPos * (endAngle - startAngle);
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);

        for (int i = 0; i < 11; ++i)
        {
            const float norm = static_cast<float>(i) / 10.0f;
            const float a = startAngle + norm * (endAngle - startAngle) - juce::MathConstants<float>::halfPi;
            const bool lit = norm <= sliderPos + 0.01f;
            g.setColour(lit ? accent.withAlpha(0.85f) : juce::Colours::white.withAlpha(0.15f));
            g.drawLine(cx + std::cos(a) * (r - 0.5f), cy + std::sin(a) * (r - 0.5f),
                       cx + std::cos(a) * (r - 4.0f), cy + std::sin(a) * (r - 4.0f), lit ? 1.6f : 1.0f);
        }

        const float trackR = r - 7.5f;
        juce::Path bg; bg.addCentredArc(cx, cy, trackR, trackR, 0.0f, startAngle, endAngle, true);
        g.setColour(juce::Colour(0xff07090e));
        g.strokePath(bg, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (sliderPos > 0.001f)
        {
            juce::Path val; val.addCentredArc(cx, cy, trackR, trackR, 0.0f, startAngle, angle, true);
            g.setColour(accent.withAlpha(0.30f));
            g.strokePath(val, juce::PathStrokeType(7.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(accent);
            g.strokePath(val, juce::PathStrokeType(3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float knobR = r * 0.66f;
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

        juce::Path ptr; ptr.addRoundedRectangle(-1.8f, -capR + 3.5f, 3.6f, capR * 0.58f, 1.8f);
        ptr.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
        g.setColour(accent); g.fillPath(ptr);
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
        const float top = static_cast<float>(y + 8), bot = static_cast<float>(y + height - 8);
        const auto accent = slider.findColour(juce::Slider::trackColourId);

        g.setColour(juce::Colours::white.withAlpha(0.20f));
        for (int i = 0; i <= 10; ++i)
        {
            const float ty = top + (bot - top) * (i / 10.0f);
            const float tw = (i % 5 == 0) ? 14.0f : 8.0f;
            g.drawHorizontalLine(static_cast<int>(ty), cx - 10.0f - tw, cx - 10.0f);
            g.drawHorizontalLine(static_cast<int>(ty), cx + 10.0f, cx + 10.0f + tw);
        }
        g.setColour(juce::Colour(0xff07090d));
        g.fillRoundedRectangle(cx - 4.5f, top, 9.0f, bot - top, 4.0f);
        g.setColour(accent.withAlpha(0.75f));
        g.fillRoundedRectangle(cx - 2.5f, sliderPos, 5.0f, std::max(0.0f, bot - sliderPos), 2.5f);

        auto cap = juce::Rectangle<float>(cx - 20.0f, sliderPos - 13.0f, 40.0f, 26.0f);
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.fillRoundedRectangle(cap.translated(0.0f, 3.0f), 4.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xffcbd5e1), cap.getTopLeft(),
                                               juce::Colour(0xff475569), cap.getBottomLeft(), false));
        g.fillRoundedRectangle(cap, 4.0f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRect(cap.getX() + 3.0f, cap.getCentreY() - 1.4f, cap.getWidth() - 6.0f, 2.8f);
        g.setColour(accent);
        g.fillRect(cap.getX() + 6.0f, cap.getCentreY() - 0.8f, cap.getWidth() - 12.0f, 1.6f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& btn, bool, bool) override
    {
        auto b = btn.getLocalBounds().toFloat();
        const bool on = btn.getToggleState();
        const float swW = 42.0f, swH = 22.0f;
        auto sw = juce::Rectangle<float>(b.getX() + 2.0f, b.getCentreY() - swH * 0.5f, swW, swH);

        g.setColour(on ? juce::Colour(0xff22c55e) : juce::Colour(0xff334155));
        g.fillRoundedRectangle(sw, swH * 0.5f);
        const float tr = swH - 4.0f;
        const float tx = on ? (sw.getRight() - tr - 2.0f) : (sw.getX() + 2.0f);
        g.setColour(juce::Colours::white); g.fillEllipse(tx, sw.getY() + 2.0f, tr, tr);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText(btn.getButtonText(), static_cast<int>(sw.getRight() + 8.0f), 0,
                   static_cast<int>(b.getWidth() - swW - 10.0f), static_cast<int>(b.getHeight()), juce::Justification::centredLeft);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& btn, const juce::Colour& bg, bool hover, bool down) override
    {
        auto r = btn.getLocalBounds().toFloat().reduced(1.0f);
        auto c = down ? bg.darker(0.2f) : (hover ? bg.brighter(0.12f) : bg);
        g.setGradientFill(juce::ColourGradient(c.brighter(0.1f), r.getTopLeft(), c.darker(0.15f), r.getBottomLeft(), false));
        g.fillRoundedRectangle(r, 10.0f);
        g.setColour(juce::Colours::white.withAlpha(0.16f)); g.drawRoundedRectangle(r, 10.0f, 1.0f);
    }

    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        auto r = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)).reduced(1.0f);
        g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(r, 8.0f);
        g.setColour(juce::Colour(0xff475569)); g.drawRoundedRectangle(r, 8.0f, 1.0f);
        juce::Path arrow;
        const float ax = w - 15.0f, ay = h * 0.5f;
        arrow.startNewSubPath(ax - 4.0f, ay - 2.0f); arrow.lineTo(ax, ay + 3.0f); arrow.lineTo(ax + 4.0f, ay - 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.85f)); g.strokePath(arrow, juce::PathStrokeType(1.8f));
    }
};

// ==============================================================================
// 1. R-Pork (Waves R-Vox Replica)
// ==============================================================================
class RVoxReplicaApp : public juce::Component
{
public:
    RVoxReplicaApp(juce::AudioProcessorValueTreeState& state,
                   std::function<float()> getGR,
                   std::function<std::pair<float, float>()> getPeaks)
        : apvts(state), fetchGR(std::move(getGR)), fetchPeaks(std::move(getPeaks))
    {
        onToggle.setButtonText("POWER");
        addAndMakeVisible(onToggle);

        auto setupFader = [this](juce::Slider& s, juce::Colour col)
        {
            s.setSliderStyle(juce::Slider::LinearVertical);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
            s.setColour(juce::Slider::trackColourId, col);
            addAndMakeVisible(s);
        };
        setupFader(gateSlider, juce::Colour(0xff38bdf8));
        setupFader(compSlider, juce::Colour(0xfff59e0b));
        setupFader(gainSlider, juce::Colour(0xff22c55e));

        onAtt   = std::make_unique<ButtonAtt>(apvts, "rvox_on", onToggle);
        gateAtt = std::make_unique<SliderAtt>(apvts, "rvox_gate", gateSlider);
        compAtt = std::make_unique<SliderAtt>(apvts, "rvox_comp", compSlider);
        gainAtt = std::make_unique<SliderAtt>(apvts, "rvox_gain", gainSlider);
    }

    void tick() { repaint(); }

    void resized() override
    {
        onToggle.setBounds(14, 12, 120, 26);
        gateSlider.setBounds(20, 125, 76, 330);
        compSlider.setBounds(132, 125, 76, 330);
        gainSlider.setBounds(252, 125, 76, 330);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        // Brushed Waves Metallic Grey-Blue Faceplate
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a424e), b.getTopLeft(),
                                               juce::Colour(0xff1e242d), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawRoundedRectangle(b, 18.0f, 1.4f);

        // Waves-Style Header Banner
        g.setColour(juce::Colour(0xff11161d));
        g.fillRoundedRectangle(12.0f, 44.0f, b.getWidth() - 24.0f, 46.0f, 8.0f);
        g.setColour(juce::Colour(0xff94a3b8)); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("TRAPWAVES", 22, 50, 120, 14, juce::Justification::left);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
        g.drawText("Renaissance Pork", 22, 62, 220, 22, juce::Justification::left);
        g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText("R-VOX", static_cast<int>(b.getRight() - 80), 58, 60, 20, juce::Justification::right);

        // Column Titles
        g.setColour(juce::Colour(0xffe2e8f0)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText("GATE", 20, 102, 76, 18, juce::Justification::centred);
        g.drawText("COMP", 132, 102, 76, 18, juce::Justification::centred);
        g.drawText("GAIN", 252, 102, 76, 18, juce::Justification::centred);

        // Iconic Amber Downward Gain Reduction Meter between COMP & GAIN
        auto grRect = juce::Rectangle<float>(218.0f, 134.0f, 22.0f, 290.0f);
        g.setColour(juce::Colour(0xff0b0e14)); g.fillRoundedRectangle(grRect, 4.0f);
        const float grDb = juce::jlimit(0.0f, 24.0f, fetchGR ? fetchGR() : 0.0f);
        const float grH = (grDb / 24.0f) * grRect.getHeight();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff59e0b), grRect.getTopLeft(),
                                               juce::Colour(0xffef4444), grRect.getBottomLeft(), false));
        g.fillRoundedRectangle(grRect.withHeight(grH), 4.0f);
        g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("-" + juce::String(grDb, 1), 208, 432, 42, 16, juce::Justification::centred);

        // Input Energy Meter between GATE & COMP
        auto inRect = juce::Rectangle<float>(104.0f, 134.0f, 18.0f, 290.0f);
        g.setColour(juce::Colour(0xff0b0e14)); g.fillRoundedRectangle(inRect, 4.0f);
        auto [pL, pR] = fetchPeaks ? fetchPeaks() : std::make_pair(0.0f, 0.0f);
        const float pk = std::max(pL, pR);
        const float norm = juce::jlimit(0.0f, 1.0f, (juce::Decibels::gainToDecibels(std::max(1e-4f, pk)) + 54.0f) / 54.0f);
        const float inH = norm * inRect.getHeight();
        g.setColour(juce::Colour(0xff22c55e));
        g.fillRoundedRectangle(inRect.withTop(inRect.getBottom() - inH), 4.0f);
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    std::function<float()> fetchGR;
    std::function<std::pair<float, float>()> fetchPeaks;
    juce::ToggleButton onToggle;
    juce::Slider gateSlider, compSlider, gainSlider;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAtt> onAtt;
    std::unique_ptr<SliderAtt> gateAtt, compAtt, gainAtt;
};

// ==============================================================================
// 2. iMaster (iZotope Ozone Replica)
// ==============================================================================
class OzoneReplicaApp : public juce::Component
{
public:
    OzoneReplicaApp(juce::AudioProcessorValueTreeState& state,
                    std::function<void(float*, float*)> getStereoScope)
        : apvts(state), fetchScope(std::move(getStereoScope))
    {
        bufL.fill(0.0f); bufR.fill(0.0f);
        onToggle.setButtonText("MASTER CHAIN ON");
        addAndMakeVisible(onToggle);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            s.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xff38bdf8));
            addAndMakeVisible(s);
            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            l.setColour(juce::Label::textColourId, juce::Colour(0xff93c5fd));
            addAndMakeVisible(l);
        };
        setupKnob(maxSlider, maxLbl, "MAXIMIZER (dB)");
        setupKnob(widthSlider, widthLbl, "IMAGER WIDTH");
        setupKnob(exciteSlider, exciteLbl, "EXCITER");
        setupKnob(punchSlider, punchLbl, "LOW END PUNCH");

        onAtt     = std::make_unique<ButtonAtt>(apvts, "oz_on", onToggle);
        maxAtt    = std::make_unique<SliderAtt>(apvts, "oz_max", maxSlider);
        widthAtt  = std::make_unique<SliderAtt>(apvts, "oz_width", widthSlider);
        exciteAtt = std::make_unique<SliderAtt>(apvts, "oz_excite", exciteSlider);
        punchAtt  = std::make_unique<SliderAtt>(apvts, "oz_punch", punchSlider);
    }

    void tick()
    {
        if (fetchScope) fetchScope(bufL.data(), bufR.data());
        repaint();
    }

    void resized() override
    {
        onToggle.setBounds(14, 12, 180, 26);
        maxLbl.setBounds(24, 240, 140, 18); maxSlider.setBounds(34, 260, 120, 118);
        widthLbl.setBounds(184, 240, 140, 18); widthSlider.setBounds(194, 260, 120, 118);
        exciteLbl.setBounds(24, 392, 140, 18); exciteSlider.setBounds(34, 412, 120, 118);
        punchLbl.setBounds(184, 392, 140, 18); punchSlider.setBounds(194, 412, 120, 118);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff19212e), b.getTopLeft(),
                                               juce::Colour(0xff0d121a), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.25f));
        g.drawRoundedRectangle(b, 18.0f, 1.2f);

        // Ozone Header + Modular Signal Chain Strip
        g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("iMaster 11", static_cast<int>(b.getRight() - 104), 14, 90, 22, juce::Justification::right);

        const char* mods[4] = { "LOW END", "EXCITER", "IMAGER", "MAXIMIZER" };
        for (int i = 0; i < 4; ++i)
        {
            auto pill = juce::Rectangle<float>(12.0f + i * 82.0f, 48.0f, 76.0f, 24.0f);
            g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(pill, 6.0f);
            g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.6f)); g.drawRoundedRectangle(pill, 6.0f, 1.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText(mods[i], pill.toNearestInt(), juce::Justification::centred);
        }

        // Ozone Stereo Imager Polar Vectorscope
        auto scope = juce::Rectangle<float>(16.0f, 84.0f, b.getWidth() - 32.0f, 142.0f);
        g.setColour(juce::Colour(0xff090d14)); g.fillRoundedRectangle(scope, 12.0f);
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.20f)); g.drawRoundedRectangle(scope, 12.0f, 1.0f);

        const float cx = scope.getCentreX(), cy = scope.getBottom() - 14.0f, rad = 104.0f;
        juce::Path fan; fan.addArc(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, -0.82f, 0.82f, true);
        g.setColour(juce::Colours::white.withAlpha(0.12f)); g.strokePath(fan, juce::PathStrokeType(1.0f));
        g.drawLine(cx, cy, cx - rad * 0.72f, cy - rad * 0.72f, 1.0f);
        g.drawLine(cx, cy, cx + rad * 0.72f, cy - rad * 0.72f, 1.0f);

        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.75f));
        for (int i = 0; i < TrapFFT1024::N; i += 4)
        {
            const float x = cx + (bufL[i] - bufR[i]) * 0.65f * rad;
            const float y = cy - std::abs(bufL[i] + bufR[i]) * 0.65f * rad;
            g.fillEllipse(x - 1.4f, y - 1.4f, 2.8f, 2.8f);
        }
        g.setColour(juce::Colours::white.withAlpha(0.55f)); g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText("STEREO IMAGER POLAR SCOPE", scope.withHeight(18.0f).toNearestInt(), juce::Justification::centred);
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    std::function<void(float*, float*)> fetchScope;
    std::array<float, TrapFFT1024::N> bufL, bufR;
    juce::ToggleButton onToggle;
    juce::Slider maxSlider, widthSlider, exciteSlider, punchSlider;
    juce::Label maxLbl, widthLbl, exciteLbl, punchLbl;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAtt> onAtt;
    std::unique_ptr<SliderAtt> maxAtt, widthAtt, exciteAtt, punchAtt;
};

// ==============================================================================
// 3. HalfBaked (Cableguys HalfTime Replica)
// ==============================================================================
class HalfTimeReplicaApp : public juce::Component
{
public:
    explicit HalfTimeReplicaApp(juce::AudioProcessorValueTreeState& state) : apvts(state)
    {
        powerBtn.setButtonText("POWER");
        powerBtn.setClickingTogglesState(true);
        powerBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff06b6d4));
        powerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        addAndMakeVisible(powerBtn);

        mixSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        mixSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 20);
        mixSlider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xff22d3ee));
        addAndMakeVisible(mixSlider);

        const char* loops[3] = { "1/4", "1/2", "1 BAR" };
        for (int i = 0; i < 3; ++i)
        {
            loopBtns[i].setButtonText(loops[i]);
            loopBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
            loopBtns[i].onClick = [this, i]
            {
                if (auto* p = apvts.getParameter("ht_loop"))
                    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(i)));
                repaint();
            };
            addAndMakeVisible(loopBtns[i]);
        }

        onAtt  = std::make_unique<ButtonAtt>(apvts, "ht_on", powerBtn);
        mixAtt = std::make_unique<SliderAtt>(apvts, "ht_mix", mixSlider);
    }

    void tick() { phase = std::fmod(phase + 0.04f, 6.283185f); repaint(); }

    void resized() override
    {
        powerBtn.setBounds(getWidth() / 2 - 58, 72, 116, 32);
        mixSlider.setBounds(getWidth() / 2 - 90, 145, 180, 180);
        for (int i = 0; i < 3; ++i)
            loopBtns[i].setBounds(34 + i * 96, 372, 86, 36);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff181c24), b.getTopLeft(),
                                               juce::Colour(0xff0b0e13), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colour(0xff22d3ee).withAlpha(0.32f));
        g.drawRoundedRectangle(b, 18.0f, 1.4f);

        // Cableguys Branding
        g.setColour(juce::Colour(0xff22d3ee)); g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        g.drawText("HalfBaked", 16, 18, getWidth() - 32, 30, juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(0.55f)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("0.5x HALF-SPEED TIME ENGINE", 16, 46, getWidth() - 32, 16, juce::Justification::centred);

        // Highlight active loop pill
        const int activeLoop = static_cast<int>(apvts.getRawParameterValue("ht_loop")->load());
        for (int i = 0; i < 3; ++i)
            loopBtns[i].setColour(juce::TextButton::buttonColourId, i == activeLoop ? juce::Colour(0xff0891b2) : juce::Colour(0xff1e293b));

        g.setColour(juce::Colour(0xff94a3b8)); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("LOOP LENGTH", 16, 348, getWidth() - 32, 18, juce::Justification::centred);

        // Half-speed visual waveform
        auto waveBox = juce::Rectangle<float>(24.0f, 430.0f, b.getWidth() - 48.0f, 88.0f);
        g.setColour(juce::Colour(0xff070a0f)); g.fillRoundedRectangle(waveBox, 12.0f);
        g.setColour(juce::Colour(0xff22d3ee).withAlpha(0.25f)); g.drawRoundedRectangle(waveBox, 12.0f, 1.0f);

        const bool on = apvts.getRawParameterValue("ht_on")->load() > 0.5f;
        juce::Path orig, slowed;
        for (int x = 0; x <= 60; ++x)
        {
            const float nx = static_cast<float>(x) / 60.0f;
            const float px = waveBox.getX() + 8.0f + nx * (waveBox.getWidth() - 16.0f);
            const float y1 = waveBox.getCentreY() + std::sin(nx * 18.0f + phase * 2.0f) * 24.0f;
            const float y2 = waveBox.getCentreY() + std::sin(nx * 9.0f + phase) * 28.0f;
            if (x == 0) { orig.startNewSubPath(px, y1); slowed.startNewSubPath(px, y2); }
            else { orig.lineTo(px, y1); slowed.lineTo(px, y2); }
        }
        g.setColour(juce::Colours::white.withAlpha(0.18f)); g.strokePath(orig, juce::PathStrokeType(1.4f));
        g.setColour(on ? juce::Colour(0xff22d3ee) : juce::Colour(0xff475569));
        g.strokePath(slowed, juce::PathStrokeType(2.4f));
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    juce::TextButton powerBtn;
    std::array<juce::TextButton, 3> loopBtns;
    juce::Slider mixSlider;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAtt> onAtt;
    std::unique_ptr<SliderAtt> mixAtt;
    float phase = 0.0f;
};

// ==============================================================================
// 4. SuperPork (Valhalla Supermassive Flat Matte Blue Replica)
// ==============================================================================
class ValhallaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float startAngle, float endAngle, juce::Slider&) override
    {
        auto b = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                        static_cast<float>(width), static_cast<float>(height)).reduced(6.0f);
        const float r = std::min(b.getWidth(), b.getHeight()) * 0.5f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float angle = startAngle + sliderPos * (endAngle - startAngle);

        // Flat Valhalla DSP circle + crisp white value arc
        g.setColour(juce::Colour(0xff1c2d40));
        g.fillEllipse(cx - r * 0.78f, cy - r * 0.78f, r * 1.56f, r * 1.56f);

        juce::Path bg; bg.addCentredArc(cx, cy, r - 2.0f, r - 2.0f, 0.0f, startAngle, endAngle, true);
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.strokePath(bg, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path arc; arc.addCentredArc(cx, cy, r - 2.0f, r - 2.0f, 0.0f, startAngle, angle, true);
        g.setColour(juce::Colours::white);
        g.strokePath(arc, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path ptr; ptr.addRoundedRectangle(-1.8f, -r * 0.74f, 3.6f, r * 0.45f, 1.5f);
        ptr.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
        g.setColour(juce::Colours::white); g.fillPath(ptr);
    }
};

class SupermassiveReplicaApp : public juce::Component
{
public:
    explicit SupermassiveReplicaApp(juce::AudioProcessorValueTreeState& state) : apvts(state)
    {
        setLookAndFeel(&valLnf);

        onToggle.setButtonText("ENGAGE CLOUD");
        addAndMakeVisible(onToggle);

        modeBox.addItemList({ "Gemini", "Hydra", "Andromeda" }, 1);
        addAndMakeVisible(modeBox);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            addAndMakeVisible(s);
            l.setText(name, juce::dontSendNotification);
            l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            l.setColour(juce::Label::textColourId, juce::Colours::white);
            addAndMakeVisible(l);
        };
        setupKnob(mixSlider, mixLbl, "MIX");
        setupKnob(delaySlider, delayLbl, "DELAY (ms)");
        setupKnob(warpSlider, warpLbl, "WARP");
        setupKnob(fbSlider, fbLbl, "FEEDBACK");

        onAtt    = std::make_unique<ButtonAtt>(apvts, "sm_on", onToggle);
        modeAtt  = std::make_unique<ComboAtt>(apvts, "sm_mode", modeBox);
        mixAtt   = std::make_unique<SliderAtt>(apvts, "sm_mix", mixSlider);
        delayAtt = std::make_unique<SliderAtt>(apvts, "sm_delay", delaySlider);
        warpAtt  = std::make_unique<SliderAtt>(apvts, "sm_warp", warpSlider);
        fbAtt    = std::make_unique<SliderAtt>(apvts, "sm_fb", fbSlider);
    }

    ~SupermassiveReplicaApp() override { setLookAndFeel(nullptr); }

    void resized() override
    {
        onToggle.setBounds(18, 86, 150, 26);
        modeBox.setBounds(182, 84, 144, 30);

        mixLbl.setBounds(24, 145, 140, 18); mixSlider.setBounds(34, 168, 120, 120);
        delayLbl.setBounds(184, 145, 140, 18); delaySlider.setBounds(194, 168, 120, 120);
        warpLbl.setBounds(24, 325, 140, 18); warpSlider.setBounds(34, 348, 120, 120);
        fbLbl.setBounds(184, 325, 140, 18); fbSlider.setBounds(194, 348, 120, 120);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        // Iconic Flat Matte Valhalla Slate Blue
        g.setColour(juce::Colour(0xff263c54));
        g.fillRoundedRectangle(b, 18.0f);
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.drawRoundedRectangle(b, 18.0f, 1.2f);

        g.setColour(juce::Colour(0xff1d2f42));
        g.fillRoundedRectangle(b.withHeight(70.0f), 18.0f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(23.0f, juce::Font::bold));
        g.drawText("VALHALLA SUPERPORK", 16, 16, getWidth() - 32, 28, juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(0.65f));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("MASSIVE MODULATED DELAY & REVERB CLOUD", 16, 44, getWidth() - 32, 16, juce::Justification::centred);

        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawHorizontalLine(128, 20.0f, b.getWidth() - 20.0f);
        g.drawHorizontalLine(308, 20.0f, b.getWidth() - 20.0f);
    }

private:
    ValhallaLookAndFeel valLnf;
    juce::AudioProcessorValueTreeState& apvts;
    juce::ToggleButton onToggle;
    juce::ComboBox modeBox;
    juce::Slider mixSlider, delaySlider, warpSlider, fbSlider;
    juce::Label mixLbl, delayLbl, warpLbl, fbLbl;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<ButtonAtt> onAtt;
    std::unique_ptr<ComboAtt> modeAtt;
    std::unique_ptr<SliderAtt> mixAtt, delayAtt, warpAtt, fbAtt;
};

// ==============================================================================
// 5. BeatBender (ShaperBox / Gross Beat Drawable Envelope)
// ==============================================================================
class ShaperGraphComponent : public juce::Component
{
public:
    ShaperGraphComponent(std::array<std::atomic<float>, 64>& curveRef, std::atomic<float>& phaseRef)
        : curve(curveRef), phase(phaseRef) {}

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b0f19)); g.fillRoundedRectangle(b, 14.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(b, 14.0f, 1.0f);

        g.setColour(juce::Colours::white.withAlpha(0.08f));
        for (int i = 1; i < 4; ++i)
            g.drawVerticalLine(static_cast<int>(b.getX() + b.getWidth() * (i / 4.0f)), b.getY(), b.getBottom());
        g.drawHorizontalLine(static_cast<int>(b.getCentreY()), b.getX(), b.getRight());

        juce::Path p;
        for (int i = 0; i < 64; ++i)
        {
            const float x = b.getX() + (static_cast<float>(i) / 63.0f) * b.getWidth();
            const float y = b.getBottom() - 8.0f - curve[i].load(std::memory_order_relaxed) * (b.getHeight() - 16.0f);
            if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        juce::Path fill = p; fill.lineTo(b.getRight(), b.getBottom()); fill.lineTo(b.getX(), b.getBottom()); fill.closeSubPath();
        g.setColour(juce::Colour(0xfff472b6).withAlpha(0.22f)); g.fillPath(fill);
        g.setColour(juce::Colour(0xfff472b6)); g.strokePath(p, juce::PathStrokeType(2.5f));
        g.setColour(juce::Colours::white.withAlpha(0.88f));
        g.drawVerticalLine(static_cast<int>(b.getX() + phase.load() * b.getWidth()), b.getY() + 4.0f, b.getBottom() - 4.0f);
    }

    void mouseDown(const juce::MouseEvent& e) override { lastIdx = -1; drawAt(e.position); }
    void mouseDrag(const juce::MouseEvent& e) override { drawAt(e.position); }
    void mouseUp(const juce::MouseEvent&) override { lastIdx = -1; }

private:
    void drawAt(juce::Point<float> pt)
    {
        auto b = getLocalBounds().toFloat();
        const float nx = juce::jlimit(0.0f, 1.0f, (pt.x - b.getX()) / b.getWidth());
        const float v = juce::jlimit(0.0f, 1.0f, (b.getBottom() - 8.0f - pt.y) / (b.getHeight() - 16.0f));
        const int idx = juce::jlimit(0, 63, static_cast<int>(std::round(nx * 63.0f)));
        if (lastIdx >= 0 && lastIdx != idx)
        {
            const int step = (idx > lastIdx) ? 1 : -1, dist = std::abs(idx - lastIdx);
            for (int k = 0; k <= dist; ++k)
                curve[lastIdx + k * step].store(lastVal + (static_cast<float>(k) / dist) * (v - lastVal), std::memory_order_relaxed);
        }
        else curve[idx].store(v, std::memory_order_relaxed);
        lastIdx = idx; lastVal = v; repaint();
    }

    std::array<std::atomic<float>, 64>& curve;
    std::atomic<float>& phase;
    int lastIdx = -1; float lastVal = 1.0f;
};

// ==============================================================================
// 6. CandyCam (FL Studio Wave Candy Visualizer)
// ==============================================================================
class CandyCamComponent : public juce::Component
{
public:
    CandyCamComponent(std::function<void(float*, float*)> getScope,
                      std::function<std::pair<float, float>()> getPeaks,
                      std::function<double()> getSR)
        : fetchScope(std::move(getScope)), fetchPeaks(std::move(getPeaks)), fetchSR(std::move(getSR))
    {
        bufL.fill(0.0f); bufR.fill(0.0f); smoothedDb.fill(-90.0f);
    }

    int mode = 0;

    void tick()
    {
        if (fetchScope) fetchScope(bufL.data(), bufR.data());
        if (mode == 2)
        {
            float mono[TrapFFT1024::N], magDb[TrapFFT1024::N / 2];
            for (int i = 0; i < TrapFFT1024::N; ++i) mono[i] = 0.5f * (bufL[i] + bufR[i]);
            TrapFFT1024::computeMagnitudes(mono, magDb, fetchSR ? fetchSR() : 44100.0, false);
            for (int i = 0; i < TrapFFT1024::N / 2; ++i) smoothedDb[i] = smoothedDb[i] * 0.72f + magDb[i] * 0.28f;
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
            juce::Path w;
            for (int i = 0; i < TrapFFT1024::N; i += 2)
            {
                const float x = b.getX() + (static_cast<float>(i) / (TrapFFT1024::N - 1)) * b.getWidth();
                const float y = b.getCentreY() - juce::jlimit(-1.0f, 1.0f, bufL[i]) * (b.getHeight() * 0.44f);
                if (i == 0) w.startNewSubPath(x, y); else w.lineTo(x, y);
            }
            g.setColour(juce::Colour(0xff22d3ee)); g.strokePath(w, juce::PathStrokeType(2.2f));
        }
        else if (mode == 1)
        {
            const float cx = b.getCentreX(), cy = b.getCentreY(), rad = std::min(b.getWidth(), b.getHeight()) * 0.42f;
            g.setColour(juce::Colour(0xfff472b6).withAlpha(0.75f));
            for (int i = 0; i < TrapFFT1024::N; i += 3)
                g.fillEllipse(cx + (bufL[i] - bufR[i]) * 0.7f * rad - 1.5f, cy - (bufL[i] + bufR[i]) * 0.7f * rad - 1.5f, 3.0f, 3.0f);
        }
        else if (mode == 2)
        {
            const int bars = 32; const float bw = (b.getWidth() - 24.0f) / bars;
            for (int i = 0; i < bars; ++i)
            {
                const int bin = juce::jlimit(1, TrapFFT1024::N / 2 - 1, static_cast<int>(std::pow(1.19, i)));
                const float h = juce::jlimit(0.0f, 1.0f, (smoothedDb[bin] + 84.0f) / 84.0f) * (b.getHeight() - 24.0f);
                g.setColour(juce::Colour::fromHSV(0.55f + 0.35f * (static_cast<float>(i) / bars), 0.85f, 0.95f, 0.9f));
                g.fillRoundedRectangle(b.getX() + 12.0f + i * bw, b.getBottom() - 12.0f - h, bw - 3.0f, h, 3.0f);
            }
        }
        else
        {
            auto [pL, pR] = fetchPeaks ? fetchPeaks() : std::make_pair(0.0f, 0.0f);
            const float nL = juce::jlimit(0.0f, 1.0f, (juce::Decibels::gainToDecibels(std::max(1e-4f, pL)) + 60.0f) / 60.0f);
            const float nR = juce::jlimit(0.0f, 1.0f, (juce::Decibels::gainToDecibels(std::max(1e-4f, pR)) + 60.0f) / 60.0f);
            const float maxH = b.getHeight() - 40.0f;
            auto drawBar = [&](float x, float norm)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff22c55e), x, b.getBottom() - 20.0f,
                                                       juce::Colour(0xfff97316), x, b.getY() + 20.0f, false));
                g.fillRoundedRectangle(x, b.getY() + 20.0f + maxH * (1.0f - norm), 58.0f, maxH * norm, 8.0f);
            };
            drawBar(b.getCentreX() - 75.0f, nL);
            drawBar(b.getCentreX() + 17.0f, nR);
        }
    }

private:
    std::function<void(float*, float*)> fetchScope;
    std::function<std::pair<float, float>()> fetchPeaks;
    std::function<double()> fetchSR;
    std::array<float, TrapFFT1024::N> bufL, bufR;
    std::array<float, TrapFFT1024::N / 2> smoothedDb;
};

// ==============================================================================
// 7. FlappyPork & PorkSnake Arcade Mini-Games
// ==============================================================================
class FlappyPorkGame : public juce::Component
{
public:
    explicit FlappyPorkGame(PhoneSfxSynth& sfxRef) : sfx(sfxRef) { resetGame(); }

    void resetGame() { birdY = 210.0f; birdVel = 0.0f; pipeX = 350.0f; pipeGapY = 195.0f; score = 0; gameOver = false; started = false; passedPipe = false; }

    void tick()
    {
        if (!gameOver) { scrollOffset = std::fmod(scrollOffset + 2.8f, 32.0f); cloudOffset = std::fmod(cloudOffset + 0.55f, 380.0f); wingPhase += 0.45f; }
        if (!started || gameOver) { repaint(); return; }
        birdVel += 0.52f; birdY += birdVel; pipeX -= 3.6f;
        if (!passedPipe && pipeX + 52.0f < 85.0f) { passedPipe = true; if (++score > highScore) highScore = score; sfx.trigger(PhoneSfxSynth::FlappyScore); }
        if (pipeX < -64.0f) { pipeX = static_cast<float>(getWidth()) + 24.0f; pipeGapY = 105.0f + juce::Random::getSystemRandom().nextFloat() * (getHeight() - 255.0f); passedPipe = false; }
        const float groundY = static_cast<float>(getHeight()) - 46.0f;
        if (birdY < 16.0f || birdY > groundY - 14.0f || (98.0f > pipeX && 72.0f < pipeX + 52.0f && (birdY - 12.0f < pipeGapY - 64.0f || birdY + 12.0f > pipeGapY + 64.0f)))
        {
            gameOver = true; sfx.trigger(PhoneSfxSynth::FlappyCrash);
        }
        repaint();
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        if (gameOver) resetGame();
        started = true; birdVel = -8.0f; sfx.trigger(PhoneSfxSynth::FlappyFlap); repaint();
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
        const int bH[9] = { 55, 85, 42, 105, 68, 92, 48, 76, 60 };
        for (int i = 0; i < 9; ++i) g.fillRect(i * 42.0f, groundY - bH[i], 38.0f, static_cast<float>(bH[i]));

        auto drawPipe = [&](float x, float y, float w, float h, bool isTop)
        {
            if (h <= 0.0f) return;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4ade80), x, y, juce::Colour(0xff15803d), x + w, y, false));
            g.fillRect(x, y, w, h); g.setColour(juce::Colour(0xff052e16)); g.drawRect(x, y, w, h, 1.8f);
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
    PhoneSfxSynth& sfx;
    float birdY = 210.0f, birdVel = 0.0f, pipeX = 350.0f, pipeGapY = 195.0f, scrollOffset = 0.0f, cloudOffset = 0.0f, wingPhase = 0.0f;
    int score = 0, highScore = 0; bool started = false, gameOver = false, passedPipe = false;
};

class PorkSnakeGame : public juce::Component
{
public:
    explicit PorkSnakeGame(PhoneSfxSynth& sfxRef) : sfx(sfxRef)
    {
        setWantsKeyboardFocus(true);
        auto setupDir = [this](juce::TextButton& b, const juce::String& txt, int dx, int dy)
        {
            b.setButtonText(txt); b.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
            b.onClick = [this, dx, dy] { setDirection(dx, dy); }; addAndMakeVisible(b);
        };
        setupDir(upBtn, "UP", 0, -1); setupDir(downBtn, "DOWN", 0, 1);
        setupDir(leftBtn, "LEFT", -1, 0); setupDir(rightBtn, "RIGHT", 1, 0);
        resetGame();
    }

    void resetGame()
    {
        snake.clear(); snake.push_back({ 7, 7 }); snake.push_back({ 6, 7 }); snake.push_back({ 5, 7 });
        dirX = 1; dirY = 0; nextDirX = 1; nextDirY = 0; score = 0; gameOver = false; tickDiv = 0;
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
        if (gameOver || ++tickDiv < 4) return;
        tickDiv = 0; dirX = nextDirX; dirY = nextDirY;
        auto head = snake.front(); head.x += dirX; head.y += dirY;
        if (head.x < 0 || head.x >= cols || head.y < 0 || head.y >= rows) { gameOver = true; sfx.trigger(PhoneSfxSynth::FlappyCrash); repaint(); return; }
        for (const auto& seg : snake) if (seg.x == head.x && seg.y == head.y) { gameOver = true; sfx.trigger(PhoneSfxSynth::FlappyCrash); repaint(); return; }
        snake.push_front(head);
        if (head.x == food.x && head.y == food.y) { if (++score > highScore) highScore = score; sfx.trigger(PhoneSfxSynth::FlappyScore); spawnFood(); }
        else snake.pop_back();
        repaint();
    }

    void resized() override
    {
        const int cy = getHeight() - 78, cx = getWidth() / 2;
        upBtn.setBounds(cx - 38, cy - 38, 76, 34); downBtn.setBounds(cx - 38, cy + 40, 76, 34);
        leftBtn.setBounds(cx - 118, cy + 2, 76, 34); rightBtn.setBounds(cx + 42, cy + 2, 76, 34);
    }

    void paint(juce::Graphics& g) override
    {
        auto board = juce::Rectangle<float>(6.0f, 34.0f, getWidth() - 12.0f, getHeight() - 160.0f);
        g.setColour(juce::Colour(0xff070a12)); g.fillRoundedRectangle(board, 14.0f);
        g.setColour(juce::Colour(0xff2a3245)); g.drawRoundedRectangle(board, 14.0f, 1.2f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("SCORE: " + juce::String(score) + "   |   BEST: " + juce::String(highScore), 0, 4, getWidth(), 24, juce::Justification::centred);

        const float cw = board.getWidth() / cols, ch = board.getHeight() / rows;
        g.setColour(juce::Colour(0xfff43f5e));
        g.fillEllipse(board.getX() + food.x * cw + 3.0f, board.getY() + food.y * ch + 3.0f, cw - 6.0f, ch - 6.0f);
        for (size_t i = 0; i < snake.size(); ++i)
        {
            g.setColour(i == 0 ? juce::Colour(0xff4ade80) : juce::Colour(0xff16a34a));
            g.fillRoundedRectangle(board.getX() + snake[i].x * cw + 2.0f, board.getY() + snake[i].y * ch + 2.0f, cw - 4.0f, ch - 4.0f, 4.0f);
        }
        if (gameOver)
        {
            g.setColour(juce::Colours::black.withAlpha(0.65f)); g.fillRoundedRectangle(board.reduced(35.0f, 110.0f), 12.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
            g.drawText("GAME OVER\nTap any button", board.reduced(35.0f, 110.0f).toNearestInt(), juce::Justification::centred);
        }
    }

private:
    void spawnFood() { auto& r = juce::Random::getSystemRandom(); food = { r.nextInt(cols), r.nextInt(rows) }; }
    PhoneSfxSynth& sfx;
    static constexpr int cols = 14, rows = 16;
    std::deque<juce::Point<int>> snake;
    juce::Point<int> food { 10, 8 };
    int dirX = 1, dirY = 0, nextDirX = 1, nextDirY = 0, score = 0, highScore = 0, tickDiv = 0;
    bool gameOver = false;
    juce::TextButton upBtn, downBtn, leftBtn, rightBtn;
};

// ==============================================================================
// 8. PorkCall Buttons & 16 Layered Vector iPhone App Icons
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
        juce::Path hs;
        hs.addRoundedRectangle(-14.0f, -4.5f, 28.0f, 9.0f, 4.5f);
        hs.addRoundedRectangle(-14.0f, 0.0f, 8.0f, 9.0f, 3.0f);
        hs.addRoundedRectangle(6.0f, 0.0f, 8.0f, 9.0f, 3.0f);
        hs.applyTransform(juce::AffineTransform::rotation(answerStyle ? -0.65f : 0.0f).translated(circle.getCentreX(), circle.getCentreY() - (answerStyle ? 0.0f : 2.0f)));
        g.fillPath(hs);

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
                    juce::Path hs; hs.addRoundedRectangle(-13.0f, -4.0f, 26.0f, 8.0f, 4.0f);
                    hs.addRoundedRectangle(-13.0f, 0.0f, 7.5f, 8.5f, 3.0f); hs.addRoundedRectangle(5.5f, 0.0f, 7.5f, 8.5f, 3.0f);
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
                    juce::Path arc; arc.addArc(c.getCentreX() - 10.0f, c.getY() + 6.0f, 20.0f, 16.0f, 1.57f, 4.71f, true);
                    g.strokePath(arc, juce::PathStrokeType(2.4f));
                    g.drawLine(c.getCentreX(), c.getY() + 22.0f, c.getCentreX(), c.getBottom(), 2.5f);
                    g.drawLine(c.getCentreX() - 7.0f, c.getBottom(), c.getCentreX() + 7.0f, c.getBottom(), 2.5f); break;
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
                    g.fillEllipse(c.getX(), c.getCentreY() - 4.0f, 14.0f, 14.0f); g.fillEllipse(c.getCentreX() - 6.0f, c.getY() + 3.0f, 15.0f, 15.0f);
                    g.fillEllipse(c.getRight() - 14.0f, c.getCentreY() - 3.0f, 13.0f, 13.0f); g.fillRect(c.getX() + 6.0f, c.getCentreY() + 1.0f, c.getWidth() - 12.0f, 9.0f); break;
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
