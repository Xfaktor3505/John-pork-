#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <functional>

// ==============================================================================
// Authentic Original-App & Plugin Rendition Icons (PhoneVerb OS 15.0)
// Supports Right-Click FX Toggle, Jiggle-Mode Reordering, Offload Badge & iOS 6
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
        VoiceMemos, FindMy, Porkzam, FaceID, AirDrop
    };

    TrapIconButton(const juce::String& label, Kind iconKind)
        : juce::Button(label), kind(iconKind) {}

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

        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(box.translated(0.0f, 4.0f), r);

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

            if (retroSkin)
            {
                g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.45f), box.getX(), box.getY(),
                                                       juce::Colours::white.withAlpha(0.08f), box.getX(), box.getCentreY(), false));
                g.fillEllipse(box.getX() - 10.0f, box.getY() - 14.0f, box.getWidth() + 20.0f, box.getHeight() * 0.68f);
            }
            else
            {
                g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.16f), box.getX(), box.getY(),
                                                       juce::Colours::transparentBlack, box.getX(), box.getY() + box.getHeight() * 0.42f, false));
                g.fillRect(box.withHeight(box.getHeight() * 0.42f));
            }

            if (hover)
            {
                g.setColour(juce::Colours::white.withAlpha(0.12f));
                g.fillRect(box);
            }
            g.restoreState();
        }

        g.setColour(juce::Colours::white.withAlpha(0.24f));
        g.drawRoundedRectangle(box, r, 1.0f);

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
            g.drawText(juce::String(chainIndex), static_cast<int>(box.getRight() - 17.0f), static_cast<int>(box.getBottom() - 15.0f), 18, 15, juce::Justification::centred);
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
        auto badge = [&](juce::Colour c1, juce::Colour c2, const juce::String& txt, float fsz = 20.0f)
        {
            g.setGradientFill(juce::ColourGradient(c1, b.getTopLeft(), c2, b.getBottomRight(), false));
            g.fillRect(b);
            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(fsz, juce::Font::bold));
            g.drawText(txt, b.toNearestInt(), juce::Justification::centred);
        };

        switch (kind)
        {
            case Phone:      badge(juce::Colour(0xff67f582), juce::Colour(0xff16a34a), "CALL", 14.0f); break;
            case Insta:      badge(juce::Colour(0xff4f5bd5), juce::Colour(0xffd62976), "IG", 22.0f); break;
            case EQ:         badge(juce::Colour(0xff20222a), juce::Colour(0xff0b0c10), "Q4", 22.0f); break;
            case Googol:     badge(juce::Colour(0xffea4335), juce::Colour(0xff4285f4), "G", 26.0f); break;
            case Subway:     badge(juce::Colour(0xff0284c7), juce::Colour(0xfffacc15), "S", 28.0f); break;
            case RVox:       badge(juce::Colour(0xff0d9488), juce::Colour(0xff1e293b), "RV", 20.0f); break;
            case Ozone:      badge(juce::Colour(0xff0f172a), juce::Colour(0xff38bdf8), "OZ", 20.0f); break;
            case Half:       badge(juce::Colour(0xff134e4a), juce::Colour(0xff090d16), "1/2", 18.0f); break;
            case Super:      badge(juce::Colour(0xff335c67), juce::Colour(0xff162432), "SM", 20.0f); break;
            case OTT:        badge(juce::Colour(0xff27272a), juce::Colour(0xff22d3ee), "OTT", 16.0f); break;
            case RC20:       badge(juce::Colour(0xffef4444), juce::Colour(0xfffacc15), "RC20", 14.0f); break;
            case GrossBeat:  badge(juce::Colour(0xfff97316), juce::Colour(0xff1e242c), "GB", 20.0f); break;
            case Shaper:     badge(juce::Colour(0xff3b0764), juce::Colour(0xfff472b6), "SB", 20.0f); break;
            case Sat:        badge(juce::Colour(0xff9a3412), juce::Colour(0xff1c0a06), "FRY", 15.0f); break;
            case Bit:        badge(juce::Colour(0xff6b21a8), juce::Colour(0xff1e1b4b), "8B", 20.0f); break;
            case Delay:      badge(juce::Colour(0xff4338ca), juce::Colour(0xff1e1b4b), "DLY", 15.0f); break;
            case Candy:      badge(juce::Colour(0xff0369a1), juce::Colour(0xff22d3ee), "WC", 20.0f); break;
            case TagPad:     badge(juce::Colour(0xffec4899), juce::Colour(0xff18181b), "MPC", 15.0f); break;
            case Presets:    badge(juce::Colour(0xff38bdf8), juce::Colour(0xff2563eb), "CLD", 15.0f); break;
            case Settings:   badge(juce::Colour(0xffd4d4d8), juce::Colour(0xff52525b), "SET", 15.0f); break;
            case Flappy:     badge(juce::Colour(0xff38bdf8), juce::Colour(0xfffacc15), "FP", 20.0f); break;
            case Snake:      badge(juce::Colour(0xff4ade80), juce::Colour(0xff15803d), "SNK", 15.0f); break;
            case CarPlay:    badge(juce::Colour(0xff1d4ed8), juce::Colour(0xff0f172a), "CAR", 15.0f); break;
            case Maps:       badge(juce::Colour(0xff22c55e), juce::Colour(0xff0284c7), "MAP", 15.0f); break;
            case Weather:    badge(juce::Colour(0xff38bdf8), juce::Colour(0xff1e3a8a), "72F", 16.0f); break;
            case Camera:     badge(juce::Colour(0xff52525b), juce::Colour(0xff18181b), "CAM", 15.0f); break;
            case IMessage:   badge(juce::Colour(0xff4ade80), juce::Colour(0xff16a34a), "MSG", 15.0f); break;
            case AppStore:   badge(juce::Colour(0xff3b82f6), juce::Colour(0xff1d4ed8), "APP", 15.0f); break;
            case StandBy:    badge(juce::Colour(0xff18181b), juce::Colour(0xffef4444), "STB", 15.0f); break;
            case Calculator: badge(juce::Colour(0xff27272a), juce::Colour(0xfff97316), "+/-", 18.0f); break;
            case Clock:      badge(juce::Colour(0xff09090b), juce::Colour(0xfff97316), "10m", 16.0f); break;
            case Notes:      badge(juce::Colour(0xfffacc15), juce::Colour(0xff713f12), "NOT", 15.0f); break;
            case ScreenTime: badge(juce::Colour(0xff8b5cf6), juce::Colour(0xff312e81), "ST", 20.0f); break;
            case VoiceMemos: badge(juce::Colour(0xff18181b), juce::Colour(0xffdc2626), "REC", 15.0f); break;
            case FindMy:     badge(juce::Colour(0xff16a34a), juce::Colour(0xff064e3b), "FND", 15.0f); break;
            case Porkzam:    badge(juce::Colour(0xff0284c7), juce::Colour(0xff1d4ed8), "ZAM", 15.0f); break;
            case FaceID:     badge(juce::Colour(0xff10b981), juce::Colour(0xff047857), "ID", 22.0f); break;
            case AirDrop:    badge(juce::Colour(0xff38bdf8), juce::Colour(0xff2563eb), "AIR", 15.0f); break;
        }
    }

    Kind kind;
};
