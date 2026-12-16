#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <functional>

// ==============================================================================
// Authentic Original-App & Plugin Rendition Icons (PhoneVerb OS 15.0 — 38 Apps)
// Full Custom Vector Artwork + Right-Click FX Toggle + Jiggle Mode + iOS 6 Gloss
// ==============================================================================
class TrapIconButton : public juce::Button
{
public:
    enum Kind
    {
        Phone, Insta, EQ, Googol, Subway,
        RVox, Ozone, Half, Super, OTT, RC20, GrossBeat, Shaper,
        Sat, Bit, Delay, Candy, TagPad, Presets, Settings, Flappy, Snake,
        CarPlay, Maps, Weather, Camera, IMessage, AppStore, StandBy,
        Calculator, Clock, Notes, ScreenTime,
        VoiceMemos, FindMy, Porkzam, FaceID, AirDrop, Wallet, Stocks, PawHouse
    };

    TrapIconButton(const juce::String& label, Kind iconKind)
        : juce::Button(label), kind(iconKind) { setBufferedToImage(true); }

    bool isActiveDot  = false;
    bool retroSkin    = false;
    bool jiggleMode   = false;
    bool jigglePicked = false;
    int  chainIndex   = -1; // 1..12 shown during Jiggle Mode
    float jigglePhase = 0.0f;

    std::function<void()> onRightClickToggle;
    std::function<void()> onJiggleSelect;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (jiggleMode && onJiggleSelect)
        {
            if (e.position.x < 24.0f && e.position.y < 24.0f && onRightClickToggle)
                onRightClickToggle(); // Tap top-left '-' badge to bypass/offload
            else
                onJiggleSelect();     // Tap two FX icons to swap their real DSP chain order
            repaint();
            return;
        }
        if (e.mods.isRightButtonDown() && onRightClickToggle)
        {
            onRightClickToggle();
            repaint();
            return;
        }
        juce::Button::mouseDown(e);
    }

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        if (jiggleMode)
        {
            const float angle = std::sin(jigglePhase) * 0.055f;
            g.addTransform(juce::AffineTransform::rotation(angle, area.getCentreX(), area.getCentreY()));
        }

        auto box = area.removeFromTop(area.getWidth()).reduced(5.0f);
        if (down) box = box.reduced(2.2f);
        const float r = retroSkin ? 13.0f : 15.0f;

        // Multi-layered iOS studio drop shadow + ambient colored lift
        g.setColour(juce::Colours::black.withAlpha(0.28f));
        g.fillRoundedRectangle(box.expanded(1.2f).translated(0.0f, 5.5f), r + 1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.48f));
        g.fillRoundedRectangle(box.translated(0.0f, 3.0f), r);

        if (jigglePicked)
        {
            g.setColour(juce::Colour(0xfffacc15));
            g.drawRoundedRectangle(box.expanded(3.0f), r + 2.0f, 3.0f);
        }
        else if (isActiveDot)
        {
            g.setColour(juce::Colour(0xff22c55e).withAlpha(0.55f));
            g.drawRoundedRectangle(box.expanded(2.0f), r + 1.5f, 2.5f);
        }

        {
            juce::Path clip;
            clip.addRoundedRectangle(box, r);
            g.saveState();
            g.reduceClipRegion(clip);
            drawIconArt(g, box);

            // Liquid Glass specular refraction (or iOS 6 curved gloss in Jailbreak mode)
            if (retroSkin)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.45f), box.getX(), box.getY(),
                                                       juce::Colours::white.withAlpha(0.08f), box.getX(), box.getCentreY(), false));
                g.fillEllipse(box.getX() - 10.0f, box.getY() - 14.0f, box.getWidth() + 20.0f, box.getHeight() * 0.68f);
            }
            else
            {
                // Top curved Liquid Glass dome reflection
                g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.36f), box.getX(), box.getY(),
                                                       juce::Colours::white.withAlpha(0.02f), box.getX(), box.getCentreY(), false));
                g.fillEllipse(box.getX() - 12.0f, box.getY() - 16.0f, box.getWidth() + 24.0f, box.getHeight() * 0.66f);
                // Bottom caustic glass bounce light
                g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, box.getX(), box.getBottom() - 16.0f,
                                                       juce::Colours::white.withAlpha(0.20f), box.getX(), box.getBottom(), false));
                g.fillRect(box.withTop(box.getBottom() - 16.0f));
                // Inner glass bevel ring
                g.setColour(juce::Colours::white.withAlpha(0.16f));
                g.drawRoundedRectangle(box.reduced(1.5f), r - 1.5f, 1.0f);
            }

            if (hover)
            {
                g.setColour(juce::Colours::white.withAlpha(0.12f));
                g.fillRect(box);
            }
            g.restoreState();
        }

        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.62f), box.getTopLeft(), juce::Colours::white.withAlpha(0.16f), box.getBottomRight(), false));
        g.drawRoundedRectangle(box, r, 1.35f);

        // Jiggle Mode '-' offload badge + DSP Chain Order #
        if (jiggleMode && chainIndex > 0)
        {
            g.setColour(juce::Colour(0xffcbd5e1));
            g.fillEllipse(box.getX() - 3.0f, box.getY() - 3.0f, 16.0f, 16.0f);
            g.setColour(juce::Colours::black);
            g.fillRect(box.getX() + 1.0f, box.getY() + 4.0f, 8.0f, 2.2f);

            g.setColour(juce::Colour(0xff2563eb));
            g.fillRoundedRectangle(box.getRight() - 17.0f, box.getBottom() - 15.0f, 18.0f, 15.0f, 5.0f);
            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText(juce::String(chainIndex), static_cast<int>(box.getRight() - 17.0f),
                       static_cast<int>(box.getBottom() - 15.0f), 18, 15, juce::Justification::centred);
        }
        else if (isActiveDot)
        {
            const float dx = box.getRight() - 10.0f, dy = box.getY() + 1.0f;
            g.setColour(juce::Colours::black.withAlpha(0.65f));
            g.fillEllipse(dx - 1.5f, dy - 1.5f, 13.0f, 13.0f);
            g.setColour(juce::Colour(0xff22c55e));
            g.fillEllipse(dx, dy, 10.0f, 10.0f);
        }

        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.drawText(getButtonText(), area.translated(0.0f, 1.0f).toNearestInt(), juce::Justification::centred);
        g.setColour(juce::Colours::white);
        g.drawText(getButtonText(), area.toNearestInt(), juce::Justification::centred);
    }

private:
    void drawIconArt(juce::Graphics& g, juce::Rectangle<float> b) const
    {
        const float cx = b.getCentreX(), cy = b.getCentreY(), w = b.getWidth(), h = b.getHeight();

        switch (kind)
        {
            // ==================================================================
            // Core Dock & Classic Studio Apps (1 - 22)
            // ==================================================================
            case Phone: // iOS Phone handset
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff67f582), b.getTopLeft(), juce::Colour(0xff16a34a), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path p;
                p.startNewSubPath(cx - 15.0f, cy - 11.0f);
                p.quadraticTo(cx - 18.0f, cy + 4.0f, cx - 4.0f, cy + 14.0f);
                p.quadraticTo(cx + 9.0f, cy + 20.0f, cx + 16.0f, cy + 11.0f);
                p.lineTo(cx + 11.0f, cy + 4.0f);
                p.quadraticTo(cx + 6.0f, cy + 8.0f, cx + 2.0f, cy + 6.0f);
                p.quadraticTo(cx - 4.0f, cy + 2.0f, cx - 6.0f, cy - 3.0f);
                p.quadraticTo(cx - 7.0f, cy - 7.0f, cx - 4.0f, cy - 11.0f);
                p.lineTo(cx - 10.0f, cy - 16.0f);
                p.closeSubPath();
                g.setColour(juce::Colours::white);
                g.fillPath(p);
                break;
            }
            case Insta: // Instagram camera glyph
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4f5bd5), b.getTopLeft(), juce::Colour(0xffd62976), b.getCentre(), false));
                g.fillRect(b);
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xfffeda75), b.getBottomLeft(), juce::Colours::transparentBlack, b.getTopRight(), true));
                g.fillRect(b);
                g.setColour(juce::Colours::white);
                g.drawRoundedRectangle(b.reduced(13.0f), 11.0f, 3.4f);
                g.drawEllipse(cx - 9.0f, cy - 9.0f, 18.0f, 18.0f, 3.4f);
                g.fillEllipse(cx + 10.5f, cy - 13.5f, 4.4f, 4.4f);
                break;
            }
            case EQ: // FabFilter Pro-Q 4 curve & node
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff20222a), b.getTopLeft(), juce::Colour(0xff0b0c10), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white.withAlpha(0.10f));
                g.drawHorizontalLine(static_cast<int>(cy + 6.0f), b.getX() + 6.0f, b.getRight() - 6.0f);
                g.drawVerticalLine(static_cast<int>(cx), b.getY() + 8.0f, b.getBottom() - 8.0f);
                juce::Path curve;
                curve.startNewSubPath(b.getX() + 4.0f, cy + 6.0f);
                curve.cubicTo(cx - 12.0f, cy + 6.0f, cx - 10.0f, cy - 16.0f, cx, cy - 16.0f);
                curve.cubicTo(cx + 10.0f, cy - 16.0f, cx + 10.0f, cy + 15.0f, cx + 18.0f, cy + 12.0f);
                curve.lineTo(b.getRight() - 4.0f, cy + 6.0f);
                juce::Path fill = curve;
                fill.lineTo(b.getRight() - 4.0f, b.getBottom());
                fill.lineTo(b.getX() + 4.0f, b.getBottom());
                fill.closeSubPath();
                g.setColour(juce::Colour(0x44facc15)); g.fillPath(fill);
                g.setColour(juce::Colour(0xfffacc15)); g.strokePath(curve, juce::PathStrokeType(2.8f));
                g.setColour(juce::Colour(0xfff59e0b)); g.fillEllipse(cx - 4.5f, cy - 20.5f, 9.0f, 9.0f);
                g.setColour(juce::Colours::white);     g.drawEllipse(cx - 4.5f, cy - 20.5f, 9.0f, 9.0f, 1.3f);
                break;
            }
            case Googol: // Google Chrome wheel
            {
                g.fillAll(juce::Colours::white);
                const float R = w * 0.36f;
                auto sector = [&](float a0, float a1, juce::Colour col)
                {
                    juce::Path s; s.addPieSegment(cx - R, cy - R, R * 2.0f, R * 2.0f, a0, a1, 0.0f);
                    g.setColour(col); g.fillPath(s);
                };
                sector(-2.09f, 0.0f,  juce::Colour(0xffea4335));
                sector(0.0f,   2.09f, juce::Colour(0xfffbbc05));
                sector(2.09f,  4.19f, juce::Colour(0xff34a853));
                g.setColour(juce::Colours::white);     g.fillEllipse(cx - 11.5f, cy - 11.5f, 23.0f, 23.0f);
                g.setColour(juce::Colour(0xff4285f4)); g.fillEllipse(cx - 8.5f, cy - 8.5f, 17.0f, 17.0f);
                break;
            }
            case Subway: // Pure vector subway train + tracks + gold coin (zero letters)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0284c7), b.getTopLeft(), juce::Colour(0xff0f172a), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white.withAlpha(0.32f));
                g.drawLine(cx - 6.0f, cy + 8.0f, b.getX() + 6.0f, b.getBottom(), 2.4f);
                g.drawLine(cx + 6.0f, cy + 8.0f, b.getRight() - 6.0f, b.getBottom(), 2.4f);
                // Express train front
                g.setColour(juce::Colour(0xfffacc15));
                g.fillRoundedRectangle(cx - 14.0f, cy - 15.0f, 28.0f, 26.0f, 6.0f);
                g.setColour(juce::Colour(0xff0f172a));
                g.fillRoundedRectangle(cx - 10.0f, cy - 11.0f, 20.0f, 11.0f, 3.0f);
                g.setColour(juce::Colours::white);
                g.fillEllipse(cx - 10.0f, cy + 3.0f, 5.0f, 5.0f);
                g.fillEllipse(cx + 5.0f,  cy + 3.0f, 5.0f, 5.0f);
                // Floating gold coin
                g.setColour(juce::Colour(0xfff59e0b));
                g.fillEllipse(b.getRight() - 16.0f, b.getY() + 6.0f, 10.0f, 10.0f);
                break;
            }
            case RVox: // Waves R-Vox 3 faders + teal header
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff475569), b.getTopLeft(), juce::Colour(0xff1e293b), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff0d9488)); g.fillRect(b.withHeight(13.0f));
                const float fx[3] = { cx - 15.0f, cx, cx + 15.0f };
                const float fy[3] = { cy + 8.0f, cy - 3.0f, cy - 10.0f };
                for (int i = 0; i < 3; ++i)
                {
                    g.setColour(juce::Colour(0xff0f172a)); g.fillRoundedRectangle(fx[i] - 3.0f, b.getY() + 18.0f, 6.0f, h - 26.0f, 2.0f);
                    g.setColour(i == 1 ? juce::Colour(0xfff59e0b) : juce::Colour(0xffcbd5e1));
                    g.fillRoundedRectangle(fx[i] - 5.5f, fy[i] - 4.0f, 11.0f, 8.0f, 2.0f);
                }
                break;
            }
            case Ozone: // iZotope Ozone glowing blue O-ring
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0f172a), b.getTopLeft(), juce::Colour(0xff020617), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0x4438bdf8)); g.drawEllipse(cx - 19.0f, cy - 19.0f, 38.0f, 38.0f, 6.5f);
                g.setColour(juce::Colour(0xff38bdf8)); g.drawEllipse(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f, 3.0f);
                g.setColour(juce::Colour(0xff60a5fa));
                for (int i = -2; i <= 2; ++i)
                {
                    const float bh = 18.0f - std::abs(i) * 4.5f;
                    g.fillRoundedRectangle(cx + i * 5.0f - 1.5f, cy - bh * 0.5f, 3.0f, bh, 1.5f);
                }
                break;
            }
            case Half: // Pure vector split-circle half-speed dial (zero letters)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff134e4a), b.getTopLeft(), juce::Colour(0xff090d16), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path halfPie;
                halfPie.addPieSegment(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f, juce::MathConstants<float>::pi, juce::MathConstants<float>::twoPi, 0.0f);
                g.setColour(juce::Colour(0xff22d3ee)); g.fillPath(halfPie);
                g.setColour(juce::Colours::white.withAlpha(0.85f));
                g.drawEllipse(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f, 2.5f);
                // Downward slow-down chevron
                juce::Path arr;
                arr.startNewSubPath(cx + 3.0f, cy - 4.0f); arr.lineTo(cx + 8.5f, cy + 4.0f); arr.lineTo(cx + 14.0f, cy - 4.0f);
                g.setColour(juce::Colours::white); g.strokePath(arr, juce::PathStrokeType(2.4f));
                break;
            }
            case Super: // Valhalla Supermassive cosmic rings
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff335c67), b.getTopLeft(), juce::Colour(0xff162432), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white.withAlpha(0.32f)); g.drawEllipse(cx - 21.0f, cy - 21.0f, 42.0f, 42.0f, 1.5f);
                g.setColour(juce::Colours::white.withAlpha(0.65f)); g.drawEllipse(cx - 13.0f, cy - 13.0f, 26.0f, 26.0f, 2.0f);
                g.setColour(juce::Colour(0xffe0f2fe));
                g.fillEllipse(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f);
                g.fillEllipse(cx + 13.0f, cy - 15.0f, 4.0f, 4.0f);
                g.fillEllipse(cx - 16.0f, cy + 12.0f, 3.5f, 3.5f);
                break;
            }
            case OTT: // Xfer OTT 3-band neon meters
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff27272a), b.getTopLeft(), juce::Colour(0xff09090b), b.getBottomRight(), false));
                g.fillRect(b);
                const juce::Colour cols[3] = { juce::Colour(0xff22d3ee), juce::Colour(0xff4ade80), juce::Colour(0xfffacc15) };
                const float widths[3] = { 0.80f, 0.62f, 0.90f };
                for (int i = 0; i < 3; ++i)
                {
                    const float y = b.getY() + 14.0f + i * 14.0f;
                    g.setColour(juce::Colours::black.withAlpha(0.55f)); g.fillRoundedRectangle(b.getX() + 9.0f, y, w - 18.0f, 9.0f, 3.0f);
                    g.setColour(cols[i]); g.fillRoundedRectangle(b.getX() + 9.0f, y, (w - 18.0f) * widths[i], 9.0f, 3.0f);
                }
                break;
            }
            case RC20: // XLN RC-20 Retro Color VHS stripes + tape reels
            {
                g.fillAll(juce::Colour(0xff1c1917));
                const juce::Colour stripes[5] = {
                    juce::Colour(0xffef4444), juce::Colour(0xfff97316),
                    juce::Colour(0xfffacc15), juce::Colour(0xff22c55e), juce::Colour(0xff38bdf8)
                };
                for (int i = 0; i < 5; ++i) { g.setColour(stripes[i]); g.fillRect(b.getX(), b.getBottom() - 22.0f + i * 4.5f, w, 4.5f); }
                g.setColour(juce::Colours::white.withAlpha(0.9f));
                g.drawEllipse(cx - 19.0f, cy - 17.0f, 16.0f, 16.0f, 2.4f);
                g.drawEllipse(cx + 3.0f,  cy - 17.0f, 16.0f, 16.0f, 2.4f);
                g.fillEllipse(cx - 13.0f, cy - 11.0f, 4.0f, 4.0f);
                g.fillEllipse(cx + 9.0f,  cy - 11.0f, 4.0f, 4.0f);
                break;
            }
            case GrossBeat: // FL Studio Gross Beat orange step grid
            {
                g.fillAll(juce::Colour(0xff1e242c));
                g.setColour(juce::Colours::white.withAlpha(0.10f));
                for (int i = 1; i < 4; ++i)
                {
                    g.drawVerticalLine(static_cast<int>(b.getX() + w * i / 4.0f), b.getY(), b.getBottom());
                    g.drawHorizontalLine(static_cast<int>(b.getY() + h * i / 4.0f), b.getX(), b.getRight());
                }
                juce::Path p;
                p.startNewSubPath(b.getX() + 7.0f, b.getY() + 14.0f);
                p.lineTo(cx, cy); p.lineTo(cx, b.getY() + 18.0f); p.lineTo(b.getRight() - 7.0f, b.getBottom() - 12.0f);
                g.setColour(juce::Colour(0xfff97316)); g.strokePath(p, juce::PathStrokeType(3.2f));
                g.setColour(juce::Colours::white);     g.fillEllipse(cx - 3.5f, cy - 3.5f, 7.0f, 7.0f);
                break;
            }
            case Shaper: // Cableguys ShaperBox magenta LFO curve
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3b0764), b.getTopLeft(), juce::Colour(0xff0f172a), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path p;
                p.startNewSubPath(b.getX() + 6.0f, b.getBottom() - 12.0f);
                p.quadraticTo(cx - 8.0f, b.getY() + 10.0f, cx, b.getY() + 14.0f);
                p.lineTo(cx, b.getBottom() - 12.0f);
                p.quadraticTo(cx + 12.0f, b.getY() + 12.0f, b.getRight() - 6.0f, b.getY() + 14.0f);
                g.setColour(juce::Colour(0xfff472b6)); g.strokePath(p, juce::PathStrokeType(3.0f));
                g.setColour(juce::Colour(0xff38bdf8)); g.fillEllipse(cx - 3.5f, b.getY() + 10.5f, 7.0f, 7.0f);
                break;
            }
            case Sat: // Decapitator / Saturator rotary knob + clip LED
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff9a3412), b.getTopLeft(), juce::Colour(0xff1c0a06), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff27272a)); g.fillEllipse(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f);
                g.setColour(juce::Colour(0xfffb923c)); g.drawEllipse(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f, 2.6f);
                g.drawLine(cx, cy, cx + 10.0f, cy - 10.0f, 3.0f);
                g.setColour(juce::Colour(0xffef4444)); g.fillEllipse(b.getRight() - 15.0f, b.getY() + 8.0f, 7.0f, 7.0f);
                break;
            }
            case Bit: // 8-bit staircase bitcrusher
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff6b21a8), b.getTopLeft(), juce::Colour(0xff1e1b4b), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path step;
                step.startNewSubPath(b.getX() + 8.0f, cy + 12.0f);
                step.lineTo(b.getX() + 18.0f, cy + 12.0f); step.lineTo(b.getX() + 18.0f, cy + 2.0f);
                step.lineTo(cx, cy + 2.0f); step.lineTo(cx, cy - 10.0f);
                step.lineTo(cx + 12.0f, cy - 10.0f); step.lineTo(cx + 12.0f, cy + 6.0f);
                step.lineTo(b.getRight() - 8.0f, cy + 6.0f);
                g.setColour(juce::Colour(0xffe879f9)); g.strokePath(step, juce::PathStrokeType(3.2f));
                break;
            }
            case Delay: // Cascading echo ripples
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4338ca), b.getTopLeft(), juce::Colour(0xff1e1b4b), b.getBottomRight(), false));
                g.fillRect(b);
                for (int i = 0; i < 4; ++i)
                {
                    const float off = -9.0f + i * 6.0f, rad = 14.0f - i * 2.0f;
                    g.setColour(juce::Colour(0xffa5b4fc).withAlpha(1.0f - i * 0.22f));
                    g.drawEllipse(cx + off - rad, cy + off - rad, rad * 2.0f, rad * 2.0f, 2.4f);
                }
                break;
            }
            case Candy: // FL Studio Wave Candy glowing sine scope
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0369a1), b.getTopLeft(), juce::Colour(0xff082f49), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path wave;
                for (int i = 0; i <= 24; ++i)
                {
                    const float t = static_cast<float>(i) / 24.0f;
                    const float x = b.getX() + 6.0f + t * (w - 12.0f);
                    const float y = cy - std::sin(t * juce::MathConstants<float>::twoPi * 1.5f) * 16.0f;
                    if (i == 0) wave.startNewSubPath(x, y); else wave.lineTo(x, y);
                }
                g.setColour(juce::Colour(0x5522d3ee)); g.strokePath(wave, juce::PathStrokeType(6.5f));
                g.setColour(juce::Colour(0xff67e8f9)); g.strokePath(wave, juce::PathStrokeType(2.8f));
                break;
            }
            case TagPad: // Akai MPC / Launchpad RGB 3x3 grid
            {
                g.fillAll(juce::Colour(0xff18181b));
                const juce::Colour pads[9] = {
                    juce::Colour(0xfff43f5e), juce::Colour(0xfff97316), juce::Colour(0xfffacc15),
                    juce::Colour(0xff22c55e), juce::Colour(0xff06b6d4), juce::Colour(0xff3b82f6),
                    juce::Colour(0xff8b5cf6), juce::Colour(0xffec4899), juce::Colour(0xfff43f5e)
                };
                const float cell = (w - 22.0f) / 3.0f;
                for (int i = 0; i < 9; ++i)
                {
                    g.setColour(pads[i]);
                    g.fillRoundedRectangle(b.getX() + 8.0f + (i % 3) * (cell + 3.0f),
                                           b.getY() + 8.0f + (i / 3) * (cell + 3.0f), cell, cell, 3.0f);
                }
                break;
            }
            case Presets: // Apple iCloud sky + white cloud
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8), b.getTopLeft(), juce::Colour(0xff2563eb), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white);
                g.fillRoundedRectangle(cx - 19.0f, cy - 2.0f, 38.0f, 16.0f, 8.0f);
                g.fillEllipse(cx - 14.0f, cy - 13.0f, 20.0f, 20.0f);
                g.fillEllipse(cx + 1.0f,  cy - 8.0f,  14.0f, 14.0f);
                break;
            }
            case Settings: // Authentic iOS Settings 12-tooth gear
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xffd4d4d8), b.getTopLeft(), juce::Colour(0xff52525b), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff27272a));
                for (int i = 0; i < 12; ++i)
                {
                    const float a = i * (juce::MathConstants<float>::twoPi / 12.0f);
                    g.drawLine(cx + std::cos(a) * 11.0f, cy + std::sin(a) * 11.0f,
                               cx + std::cos(a) * 21.0f, cy + std::sin(a) * 21.0f, 4.2f);
                }
                g.fillEllipse(cx - 16.0f, cy - 16.0f, 32.0f, 32.0f);
                g.setColour(juce::Colour(0xffa1a1aa)); g.drawEllipse(cx - 11.0f, cy - 11.0f, 22.0f, 22.0f, 2.0f);
                g.setColour(juce::Colour(0xff18181b)); g.fillEllipse(cx - 6.0f, cy - 6.0f, 12.0f, 12.0f);
                break;
            }
            case Flappy: // Classic Flappy Bird
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8), b.getTopLeft(), juce::Colour(0xffbae6fd), b.getBottomLeft(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff22c55e)); g.fillRect(b.getRight() - 18.0f, cy + 4.0f, 14.0f, h * 0.5f);
                g.setColour(juce::Colour(0xff15803d)); g.fillRect(b.getRight() - 20.0f, cy + 2.0f, 18.0f, 7.0f);
                g.setColour(juce::Colour(0xfffacc15)); g.fillEllipse(cx - 18.0f, cy - 14.0f, 26.0f, 22.0f);
                g.setColour(juce::Colours::white);     g.fillEllipse(cx - 3.0f, cy - 12.0f, 10.0f, 10.0f);
                g.setColour(juce::Colours::black);     g.fillEllipse(cx + 1.5f, cy - 9.0f, 4.0f, 4.0f);
                g.setColour(juce::Colour(0xfff97316)); g.fillRoundedRectangle(cx + 4.0f, cy - 3.0f, 10.0f, 6.0f, 2.5f);
                break;
            }
            case Snake: // Classic Google Snake
            {
                g.fillAll(juce::Colour(0xff4ade80));
                g.setColour(juce::Colour(0xff22c55e));
                const float tile = w / 4.0f;
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        if ((r + c) % 2 == 0) g.fillRect(b.getX() + c * tile, b.getY() + r * tile, tile, tile);
                g.setColour(juce::Colour(0xff2563eb));
                g.fillRoundedRectangle(b.getX() + 10.0f, cy + 4.0f, 34.0f, 12.0f, 6.0f);
                g.fillRoundedRectangle(b.getX() + 32.0f, cy - 14.0f, 12.0f, 30.0f, 6.0f);
                g.setColour(juce::Colours::white);
                g.fillEllipse(b.getX() + 34.0f, cy - 12.0f, 4.0f, 4.0f);
                g.fillEllipse(b.getX() + 39.0f, cy - 12.0f, 4.0f, 4.0f);
                g.setColour(juce::Colour(0xffef4444)); g.fillEllipse(b.getX() + 12.0f, cy - 16.0f, 13.0f, 13.0f);
                break;
            }

            // ==================================================================
            // OS 14 Living Phone Apps (23 - 33)
            // ==================================================================
            case CarPlay: // Apple CarPlay dashboard + car silhouette + play arrow
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0f172a), b.getTopLeft(), juce::Colour(0xff1e3a8a), b.getBottomRight(), false));
                g.fillRect(b);
                // Glowing cyan highway arc
                juce::Path arc; arc.addCentredArc(cx, cy + 20.0f, 26.0f, 16.0f, 0.0f, -1.2f, 1.2f, true);
                g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.75f)); g.strokePath(arc, juce::PathStrokeType(2.4f));
                // White car cabin + body
                g.setColour(juce::Colours::white);
                g.fillRoundedRectangle(cx - 18.0f, cy - 2.0f, 36.0f, 13.0f, 4.5f);
                juce::Path roof;
                roof.startNewSubPath(cx - 13.0f, cy - 2.0f); roof.lineTo(cx - 8.0f, cy - 12.0f);
                roof.lineTo(cx + 8.0f, cy - 12.0f); roof.lineTo(cx + 13.0f, cy - 2.0f); roof.closeSubPath();
                g.fillPath(roof);
                // Headlights & dark wheels
                g.setColour(juce::Colour(0xff1e3a8a));
                g.fillRoundedRectangle(cx - 9.0f, cy - 9.5f, 18.0f, 6.0f, 2.0f);
                g.setColour(juce::Colour(0xfffacc15));
                g.fillEllipse(cx - 14.5f, cy + 1.5f, 4.5f, 4.5f);
                g.fillEllipse(cx + 10.0f, cy + 1.5f, 4.5f, 4.5f);
                g.setColour(juce::Colour(0xff090d16));
                g.fillRoundedRectangle(cx - 15.0f, cy + 10.0f, 7.0f, 5.0f, 2.0f);
                g.fillRoundedRectangle(cx + 8.0f,  cy + 10.0f, 7.0f, 5.0f, 2.0f);
                break;
            }
            case Maps: // Apple Maps roads + park + blue GPS arrow
            {
                g.fillAll(juce::Colour(0xfffef3c7));
                g.setColour(juce::Colour(0xff4ade80)); g.fillRect(b.getX(), b.getY(), w * 0.48f, h * 0.55f);
                g.setColour(juce::Colour(0xfffbbf24)); g.fillRect(b.getX(), cy - 4.0f, w, 8.0f);
                g.setColour(juce::Colours::white);     g.fillRect(cx - 4.5f, b.getY(), 9.0f, h);
                g.setColour(juce::Colour(0xff2563eb)); g.fillRect(cx - 2.5f, cy, 5.0f, h * 0.5f);
                // Blue circular GPS pin with white navigation arrow
                g.setColour(juce::Colours::white);     g.fillEllipse(cx - 13.0f, cy - 13.0f, 26.0f, 26.0f);
                g.setColour(juce::Colour(0xff2563eb)); g.fillEllipse(cx - 10.5f, cy - 10.5f, 21.0f, 21.0f);
                juce::Path nav;
                nav.startNewSubPath(cx, cy - 7.0f); nav.lineTo(cx + 6.5f, cy + 6.0f);
                nav.lineTo(cx, cy + 2.5f); nav.lineTo(cx - 6.5f, cy + 6.0f); nav.closeSubPath();
                g.setColour(juce::Colours::white); g.fillPath(nav);
                break;
            }
            case Weather: // iOS Weather blue sky + sun + white cloud
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0284c7), b.getTopLeft(), juce::Colour(0xff60a5fa), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xfffacc15)); g.fillEllipse(cx - 16.0f, cy - 19.0f, 24.0f, 24.0f);
                g.setColour(juce::Colours::white.withAlpha(0.95f));
                g.fillRoundedRectangle(cx - 17.0f, cy + 1.0f, 36.0f, 15.0f, 7.5f);
                g.fillEllipse(cx - 11.0f, cy - 9.0f, 19.0f, 19.0f);
                g.fillEllipse(cx + 2.0f,  cy - 4.0f, 13.0f, 13.0f);
                break;
            }
            case Camera: // iOS Camera body + multi-ring glass lens
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe4e4e7), b.getTopLeft(), juce::Colour(0xff71717a), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff27272a));
                g.fillRoundedRectangle(cx - 21.0f, cy - 11.0f, 42.0f, 28.0f, 6.0f);
                g.fillRoundedRectangle(cx - 9.0f,  cy - 16.0f, 18.0f, 7.0f, 3.0f);
                g.setColour(juce::Colour(0xffa1a1aa)); g.drawEllipse(cx - 10.5f, cy - 7.5f, 21.0f, 21.0f, 2.2f);
                g.setColour(juce::Colour(0xff09090b)); g.fillEllipse(cx - 8.0f,  cy - 5.0f, 16.0f, 16.0f);
                g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.55f)); g.fillEllipse(cx - 4.0f, cy - 2.0f, 5.0f, 5.0f);
                g.setColour(juce::Colour(0xfffacc15)); g.fillEllipse(cx + 12.0f, cy - 8.0f, 4.0f, 4.0f);
                break;
            }
            case IMessage: // iOS Messages green speech bubble
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff67f582), b.getTopLeft(), juce::Colour(0xff16a34a), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white);
                g.fillEllipse(cx - 19.0f, cy - 16.0f, 38.0f, 29.0f);
                juce::Path tail;
                tail.startNewSubPath(cx - 10.0f, cy + 9.0f);
                tail.lineTo(cx - 17.0f, cy + 18.0f);
                tail.lineTo(cx - 1.0f,  cy + 12.0f);
                tail.closeSubPath();
                g.fillPath(tail);
                break;
            }
            case AppStore: // Apple App Store blue A-frame bars
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8), b.getTopLeft(), juce::Colour(0xff1d4ed8), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white);
                g.drawLine(cx - 14.0f, cy + 15.0f, cx + 1.0f,  cy - 16.0f, 4.4f);
                g.drawLine(cx + 14.0f, cy + 15.0f, cx - 1.0f,  cy - 16.0f, 4.4f);
                g.drawLine(cx - 17.0f, cy + 6.0f,  cx + 17.0f, cy + 6.0f,  4.4f);
                break;
            }
            case StandBy: // Pure vector OLED red dock clock + level meter (zero letters)
            {
                g.fillAll(juce::Colour(0xff050507));
                g.setColour(juce::Colour(0xffef4444).withAlpha(0.30f));
                g.drawRoundedRectangle(b.reduced(5.0f), 9.0f, 1.6f);
                // Minimalist glowing red analog dial on left + 3 level bars on right
                g.setColour(juce::Colour(0xffef4444));
                g.drawEllipse(cx - 19.0f, cy - 11.0f, 22.0f, 22.0f, 2.2f);
                g.drawLine(cx - 8.0f, cy, cx - 8.0f, cy - 7.0f, 2.0f);
                g.drawLine(cx - 8.0f, cy, cx - 2.0f, cy + 3.0f, 2.0f);
                g.fillRoundedRectangle(cx + 7.0f,  cy - 9.0f,  12.0f, 4.0f, 2.0f);
                g.fillRoundedRectangle(cx + 7.0f,  cy - 2.0f,  9.0f,  4.0f, 2.0f);
                g.fillRoundedRectangle(cx + 7.0f,  cy + 5.0f,  14.0f, 4.0f, 2.0f);
                break;
            }
            case Calculator: // Pure vector 2x2 geometric operator tiles (zero text)
            {
                g.fillAll(juce::Colour(0xff18181b));
                const float cell = (w - 20.0f) * 0.5f;
                const float x0 = b.getX() + 7.5f, y0 = b.getY() + 7.5f;
                auto drawBg = [&](float tx, float ty, juce::Colour bg) { g.setColour(bg); g.fillRoundedRectangle(tx, ty, cell, cell, 5.0f); };
                drawBg(x0, y0, juce::Colour(0xff3f3f46));
                drawBg(x0 + cell + 5.0f, y0, juce::Colour(0xff3f3f46));
                drawBg(x0, y0 + cell + 5.0f, juce::Colour(0xff3f3f46));
                drawBg(x0 + cell + 5.0f, y0 + cell + 5.0f, juce::Colour(0xfff97316));
                g.setColour(juce::Colours::white);
                const float c1x = x0 + cell * 0.5f, c1y = y0 + cell * 0.5f;
                const float c2x = x0 + cell * 1.5f + 5.0f, c2y = y0 + cell * 1.5f + 5.0f;
                // Plus
                g.drawLine(c1x - 4.5f, c1y, c1x + 4.5f, c1y, 2.2f);
                g.drawLine(c1x, c1y - 4.5f, c1x, c1y + 4.5f, 2.2f);
                // Minus
                g.drawLine(c2x - 4.5f, c1y, c2x + 4.5f, c1y, 2.2f);
                // Multiply
                g.drawLine(c1x - 3.8f, c2y - 3.8f, c1x + 3.8f, c2y + 3.8f, 2.2f);
                g.drawLine(c1x + 3.8f, c2y - 3.8f, c1x - 3.8f, c2y + 3.8f, 2.2f);
                // Equals
                g.drawLine(c2x - 4.5f, c2y - 2.3f, c2x + 4.5f, c2y - 2.3f, 2.2f);
                g.drawLine(c2x - 4.5f, c2y + 2.3f, c2x + 4.5f, c2y + 2.3f, 2.2f);
                break;
            }
            case Clock: // iOS Analog Clock face
            {
                g.fillAll(juce::Colour(0xff09090b));
                g.setColour(juce::Colours::white); g.fillEllipse(cx - 21.0f, cy - 21.0f, 42.0f, 42.0f);
                g.setColour(juce::Colour(0xff18181b));
                g.drawLine(cx, cy, cx - 8.0f, cy - 8.0f, 2.8f); // Hour hand
                g.drawLine(cx, cy, cx + 11.0f, cy - 11.0f, 2.2f); // Minute hand
                g.setColour(juce::Colour(0xfff97316));
                g.drawLine(cx, cy, cx + 14.0f, cy + 7.0f, 1.4f); // Second hand
                g.fillEllipse(cx - 2.5f, cy - 2.5f, 5.0f, 5.0f);
                break;
            }
            case Notes: // iOS Yellow-Header Lined Notepad
            {
                g.fillAll(juce::Colour(0xfffafaf9));
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xfffacc15), b.getTopLeft(), juce::Colour(0xffeab308), b.getTopRight(), false));
                g.fillRect(b.withHeight(17.0f));
                g.setColour(juce::Colour(0xffcbd5e1));
                for (int i = 0; i < 4; ++i)
                    g.drawHorizontalLine(static_cast<int>(b.getY() + 26.0f + i * 9.5f), b.getX() + 7.0f, b.getRight() - 7.0f);
                break;
            }
            case ScreenTime: // iOS Screen Time purple hourglass
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff6366f1), b.getTopLeft(), juce::Colour(0xff312e81), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white);
                g.fillRoundedRectangle(cx - 14.0f, cy - 18.0f, 28.0f, 4.0f, 2.0f);
                g.fillRoundedRectangle(cx - 14.0f, cy + 14.0f, 28.0f, 4.0f, 2.0f);
                juce::Path topTri, botTri;
                topTri.startNewSubPath(cx - 11.0f, cy - 14.0f); topTri.lineTo(cx + 11.0f, cy - 14.0f); topTri.lineTo(cx, cy); topTri.closeSubPath();
                botTri.startNewSubPath(cx - 11.0f, cy + 14.0f); botTri.lineTo(cx + 11.0f, cy + 14.0f); botTri.lineTo(cx, cy); botTri.closeSubPath();
                g.setColour(juce::Colours::white.withAlpha(0.85f)); g.fillPath(topTri);
                g.setColour(juce::Colour(0xff38bdf8)); g.fillPath(botTri);
                break;
            }

            // ==================================================================
            // OS 15 Core Engine Apps (34 - 38)
            // ==================================================================
            case VoiceMemos: // iOS Voice Memos dark waveform + red line
            {
                g.fillAll(juce::Colour(0xff09090b));
                g.setColour(juce::Colour(0xffef4444)); g.drawHorizontalLine(static_cast<int>(cy), b.getX() + 5.0f, b.getRight() - 5.0f);
                const float bars[9] = { 6.0f, 14.0f, 28.0f, 18.0f, 38.0f, 22.0f, 30.0f, 12.0f, 6.0f };
                for (int i = 0; i < 9; ++i)
                {
                    const float x = b.getX() + 9.0f + i * ((w - 18.0f) / 8.0f);
                    g.setColour(i == 4 ? juce::Colour(0xffef4444) : juce::Colours::white);
                    g.fillRoundedRectangle(x - 1.5f, cy - bars[i] * 0.5f, 3.0f, bars[i], 1.5f);
                }
                break;
            }
            case FindMy: // Apple Find My green radar rings + blue center dot
            {
                g.fillAll(juce::Colour(0xff052e16));
                g.setColour(juce::Colour(0xff22c55e).withAlpha(0.35f)); g.fillEllipse(cx - 22.0f, cy - 22.0f, 44.0f, 44.0f);
                g.setColour(juce::Colour(0xff4ade80).withAlpha(0.55f)); g.fillEllipse(cx - 14.0f, cy - 14.0f, 28.0f, 28.0f);
                juce::Path wedge; wedge.addPieSegment(cx - 22.0f, cy - 22.0f, 44.0f, 44.0f, -0.5f, 0.45f, 0.0f);
                g.setColour(juce::Colour(0x664ade80)); g.fillPath(wedge);
                g.setColour(juce::Colours::white);     g.fillEllipse(cx - 7.0f, cy - 7.0f, 14.0f, 14.0f);
                g.setColour(juce::Colour(0xff2563eb)); g.fillEllipse(cx - 4.5f, cy - 4.5f, 9.0f, 9.0f);
                break;
            }
            case Porkzam: // Shazam interlocking white S-arcs on cyan/blue
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff06b6d4), b.getTopLeft(), juce::Colour(0xff1d4ed8), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path a1, a2;
                a1.addCentredArc(cx - 3.0f, cy - 4.0f, 11.0f, 11.0f, 0.0f, -2.5f, 0.9f, true);
                a2.addCentredArc(cx + 3.0f, cy + 4.0f, 11.0f, 11.0f, 0.0f,  0.6f, 4.0f, true);
                g.setColour(juce::Colours::white);
                g.strokePath(a1, juce::PathStrokeType(4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.strokePath(a2, juce::PathStrokeType(4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case FaceID: // Apple Face ID green viewfinder brackets + face
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff064e3b), b.getTopLeft(), juce::Colour(0xff022c22), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff34d399));
                const float s = 16.0f, arm = 9.0f;
                // 4 corner brackets
                g.drawLine(cx - s, cy - s, cx - s + arm, cy - s, 3.0f); g.drawLine(cx - s, cy - s, cx - s, cy - s + arm, 3.0f);
                g.drawLine(cx + s, cy - s, cx + s - arm, cy - s, 3.0f); g.drawLine(cx + s, cy - s, cx + s, cy - s + arm, 3.0f);
                g.drawLine(cx - s, cy + s, cx - s + arm, cy + s, 3.0f); g.drawLine(cx - s, cy + s, cx - s, cy + s - arm, 3.0f);
                g.drawLine(cx + s, cy + s, cx + s - arm, cy + s, 3.0f); g.drawLine(cx + s, cy + s, cx + s, cy + s - arm, 3.0f);
                // Minimalist Face ID eyes + smile
                g.fillEllipse(cx - 7.0f, cy - 6.0f, 3.5f, 5.0f);
                g.fillEllipse(cx + 3.5f, cy - 6.0f, 3.5f, 5.0f);
                juce::Path smile; smile.addCentredArc(cx, cy + 2.0f, 7.5f, 6.0f, 0.0f, 2.2f, 4.1f, true);
                g.strokePath(smile, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case AirDrop: // Apple AirDrop concentric blue broadcast arcs
            {
                g.setGradientFill(juce::ColourGradient(juce::Colours::white, b.getTopLeft(), juce::Colour(0xffe0f2fe), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff2563eb));
                for (int i = 1; i <= 3; ++i)
                {
                    juce::Path ring;
                    ring.addCentredArc(cx, cy + 6.0f, i * 6.8f, i * 6.8f, 0.0f, -2.35f, 2.35f, true);
                    g.strokePath(ring, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                g.fillEllipse(cx - 3.5f, cy + 2.5f, 7.0f, 7.0f);
                break;
            }
            case Wallet: // Authentic Apple Wallet stacked colorful cards
            {
                g.fillAll(juce::Colour(0xff18181b));
                g.setColour(juce::Colour(0xff38bdf8)); g.fillRoundedRectangle(b.getX() + 8.0f, b.getY() + 10.0f, w - 16.0f, 16.0f, 4.0f);
                g.setColour(juce::Colour(0xfffacc15)); g.fillRoundedRectangle(b.getX() + 8.0f, b.getY() + 16.0f, w - 16.0f, 16.0f, 4.0f);
                g.setColour(juce::Colour(0xff4ade80)); g.fillRoundedRectangle(b.getX() + 8.0f, b.getY() + 22.0f, w - 16.0f, 16.0f, 4.0f);
                g.setColour(juce::Colour(0xfff97316)); g.fillRoundedRectangle(b.getX() + 8.0f, b.getY() + 28.0f, w - 16.0f, 16.0f, 4.0f);
                g.setColour(juce::Colour(0xff27272a)); g.fillRoundedRectangle(b.getX() + 6.0f, cy + 4.0f, w - 12.0f, h * 0.44f, 6.0f);
                g.setColour(juce::Colour(0xff18181b)); g.fillEllipse(cx - 8.0f, cy + 1.0f, 16.0f, 10.0f);
                break;
            }
            case Stocks: // Pure vector glowing candlestick chart + trend line (zero letters)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff111827), b.getTopLeft(), juce::Colour(0xff020617), b.getBottomRight(), false));
                g.fillRect(b);
                // Grid lines
                g.setColour(juce::Colours::white.withAlpha(0.10f));
                g.drawHorizontalLine(static_cast<int>(cy), b.getX() + 6.0f, b.getRight() - 6.0f);
                // 4 candlesticks (green/red)
                const float xs[4]  = { cx - 15.0f, cx - 5.0f, cx + 5.0f, cx + 15.0f };
                const float ys[4]  = { cy + 2.0f,  cy - 4.0f, cy + 1.0f, cy - 13.0f };
                const float hs[4]  = { 14.0f,      12.0f,     10.0f,     18.0f };
                const bool  up[4]  = { true,       false,     true,      true };
                for (int i = 0; i < 4; ++i)
                {
                    const auto col = up[i] ? juce::Colour(0xff22c55e) : juce::Colour(0xffef4444);
                    g.setColour(col);
                    g.drawVerticalLine(static_cast<int>(xs[i]), ys[i] - 4.0f, ys[i] + hs[i] + 4.0f);
                    g.fillRoundedRectangle(xs[i] - 3.0f, ys[i], 6.0f, hs[i], 1.5f);
                }
                // Cyan trend overlay
                juce::Path tr;
                tr.startNewSubPath(b.getX() + 6.0f, cy + 14.0f);
                tr.lineTo(cx - 5.0f, cy + 2.0f);
                tr.lineTo(cx + 4.0f, cy + 6.0f);
                tr.lineTo(b.getRight() - 6.0f, cy - 15.0f);
                g.setColour(juce::Colour(0xff38bdf8));
                g.strokePath(tr, juce::PathStrokeType(2.2f));
                break;
            }
            case PawHouse: // Pure vector 3D Shiba/Paw icon on warm coral-amber glass (zero letters)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xfffb923c), b.getTopLeft(), juce::Colour(0xffdb2777), b.getBottomRight(), false));
                g.fillRect(b);
                // Soft internal shadow under paw
                g.setColour(juce::Colours::black.withAlpha(0.24f));
                g.fillEllipse(cx - 13.0f, cy + 0.5f, 26.0f, 19.0f);
                // Crisp white main paw pad
                g.setColour(juce::Colours::white);
                g.fillEllipse(cx - 13.0f, cy - 1.5f, 26.0f, 19.0f);
                // 4 adorable toe beans arranged in an arc
                const float toes[4][2] = {
                    { cx - 15.5f, cy - 6.5f },
                    { cx - 6.0f,  cy - 14.5f },
                    { cx + 6.0f,  cy - 14.5f },
                    { cx + 15.5f, cy - 6.5f }
                };
                for (int i = 0; i < 4; ++i)
                {
                    g.setColour(juce::Colours::black.withAlpha(0.18f));
                    g.fillEllipse(toes[i][0] - 4.4f, toes[i][1] - 4.0f, 8.8f, 10.6f);
                    g.setColour(juce::Colours::white);
                    g.fillEllipse(toes[i][0] - 4.4f, toes[i][1] - 5.2f, 8.8f, 10.4f);
                }
                // Little pink heart inside the center pad
                g.setColour(juce::Colour(0xfff43f5e));
                g.fillEllipse(cx - 4.5f, cy + 3.0f, 5.0f, 5.0f);
                g.fillEllipse(cx - 0.5f, cy + 3.0f, 5.0f, 5.0f);
                juce::Path htri;
                htri.startNewSubPath(cx - 4.2f, cy + 6.2f);
                htri.lineTo(cx + 4.2f, cy + 6.2f);
                htri.lineTo(cx, cy + 11.2f);
                htri.closeSubPath();
                g.fillPath(htri);
                break;
            }
        }
    }

    Kind kind;
};
