#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

// ==============================================================================
// Authentic Original-App & Plugin Rendition Icons (PhoneVerb OS 13.0)
// ==============================================================================
class TrapIconButton : public juce::Button
{
public:
    enum Kind
    {
        Phone, Insta, EQ, Googol, Subway,
        RVox, Ozone, Half, Super, OTT, RC20, GrossBeat, Shaper,
        Sat, Bit, Delay, Candy, TagPad, Presets, Settings, Flappy, Snake
    };

    TrapIconButton(const juce::String& label, Kind iconKind)
        : juce::Button(label), kind(iconKind)
    {
    }

    bool isActiveDot = false;

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        auto box = area.removeFromTop(area.getWidth()).reduced(5.0f);
        if (down) box = box.reduced(2.2f);
        const float r = 15.0f;

        // Soft iOS icon drop shadow
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(box.translated(0.0f, 4.0f), r);

        // Clip inside squircle for clean artwork
        {
            juce::Path clip;
            clip.addRoundedRectangle(box, r);
            g.saveState();
            g.reduceClipRegion(clip);
            drawIconArt(g, box);

            // Subtle iOS glass top highlight
            g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.16f), box.getX(), box.getY(),
                                                   juce::Colours::transparentBlack, box.getX(), box.getY() + box.getHeight() * 0.42f, false));
            g.fillRect(box.withHeight(box.getHeight() * 0.42f));

            if (hover)
            {
                g.setColour(juce::Colours::white.withAlpha(0.12f));
                g.fillRect(box);
            }
            g.restoreState();
        }

        g.setColour(juce::Colours::white.withAlpha(0.24f));
        g.drawRoundedRectangle(box, r, 1.0f);

        // Active FX indicator dot
        if (isActiveDot)
        {
            const float dx = box.getRight() - 10.0f, dy = box.getY() + 1.0f;
            g.setColour(juce::Colours::black.withAlpha(0.65f));
            g.fillEllipse(dx - 1.5f, dy - 1.5f, 13.0f, 13.0f);
            g.setColour(juce::Colour(0xff22c55e));
            g.fillEllipse(dx, dy, 10.0f, 10.0f);
        }

        // Home screen app label with subtle shadow
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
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
            case Phone: // iOS Phone App rendition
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
            case Insta: // Instagram App rendition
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
            case EQ: // FabFilter Pro-Q 4 rendition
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
                g.setColour(juce::Colour(0x44facc15));
                g.fillPath(fill);
                g.setColour(juce::Colour(0xfffacc15));
                g.strokePath(curve, juce::PathStrokeType(2.8f));
                g.setColour(juce::Colour(0xfff59e0b));
                g.fillEllipse(cx - 4.5f, cy - 20.5f, 9.0f, 9.0f);
                g.setColour(juce::Colours::white);
                g.drawEllipse(cx - 4.5f, cy - 20.5f, 9.0f, 9.0f, 1.3f);
                break;
            }
            case Googol: // Google Chrome rendition
            {
                g.fillAll(juce::Colours::white);
                const float R = w * 0.36f;
                auto drawSector = [&](float a0, float a1, juce::Colour col)
                {
                    juce::Path s;
                    s.addPieSegment(cx - R, cy - R, R * 2.0f, R * 2.0f, a0, a1, 0.0f);
                    g.setColour(col);
                    g.fillPath(s);
                };
                drawSector(-2.09f, 0.0f,  juce::Colour(0xffea4335)); // Red
                drawSector(0.0f,   2.09f, juce::Colour(0xfffbbc05)); // Yellow
                drawSector(2.09f,  4.19f, juce::Colour(0xff34a853)); // Green
                g.setColour(juce::Colours::white);
                g.fillEllipse(cx - 11.5f, cy - 11.5f, 23.0f, 23.0f);
                g.setColour(juce::Colour(0xff4285f4));
                g.fillEllipse(cx - 8.5f, cy - 8.5f, 17.0f, 17.0f);
                break;
            }
            case Subway: // Subway Surfers rendition
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0284c7), b.getTopLeft(), juce::Colour(0xff0f172a), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white.withAlpha(0.28f));
                g.drawLine(cx - 6.0f, b.getY() + 14.0f, b.getX() + 7.0f, b.getBottom(), 2.2f);
                g.drawLine(cx + 6.0f, b.getY() + 14.0f, b.getRight() - 7.0f, b.getBottom(), 2.2f);
                g.setFont(juce::FontOptions(34.0f, juce::Font::bold));
                g.setColour(juce::Colour(0xffea580c));
                g.drawText("S", b.translated(2.0f, 2.0f).toNearestInt(), juce::Justification::centred);
                g.setColour(juce::Colour(0xfffacc15));
                g.drawText("S", b.toNearestInt(), juce::Justification::centred);
                g.setColour(juce::Colour(0xfffacc15));
                g.fillEllipse(b.getRight() - 16.0f, b.getY() + 7.0f, 10.0f, 10.0f);
                g.setColour(juce::Colour(0xffb45309));
                g.drawEllipse(b.getRight() - 16.0f, b.getY() + 7.0f, 10.0f, 10.0f, 1.3f);
                break;
            }
            case RVox: // Waves R-Vox rendition (3 faders + amber GR bar)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff475569), b.getTopLeft(), juce::Colour(0xff1e293b), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff0d9488));
                g.fillRect(b.withHeight(13.0f));
                const float fx[3] = { cx - 15.0f, cx, cx + 15.0f };
                const float fy[3] = { cy + 8.0f, cy - 3.0f, cy - 10.0f };
                for (int i = 0; i < 3; ++i)
                {
                    g.setColour(juce::Colour(0xff0f172a));
                    g.fillRoundedRectangle(fx[i] - 3.0f, b.getY() + 18.0f, 6.0f, h - 26.0f, 2.0f);
                    g.setColour(i == 1 ? juce::Colour(0xfff59e0b) : juce::Colour(0xffcbd5e1));
                    g.fillRoundedRectangle(fx[i] - 5.5f, fy[i] - 4.0f, 11.0f, 8.0f, 2.0f);
                }
                break;
            }
            case Ozone: // iZotope Ozone rendition (glowing blue O-ring)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0f172a), b.getTopLeft(), juce::Colour(0xff020617), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0x4438bdf8));
                g.drawEllipse(cx - 19.0f, cy - 19.0f, 38.0f, 38.0f, 6.5f);
                g.setColour(juce::Colour(0xff38bdf8));
                g.drawEllipse(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f, 3.0f);
                g.setColour(juce::Colour(0xff60a5fa));
                for (int i = -2; i <= 2; ++i)
                {
                    const float bh = 18.0f - std::abs(i) * 4.5f;
                    g.fillRoundedRectangle(cx + i * 5.0f - 1.5f, cy - bh * 0.5f, 3.0f, bh, 1.5f);
                }
                break;
            }
            case Half: // Cableguys HalfTime rendition (cyan 1/2 dial)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff134e4a), b.getTopLeft(), juce::Colour(0xff090d16), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path arc;
                arc.addCentredArc(cx, cy, 20.0f, 20.0f, 0.0f, 0.4f, 5.4f, true);
                g.setColour(juce::Colour(0xff22d3ee));
                g.strokePath(arc, juce::PathStrokeType(3.2f));
                g.setColour(juce::Colours::white);
                g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
                g.drawText("1/2", b.toNearestInt(), juce::Justification::centred);
                break;
            }
            case Super: // Valhalla Supermassive rendition (flat retro cosmos)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff335c67), b.getTopLeft(), juce::Colour(0xff162432), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white.withAlpha(0.32f));
                g.drawEllipse(cx - 21.0f, cy - 21.0f, 42.0f, 42.0f, 1.5f);
                g.setColour(juce::Colours::white.withAlpha(0.65f));
                g.drawEllipse(cx - 13.0f, cy - 13.0f, 26.0f, 26.0f, 2.0f);
                g.setColour(juce::Colour(0xffe0f2fe));
                g.fillEllipse(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f);
                g.fillEllipse(cx + 13.0f, cy - 15.0f, 4.0f, 4.0f);
                g.fillEllipse(cx - 16.0f, cy + 12.0f, 3.5f, 3.5f);
                break;
            }
            case OTT: // Xfer OTT rendition (3-band neon meters)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff27272a), b.getTopLeft(), juce::Colour(0xff09090b), b.getBottomRight(), false));
                g.fillRect(b);
                const juce::Colour cols[3] = { juce::Colour(0xff22d3ee), juce::Colour(0xff4ade80), juce::Colour(0xfffacc15) };
                const float widths[3] = { 0.80f, 0.62f, 0.90f };
                for (int i = 0; i < 3; ++i)
                {
                    const float y = b.getY() + 14.0f + i * 14.0f;
                    g.setColour(juce::Colours::black.withAlpha(0.55f));
                    g.fillRoundedRectangle(b.getX() + 9.0f, y, w - 18.0f, 9.0f, 3.0f);
                    g.setColour(cols[i]);
                    g.fillRoundedRectangle(b.getX() + 9.0f, y, (w - 18.0f) * widths[i], 9.0f, 3.0f);
                }
                break;
            }
            case RC20: // XLN RC-20 Retro Color rendition (VHS stripes + reels)
            {
                g.fillAll(juce::Colour(0xff1c1917));
                const juce::Colour stripes[5] = {
                    juce::Colour(0xffef4444), juce::Colour(0xfff97316),
                    juce::Colour(0xfffacc15), juce::Colour(0xff22c55e), juce::Colour(0xff38bdf8)
                };
                for (int i = 0; i < 5; ++i)
                {
                    g.setColour(stripes[i]);
                    g.fillRect(b.getX(), b.getBottom() - 22.0f + i * 4.5f, w, 4.5f);
                }
                // Cassette reels
                g.setColour(juce::Colours::white.withAlpha(0.9f));
                g.drawEllipse(cx - 19.0f, cy - 17.0f, 16.0f, 16.0f, 2.4f);
                g.drawEllipse(cx + 3.0f,  cy - 17.0f, 16.0f, 16.0f, 2.4f);
                g.fillEllipse(cx - 13.0f, cy - 11.0f, 4.0f, 4.0f);
                g.fillEllipse(cx + 9.0f,  cy - 11.0f, 4.0f, 4.0f);
                break;
            }
            case GrossBeat: // FL Studio Gross Beat rendition (orange step grid)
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
                p.lineTo(cx, cy);
                p.lineTo(cx, b.getY() + 18.0f);
                p.lineTo(b.getRight() - 7.0f, b.getBottom() - 12.0f);
                g.setColour(juce::Colour(0xfff97316));
                g.strokePath(p, juce::PathStrokeType(3.2f));
                g.setColour(juce::Colours::white);
                g.fillEllipse(cx - 3.5f, cy - 3.5f, 7.0f, 7.0f);
                break;
            }
            case Shaper: // Cableguys ShaperBox rendition (magenta LFO curve)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3b0764), b.getTopLeft(), juce::Colour(0xff0f172a), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path p;
                p.startNewSubPath(b.getX() + 6.0f, b.getBottom() - 12.0f);
                p.quadraticTo(cx - 8.0f, b.getY() + 10.0f, cx, b.getY() + 14.0f);
                p.lineTo(cx, b.getBottom() - 12.0f);
                p.quadraticTo(cx + 12.0f, b.getY() + 12.0f, b.getRight() - 6.0f, b.getY() + 14.0f);
                g.setColour(juce::Colour(0xfff472b6));
                g.strokePath(p, juce::PathStrokeType(3.0f));
                g.setColour(juce::Colour(0xff38bdf8));
                g.fillEllipse(cx - 3.5f, b.getY() + 10.5f, 7.0f, 7.0f);
                break;
            }
            case Sat: // Soundtoys Decapitator / Saturator rendition
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff9a3412), b.getTopLeft(), juce::Colour(0xff1c0a06), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colour(0xff27272a));
                g.fillEllipse(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f);
                g.setColour(juce::Colour(0xfffb923c));
                g.drawEllipse(cx - 17.0f, cy - 17.0f, 34.0f, 34.0f, 2.6f);
                g.drawLine(cx, cy, cx + 10.0f, cy - 10.0f, 3.0f);
                g.setColour(juce::Colour(0xffef4444));
                g.fillEllipse(b.getRight() - 15.0f, b.getY() + 8.0f, 7.0f, 7.0f);
                break;
            }
            case Bit: // Bitcrusher / Lo-Fi 8-bit staircase rendition
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff6b21a8), b.getTopLeft(), juce::Colour(0xff1e1b4b), b.getBottomRight(), false));
                g.fillRect(b);
                juce::Path step;
                step.startNewSubPath(b.getX() + 8.0f, cy + 12.0f);
                step.lineTo(b.getX() + 18.0f, cy + 12.0f); step.lineTo(b.getX() + 18.0f, cy + 2.0f);
                step.lineTo(cx, cy + 2.0f); step.lineTo(cx, cy - 10.0f);
                step.lineTo(cx + 12.0f, cy - 10.0f); step.lineTo(cx + 12.0f, cy + 6.0f);
                step.lineTo(b.getRight() - 8.0f, cy + 6.0f);
                g.setColour(juce::Colour(0xffe879f9));
                g.strokePath(step, juce::PathStrokeType(3.2f));
                break;
            }
            case Delay: // Echo / Delay cascading ripples
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4338ca), b.getTopLeft(), juce::Colour(0xff1e1b4b), b.getBottomRight(), false));
                g.fillRect(b);
                for (int i = 0; i < 4; ++i)
                {
                    const float off = -9.0f + i * 6.0f;
                    const float rad = 14.0f - i * 2.0f;
                    g.setColour(juce::Colour(0xffa5b4fc).withAlpha(1.0f - i * 0.22f));
                    g.drawEllipse(cx + off - rad, cy + off - rad, rad * 2.0f, rad * 2.0f, 2.4f);
                }
                break;
            }
            case Candy: // FL Studio Wave Candy rendition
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
                g.setColour(juce::Colour(0x5522d3ee));
                g.strokePath(wave, juce::PathStrokeType(6.5f));
                g.setColour(juce::Colour(0xff67e8f9));
                g.strokePath(wave, juce::PathStrokeType(2.8f));
                break;
            }
            case TagPad: // Akai MPC / Launchpad RGB 3x3 Grid rendition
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
            case Presets: // Apple iCloud / CloudVault rendition
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8), b.getTopLeft(), juce::Colour(0xff2563eb), b.getBottomRight(), false));
                g.fillRect(b);
                g.setColour(juce::Colours::white);
                g.fillRoundedRectangle(cx - 19.0f, cy - 2.0f, 38.0f, 16.0f, 8.0f);
                g.fillEllipse(cx - 14.0f, cy - 13.0f, 20.0f, 20.0f);
                g.fillEllipse(cx + 1.0f,  cy - 8.0f,  14.0f, 14.0f);
                break;
            }
            case Settings: // Authentic iOS Settings Gear rendition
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
                g.setColour(juce::Colour(0xffa1a1aa));
                g.drawEllipse(cx - 11.0f, cy - 11.0f, 22.0f, 22.0f, 2.0f);
                g.setColour(juce::Colour(0xff18181b));
                g.fillEllipse(cx - 6.0f, cy - 6.0f, 12.0f, 12.0f);
                break;
            }
            case Flappy: // Classic Flappy Bird rendition
            {
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8), b.getTopLeft(), juce::Colour(0xffbae6fd), b.getBottomLeft(), false));
                g.fillRect(b);
                // Green retro pipe
                g.setColour(juce::Colour(0xff22c55e));
                g.fillRect(b.getRight() - 18.0f, cy + 4.0f, 14.0f, h * 0.5f);
                g.setColour(juce::Colour(0xff15803d));
                g.fillRect(b.getRight() - 20.0f, cy + 2.0f, 18.0f, 7.0f);
                // Cute Flappy bird body
                g.setColour(juce::Colour(0xfffacc15));
                g.fillEllipse(cx - 18.0f, cy - 14.0f, 26.0f, 22.0f);
                g.setColour(juce::Colours::white);
                g.fillEllipse(cx - 3.0f, cy - 12.0f, 10.0f, 10.0f);
                g.setColour(juce::Colours::black);
                g.fillEllipse(cx + 1.5f, cy - 9.0f, 4.0f, 4.0f);
                g.setColour(juce::Colour(0xfff97316));
                g.fillRoundedRectangle(cx + 4.0f, cy - 3.0f, 10.0f, 6.0f, 2.5f);
                break;
            }
            case Snake: // Classic Google Snake rendition
            {
                g.fillAll(juce::Colour(0xff4ade80));
                g.setColour(juce::Colour(0xff22c55e));
                const float tile = w / 4.0f;
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        if ((r + c) % 2 == 0)
                            g.fillRect(b.getX() + c * tile, b.getY() + r * tile, tile, tile);
                // Blue snake body
                g.setColour(juce::Colour(0xff2563eb));
                g.fillRoundedRectangle(b.getX() + 10.0f, cy + 4.0f, 34.0f, 12.0f, 6.0f);
                g.fillRoundedRectangle(b.getX() + 32.0f, cy - 14.0f, 12.0f, 30.0f, 6.0f);
                g.setColour(juce::Colours::white);
                g.fillEllipse(b.getX() + 34.0f, cy - 12.0f, 4.0f, 4.0f);
                g.fillEllipse(b.getX() + 39.0f, cy - 12.0f, 4.0f, 4.0f);
                // Red apple
                g.setColour(juce::Colour(0xffef4444));
                g.fillEllipse(b.getX() + 12.0f, cy - 16.0f, 13.0f, 13.0f);
                break;
            }
        }
    }

    Kind kind;
};
