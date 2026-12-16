#pragma once
#include "OS14Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cmath>

// ==============================================================================
// 1. Studio-Grade Polyphonic Boot-Up Chime Synthesizer (Zero Allocation, RT-Safe)
// ==============================================================================
class OS18BootChimeSynth
{
public:
    void prepare(double sampleRate)
    {
        sr = std::max(8000.0, sampleRate);
        reset();
    }

    void reset()
    {
        active.store(false, std::memory_order_relaxed);
        timeSec = 0.0;
        for (auto& p : phases) p = 0.0;
    }

    void trigger()
    {
        if (!enabled.load(std::memory_order_relaxed)) return;
        pendingTrigger.store(true, std::memory_order_release);
    }

    void renderNextSample(float& outL, float& outR)
    {
        if (pendingTrigger.exchange(false, std::memory_order_acq_rel))
        {
            timeSec = 0.0;
            for (auto& p : phases) p = 0.0;
            active.store(true, std::memory_order_relaxed);
        }

        if (!active.load(std::memory_order_relaxed))
            return;

        // Luscious studio titanium boot chime: Cmaj9 shimmer + crystalline bell bloom
        // Frequencies (Hz): C3 sub, G3, B3, D4, E4, G4, B4, D5
        static constexpr double freqs[8] = {
            130.8128, 195.9977, 246.9417, 293.6648,
            329.6276, 391.9954, 493.8833, 587.3295
        };
        static constexpr double delays[8] = {
            0.00, 0.04, 0.09, 0.14, 0.19, 0.25, 0.31, 0.38
        };
        static constexpr float pans[8] = {
            0.0f, -0.35f, 0.35f, -0.55f, 0.55f, -0.25f, 0.25f, 0.0f
        };

        const double dt = 1.0 / sr;
        float sumL = 0.0f, sumR = 0.0f;

        for (int v = 0; v < 8; ++v)
        {
            const double lt = timeSec - delays[v];
            if (lt <= 0.0) continue;

            const double atk = std::min(1.0, lt / (v == 0 ? 0.14 : 0.025));
            const double dec = std::exp(-lt * (v == 0 ? 1.55 : (1.85 + v * 0.18)));
            const float env = static_cast<float>(atk * dec);

            // Slight stereo shimmer detune
            const double detune = 1.0 + (v % 2 == 0 ? 0.0012 : -0.0012);
            phases[v] += 2.0 * juce::MathConstants<double>::pi * (freqs[v] * detune) * dt;
            if (phases[v] > 6.283185307) phases[v] -= 6.283185307;

            // Fundamental + subtle glassy 2nd/3rd overtone on attack
            const float overtone = static_cast<float>(std::exp(-lt * 5.5)) * 0.28f;
            const float sig = (std::sin(static_cast<float>(phases[v]))
                             + std::sin(static_cast<float>(phases[v] * 2.0)) * overtone
                             + std::sin(static_cast<float>(phases[v] * 3.0)) * (overtone * 0.35f)) * env;

            const float amp = (v == 0 ? 0.22f : 0.11f);
            const float p = pans[v];
            sumL += sig * amp * (1.0f - std::max(0.0f, p));
            sumR += sig * amp * (1.0f + std::min(0.0f, p));
        }

        // Soft master fade-out tail
        const float masterFade = (timeSec > 1.85) ? static_cast<float>(std::max(0.0, 1.0 - (timeSec - 1.85) / 0.45)) : 1.0f;
        outL += std::tanh(sumL * 1.15f) * 0.52f * masterFade;
        outR += std::tanh(sumR * 1.15f) * 0.52f * masterFade;

        timeSec += dt;
        if (timeSec >= 2.35)
            active.store(false, std::memory_order_relaxed);
    }

    std::atomic<bool> enabled { true };

private:
    double sr = 44100.0;
    double timeSec = 0.0;
    std::array<double, 8> phases {};
    std::atomic<bool> active { false };
    std::atomic<bool> pendingTrigger { false };
};

// ==============================================================================
// 2. Flagship Studio Hardware VST LookAndFeel (Brushed Metal Knobs & Glass UI)
// ==============================================================================
class OS18StudioLookAndFeel : public juce::LookAndFeel_V4
{
public:
    OS18StudioLookAndFeel()
    {
        setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffe2e8f0));
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0x990b101b));
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0x33ffffff));
        setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xcc111827));
        setColour(juce::ComboBox::textColourId, juce::Colours::white);
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0x44ffffff));
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xf20b111e));
        setColour(juce::PopupMenu::textColourId, juce::Colours::white);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff2563eb));
        setColour(juce::ToggleButton::textColourId, juce::Colours::white);
        setColour(juce::ToggleButton::tickColourId, juce::Colour(0xff38bdf8));
        setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xcc0d1320));
        setColour(juce::TextEditor::outlineColourId, juce::Colour(0x44ffffff));
        setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff38bdf8));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height)).reduced(4.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const float cx = bounds.getCentreX(), cy = bounds.getCentreY();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);

        // Recessed LED arc track
        const float trackR = radius - 3.5f;
        juce::Path bgArc;
        bgArc.addCentredArc(cx, cy, trackR, trackR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff0b0f18));
        g.strokePath(bgArc, juce::PathStrokeType(4.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(juce::Colours::white.withAlpha(0.11f));
        g.strokePath(bgArc, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Glowing active value arc
        if (sliderPos > 0.002f)
        {
            juce::Path valArc;
            valArc.addCentredArc(cx, cy, trackR, trackR, 0.0f, rotaryStartAngle, angle, true);
            g.setColour(accent.withAlpha(0.28f));
            g.strokePath(valArc, juce::PathStrokeType(6.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(accent);
            g.strokePath(valArc, juce::PathStrokeType(2.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Machined hardware knob body + outer drop shadow
        const float knobR = std::max(8.0f, radius - 9.5f);
        g.setColour(juce::Colours::black.withAlpha(0.60f));
        g.fillEllipse(cx - knobR, cy - knobR + 2.5f, knobR * 2.0f, knobR * 2.0f);

        // Brushed metallic outer chamfer
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff525866), cx - knobR, cy - knobR,
                                               juce::Colour(0xff14171f), cx + knobR, cy + knobR, false));
        g.fillEllipse(cx - knobR, cy - knobR, knobR * 2.0f, knobR * 2.0f);

        // Dark anodized aluminum top cap
        const float capR = knobR - 2.2f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2c3240), cx - capR * 0.6f, cy - capR * 0.8f,
                                               juce::Colour(0xff0e1118), cx + capR * 0.7f, cy + capR * 0.8f, false));
        g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

        // Subtle glass specular rim
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.32f), cx, cy - capR,
                                               juce::Colours::white.withAlpha(0.04f), cx, cy + capR, false));
        g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.0f);

        // Illuminated pointer indicator
        const float px0 = cx + std::sin(angle) * (capR * 0.25f);
        const float py0 = cy - std::cos(angle) * (capR * 0.25f);
        const float px1 = cx + std::sin(angle) * (capR * 0.86f);
        const float py1 = cy - std::cos(angle) * (capR * 0.86f);
        g.setColour(accent.withAlpha(0.45f));
        g.drawLine(px0, py0, px1, py1, 4.2f);
        g.setColour(juce::Colours::white);
        g.drawLine(px0, py0, px1, py1, 2.0f);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        (void)minSliderPos; (void)maxSliderPos;
        if (style != juce::Slider::LinearHorizontal && style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
            return;
        }
        const auto accent = slider.findColour(juce::Slider::thumbColourId).isTransparent()
                                ? juce::Colour(0xff38bdf8) : slider.findColour(juce::Slider::thumbColourId);
        if (style == juce::Slider::LinearHorizontal)
        {
            const float cy = y + height * 0.5f;
            auto track = juce::Rectangle<float>(static_cast<float>(x) + 6.0f, cy - 3.0f, static_cast<float>(width) - 12.0f, 6.0f);
            g.setColour(juce::Colour(0xff0b101b));
            g.fillRoundedRectangle(track, 3.0f);
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.drawRoundedRectangle(track, 3.0f, 0.8f);

            const float fillW = juce::jlimit(0.0f, track.getWidth(), sliderPos - track.getX());
            g.setGradientFill(juce::ColourGradient(accent.darker(0.15f), track.getTopLeft(), accent.brighter(0.25f), track.getTopRight(), false));
            g.fillRoundedRectangle(track.withWidth(fillW), 3.0f);

            // Liquid glass thumb
            g.setColour(juce::Colours::black.withAlpha(0.45f));
            g.fillEllipse(sliderPos - 8.0f, cy - 6.5f, 16.0f, 16.0f);
            g.setGradientFill(juce::ColourGradient(juce::Colours::white, sliderPos, cy - 8.0f,
                                                   juce::Colour(0xffcbd5e1), sliderPos, cy + 8.0f, false));
            g.fillEllipse(sliderPos - 7.5f, cy - 7.5f, 15.0f, 15.0f);
        }
        else
        {
            const float cx = x + width * 0.5f;
            auto track = juce::Rectangle<float>(cx - 3.0f, static_cast<float>(y) + 6.0f, 6.0f, static_cast<float>(height) - 12.0f);
            g.setColour(juce::Colour(0xff0b101b));
            g.fillRoundedRectangle(track, 3.0f);
            const float fillH = juce::jlimit(0.0f, track.getHeight(), track.getBottom() - sliderPos);
            g.setColour(accent);
            g.fillRoundedRectangle(track.withTop(track.getBottom() - fillH), 3.0f);
            g.setColour(juce::Colours::white);
            g.fillRoundedRectangle(cx - 10.0f, sliderPos - 5.0f, 20.0f, 10.0f, 4.0f);
        }
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override
    {
        auto b = button.getLocalBounds().toFloat().reduced(0.5f);
        const float r = std::min(12.0f, b.getHeight() * 0.44f);
        auto base = backgroundColour;
        if (base.isTransparent() || base == juce::Colour(0xff323e44)) base = juce::Colour(0xff182030);
        if (shouldDrawButtonAsDown) base = base.darker(0.18f);
        else if (shouldDrawButtonAsHighlighted) base = base.brighter(0.16f);

        g.setGradientFill(juce::ColourGradient(base.brighter(0.14f), b.getTopLeft(),
                                               base.darker(0.24f), b.getBottomLeft(), false));
        g.fillRoundedRectangle(b, r);

        // Liquid glass top specular sheen
        juce::Path clip; clip.addRoundedRectangle(b, r);
        g.saveState(); g.reduceClipRegion(clip);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(shouldDrawButtonAsDown ? 0.08f : 0.22f),
                                               b.getX(), b.getY(),
                                               juce::Colours::transparentBlack, b.getX(), b.getCentreY(), false));
        g.fillRect(b.withHeight(b.getHeight() * 0.52f));
        g.restoreState();

        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.42f), b.getTopLeft(),
                                               juce::Colours::white.withAlpha(0.10f), b.getBottomRight(), false));
        g.drawRoundedRectangle(b, r, 1.0f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
    {
        (void)shouldDrawButtonAsDown;
        auto b = button.getLocalBounds().toFloat();
        const bool on = button.getToggleState();

        // Authentic iOS sliding pill switch!
        const float swW = 38.0f, swH = 21.0f;
        auto sw = juce::Rectangle<float>(b.getX() + 2.0f, b.getCentreY() - swH * 0.5f, swW, swH);
        g.setColour(on ? juce::Colour(0xff22c55e) : juce::Colour(0xff334155));
        g.fillRoundedRectangle(sw, swH * 0.5f);
        g.setColour(juce::Colours::white.withAlpha(shouldDrawButtonAsHighlighted ? 0.45f : 0.20f));
        g.drawRoundedRectangle(sw, swH * 0.5f, 1.0f);

        const float knobD = swH - 4.0f;
        const float kx = on ? (sw.getRight() - knobD - 2.0f) : (sw.getX() + 2.0f);
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillEllipse(kx, sw.getY() + 2.8f, knobD, knobD);
        g.setColour(juce::Colours::white);
        g.fillEllipse(kx, sw.getY() + 2.0f, knobD, knobD);

        g.setColour(juce::Colours::white.withAlpha(0.95f));
        g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText(button.getButtonText(), b.withTrimmedLeft(swW + 10.0f).toNearestInt(), juce::Justification::centredLeft);
    }
};

// ==============================================================================
// 3. Photorealistic iPhone 16/17 Pro Titanium Chassis & Cinema Boot Animation
// ==============================================================================
namespace OS18Hardware
{
    struct TitaniumPalette
    {
        juce::Colour outerLight, outerMid, outerDark, rimHi;
    };

    inline TitaniumPalette getTitaniumPalette(int finishIdx)
    {
        switch (juce::jlimit(0, 3, finishIdx))
        {
            case 1:  return { juce::Colour(0xff4a4d54), juce::Colour(0xff222429), juce::Colour(0xff0f1013), juce::Colour(0x88ffffff) }; // Black Titanium
            case 2:  return { juce::Colour(0xffe7cdb4), juce::Colour(0xffb59272), juce::Colour(0xff6b523b), juce::Colour(0xbbfff4e6) }; // Desert Titanium
            case 3:  return { juce::Colour(0xff5b7396), juce::Colour(0xff2d3d56), juce::Colour(0xff141c29), juce::Colour(0x99bae6fd) }; // Blue Titanium
            default: return { juce::Colour(0xffd5d3cd), juce::Colour(0xff8c8a84), juce::Colour(0xff4a4945), juce::Colour(0xccffffff) }; // Natural Titanium
        }
    }

    // Draws photorealistic Titanium frame, antenna bands, inner OLED glass bezel, & specular reflections
    inline void drawTitaniumChassis(juce::Graphics& g, juce::Rectangle<float> outerPhone,
                                    int finishIdx, bool landscape)
    {
        const auto pal = getTitaniumPalette(finishIdx);
        const float outerR = landscape ? 38.0f : 48.0f;

        // Ambient studio shadow beneath the phone
        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.fillRoundedRectangle(outerPhone.expanded(3.0f).translated(0.0f, 4.0f), outerR + 3.0f);

        // Brushed Titanium outer band (multi-stop metallic sheen)
        juce::ColourGradient metal(pal.outerLight, outerPhone.getTopLeft(),
                                   pal.outerDark, outerPhone.getBottomRight(), false);
        metal.addColour(0.28, pal.outerMid);
        metal.addColour(0.55, pal.outerLight.brighter(0.15f));
        metal.addColour(0.82, pal.outerMid.darker(0.15f));
        g.setGradientFill(metal);
        g.fillRoundedRectangle(outerPhone, outerR);

        // Subtle brushed titanium edge highlight
        g.setColour(pal.rimHi);
        g.drawRoundedRectangle(outerPhone.reduced(0.6f), outerR, 1.2f);

        // Authentic iPhone antenna band breaks on titanium rails
        g.setColour(juce::Colours::black.withAlpha(0.32f));
        if (!landscape)
        {
            g.fillRect(outerPhone.getX(), outerPhone.getY() + 72.0f, 5.5f, 3.2f);
            g.fillRect(outerPhone.getRight() - 5.5f, outerPhone.getY() + 72.0f, 5.5f, 3.2f);
            g.fillRect(outerPhone.getX(), outerPhone.getBottom() - 78.0f, 5.5f, 3.2f);
            g.fillRect(outerPhone.getRight() - 5.5f, outerPhone.getBottom() - 78.0f, 5.5f, 3.2f);
        }
        else
        {
            g.fillRect(outerPhone.getX() + 72.0f, outerPhone.getY(), 3.2f, 5.5f);
            g.fillRect(outerPhone.getRight() - 78.0f, outerPhone.getY(), 3.2f, 5.5f);
        }

        // Deep piano-black inner OLED bezel
        auto bezel = outerPhone.reduced(4.8f);
        g.setColour(juce::Colour(0xff020305));
        g.fillRoundedRectangle(bezel, outerR - 4.0f);

        // Subtle inner chamfer reflection
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.18f), bezel.getTopLeft(),
                                               juce::Colours::white.withAlpha(0.03f), bezel.getBottomRight(), false));
        g.drawRoundedRectangle(bezel, outerR - 4.0f, 1.0f);
    }

    // Authentic Dynamic Island with front sapphire camera lens, blue optical reflection & live badge
    inline void drawDynamicIsland(juce::Graphics& g, juce::Rectangle<float> screenRect,
                                  int activeFx, int activeAbSlot, float livePeak)
    {
        auto island = juce::Rectangle<float>(screenRect.getCentreX() - 74.0f, screenRect.getY() + 10.0f, 148.0f, 26.0f);

        // Pure obsidian pill + subtle glass rim
        g.setColour(juce::Colour(0xff020306));
        g.fillRoundedRectangle(island, 13.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.28f), island.getTopLeft(),
                                               juce::Colours::white.withAlpha(0.06f), island.getBottomRight(), false));
        g.drawRoundedRectangle(island, 13.0f, 1.0f);

        // Realistic recessed front camera lens on right side of Dynamic Island
        const float camX = island.getRight() - 16.0f, camY = island.getCentreY();
        g.setColour(juce::Colour(0xff101828)); g.fillEllipse(camX - 6.5f, camY - 6.5f, 13.0f, 13.0f);
        g.setColour(juce::Colour(0xff050811)); g.fillEllipse(camX - 4.5f, camY - 4.5f, 9.0f, 9.0f);
        // Blue-violet anti-reflective lens glare
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.45f)); g.fillEllipse(camX - 2.6f, camY - 2.6f, 3.2f, 3.2f);
        g.setColour(juce::Colour(0xff818cf8).withAlpha(0.35f)); g.fillEllipse(camX + 0.5f, camY + 0.5f, 2.0f, 2.0f);

        // Mini live audio activity bars on left side of Dynamic Island
        const float lvl = juce::jlimit(0.15f, 1.0f, livePeak * 1.4f);
        const float barMults[3] = { 0.65f, 1.0f, 0.75f };
        for (int i = 0; i < 3; ++i)
        {
            const float bh = 3.0f + barMults[i] * lvl * 10.0f;
            g.setColour(activeFx > 0 ? juce::Colour(0xff4ade80) : juce::Colour(0xff38bdf8));
            g.fillRoundedRectangle(island.getX() + 10.0f + i * 4.0f, island.getCentreY() - bh * 0.5f, 2.4f, bh, 1.2f);
        }

        // Crisp status text
        g.setColour(juce::Colours::white.withAlpha(0.95f));
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(juce::String(activeFx) + " FX  |  " + (activeAbSlot == 0 ? "A" : "B"),
                   static_cast<int>(island.getX() + 24.0f), static_cast<int>(island.getY()),
                   static_cast<int>(island.getWidth() - 46.0f), static_cast<int>(island.getHeight()),
                   juce::Justification::centred);
    }

    // Authentic iOS Status Bar (Time, Signal Bars, Wi-Fi Arcs, Realistic Battery with Nub)
    inline void drawStatusBar(juce::Graphics& g, juce::Rectangle<float> screenRect,
                              int cellBars, float batteryPct, bool isCharging)
    {
        const float yTop = screenRect.getY() + 14.0f;
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
        g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"),
                   static_cast<int>(screenRect.getX() + 20.0f), static_cast<int>(yTop), 56, 20, juce::Justification::left);

        // Signal strength bars
        const float sigX = screenRect.getRight() - 88.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float bh = 4.2f + i * 2.5f;
            g.setColour(i < cellBars ? juce::Colours::white : juce::Colours::white.withAlpha(0.26f));
            g.fillRoundedRectangle(sigX + i * 4.2f, yTop + 14.5f - bh, 2.8f, bh, 1.2f);
        }

        // Authentic Wi-Fi arcs
        const float wx = screenRect.getRight() - 60.0f, wy = yTop + 13.5f;
        g.setColour(juce::Colours::white);
        g.fillEllipse(wx - 1.3f, wy - 1.5f, 2.6f, 2.6f);
        for (int a = 1; a <= 2; ++a)
        {
            juce::Path arc;
            arc.addCentredArc(wx, wy, a * 3.8f, a * 3.8f, 0.0f, -0.78f, 0.78f, true);
            g.strokePath(arc, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Realistic iOS Battery Pill + Terminal Nub
        auto bat = juce::Rectangle<float>(screenRect.getRight() - 46.0f, yTop + 4.0f, 25.0f, 12.0f);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.drawRoundedRectangle(bat, 3.5f, 1.1f);
        g.fillRoundedRectangle(bat.getRight() + 0.8f, bat.getCentreY() - 2.2f, 2.2f, 4.4f, 1.0f);

        const auto batCol = isCharging ? juce::Colour(0xfffacc15)
                          : (batteryPct < 20.0f ? juce::Colour(0xffef4444) : juce::Colour(0xff4ade80));
        g.setColour(batCol);
        const float fillW = (bat.getWidth() - 3.6f) * juce::jlimit(0.05f, 1.0f, batteryPct / 100.0f);
        g.fillRoundedRectangle(bat.reduced(1.8f).withWidth(fillW), 2.0f);
    }

    // Cinema-Grade Volumetric Liquid-Glass Boot Animation (Zero Letters on Emblem!)
    inline void drawCinemaBootScreen(juce::Graphics& g, juce::Rectangle<float> screenRect, float progress, bool isReboot)
    {
        // Pure OLED void with subtle breathing studio aura
        g.setColour(juce::Colour(0xff020305));
        g.fillRoundedRectangle(screenRect, 40.0f);

        const float cx = screenRect.getCentreX();
        const float cy = screenRect.getCentreY() - 30.0f;

        const float fadeIn  = juce::jlimit(0.0f, 1.0f, progress / 0.22f);
        const float fadeOut = juce::jlimit(0.0f, 1.0f, (1.0f - progress) / 0.14f);
        const float alpha   = fadeIn * fadeOut;
        const float scale   = 0.84f + 0.16f * (1.0f - std::pow(1.0f - fadeIn, 3.0f));

        // Ambient volumetric glow behind emblem
        const float haloR = 115.0f * (0.85f + 0.15f * std::sin(progress * 6.28318f));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8).withAlpha(0.24f * alpha), cx, cy,
                                               juce::Colours::transparentBlack, cx + haloR, cy + haloR, true));
        g.fillEllipse(cx - haloR, cy - haloR, haloR * 2.0f, haloR * 2.0f);

        // Pure Geometric Liquid-Glass Emblem (Sonic Crest + Phone Silhouette — zero letters)
        g.saveState();
        g.addTransform(juce::AffineTransform::scale(scale, scale, cx, cy));

        auto emblemBox = juce::Rectangle<float>(cx - 42.0f, cy - 42.0f, 84.0f, 84.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.95f * alpha), emblemBox.getTopLeft(),
                                               juce::Colour(0xff94a3b8).withAlpha(0.75f * alpha), emblemBox.getBottomRight(), false));
        g.drawRoundedRectangle(emblemBox, 22.0f, 2.6f);

        // 5 metallic harmonic frequency bars inside the glass crest
        const float barH[5] = { 20.0f, 36.0f, 52.0f, 34.0f, 18.0f };
        for (int i = 0; i < 5; ++i)
        {
            const float bx = cx - 22.0f + i * 11.0f;
            const float waveBoost = 1.0f + 0.14f * std::sin(progress * 14.0f + i * 0.9f);
            const float bh = barH[i] * waveBoost;
            g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.98f * alpha), bx, cy - bh * 0.5f,
                                                   juce::Colour(0xff38bdf8).withAlpha(0.85f * alpha), bx, cy + bh * 0.5f, false));
            g.fillRoundedRectangle(bx - 3.2f, cy - bh * 0.5f, 6.4f, bh, 3.2f);
        }

        // Sweeping chrome specular light reflection across emblem
        juce::Path clip; clip.addRoundedRectangle(emblemBox, 22.0f);
        g.reduceClipRegion(clip);
        const float sweepX = emblemBox.getX() - 40.0f + progress * 190.0f;
        g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, sweepX - 18.0f, cy - 45.0f,
                                               juce::Colours::white.withAlpha(0.55f * alpha), sweepX, cy, false));
        juce::Path beam;
        beam.startNewSubPath(sweepX - 20.0f, emblemBox.getY());
        beam.lineTo(sweepX + 8.0f, emblemBox.getY());
        beam.lineTo(sweepX - 16.0f, emblemBox.getBottom());
        beam.lineTo(sweepX - 44.0f, emblemBox.getBottom());
        beam.closeSubPath();
        g.fillPath(beam);
        g.restoreState();

        // Sleek Apple-style progress bar below emblem
        auto bar = juce::Rectangle<float>(cx - 84.0f, cy + 78.0f, 168.0f, 4.5f);
        g.setColour(juce::Colours::white.withAlpha(0.16f * alpha));
        g.fillRoundedRectangle(bar, 2.25f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8).withAlpha(alpha), bar.getTopLeft(),
                                               juce::Colour(0xffa855f7).withAlpha(alpha), bar.getTopRight(), false));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, progress)), 2.25f);

        g.setColour(juce::Colours::white.withAlpha(0.55f * alpha));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(isReboot ? "RESTORING STUDIO OS..." : "TRAPPHONE OS 18  •  TITANIUM PRO",
                   static_cast<int>(screenRect.getX()), static_cast<int>(cy + 94.0f),
                   static_cast<int>(screenRect.getWidth()), 18, juce::Justification::centred);
    }
}
