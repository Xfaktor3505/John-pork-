#pragma once
#include "OS14Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

// ==============================================================================
// 1. 40 Dog Breeds Database & Persistent Project State (Up to 2 Active Dogs)
// ==============================================================================
struct OS18DogBreed
{
    const char* name;
    const char* vibe;
    uint32_t primaryCol;
    uint32_t secondaryCol; // belly / cheeks / tuxedo / spots
    uint32_t earMaskCol;   // ears / facial mask
    int earStyle;          // 0=Pointy, 1=Floppy, 2=Bat, 3=Folded
    int tailStyle;         // 0=Curled, 1=Wagging, 2=Fluffy, 3=Bob
    int coatStyle;         // 0=Sleek, 1=Fluffy, 2=Curly, 3=Spotted
    float bodyLen;         // 0.85..1.35
    float sizeScale;       // 0.72..1.18
};

struct OS18DogSlot
{
    bool adopted = false;
    int breedIdx = 0;
    juce::String name = "Mochi";
    float hunger = 85.0f;     // 0..100 (100 = full)
    float happiness = 90.0f;  // 0..100
    float energy = 88.0f;     // 0..100
    bool roamOnHome = true;

    // Live animation state (UI thread only)
    float x = 130.0f;
    float dir = 1.0f;
    float walkPhase = 0.0f;
    float stateTimer = 2.0f;
    int action = 1; // 0=Sit/Idle, 1=Walk, 2=Sleep, 3=HappyHop
    float heartTimer = 0.0f;
    float treatTimer = 0.0f;
    float hopOffset = 0.0f;
};

struct OS18DogState
{
    static constexpr int NumBreeds = 40;
    static constexpr int MaxDogs   = 2;

    std::array<OS18DogSlot, MaxDogs> dogs;

    OS18DogState()
    {
        // Slot 1 starts with an adopted Shiba Inu so your Home Screen feels alive right away!
        dogs[0].adopted = true;
        dogs[0].breedIdx = 0; // Shiba Inu
        dogs[0].name = "Mochi";
        dogs[0].x = 120.0f;
        dogs[0].dir = 1.0f;

        dogs[1].adopted = false;
        dogs[1].breedIdx = 1; // Boston Terrier
        dogs[1].name = "Tux";
        dogs[1].x = 260.0f;
        dogs[1].dir = -1.0f;
    }

    static const OS18DogBreed& getBreed(int idx)
    {
        static const OS18DogBreed breeds[NumBreeds] = {
            // 1 - 10
            { "Shiba Inu",           "Bold & Loyal",       0xffd97736, 0xfffef3e2, 0xffb45309, 0, 0, 1, 1.00f, 0.92f },
            { "Boston Terrier",      "Tuxedo Gentleman",   0xff1c1f26, 0xfff8fafc, 0xff0f1117, 2, 3, 0, 0.92f, 0.85f },
            { "Maltipoo",            "Fluffy Cloud Pup",   0xfff5e6d3, 0xfffffbf5, 0xffd6bfa6, 1, 2, 2, 0.94f, 0.82f },
            { "Golden Retriever",    "Studio Best Friend", 0xffdfa048, 0xfffce4b8, 0xffc07d28, 1, 2, 1, 1.10f, 1.08f },
            { "French Bulldog",      "Bat-Ear Legend",     0xffc4a78a, 0xfff5ebe0, 0xff2b2623, 2, 3, 0, 0.88f, 0.84f },
            { "Pembroke Corgi",      "Short-Leg Loaf",     0xffd97b29, 0xfffffaf0, 0xffb55d17, 2, 3, 1, 1.24f, 0.86f },
            { "German Shepherd",     "Mix Protector",      0xffb87b3c, 0xffd9a76a, 0xff211d1a, 0, 2, 1, 1.12f, 1.10f },
            { "Siberian Husky",      "Snow Wolf Vocalist", 0xff64748b, 0xfff8fafc, 0xff334155, 0, 0, 1, 1.08f, 1.04f },
            { "Labrador Retriever",  "Pure Good Boy",      0xffe7c38a, 0xfff9ebd2, 0xffcfa465, 1, 1, 0, 1.08f, 1.06f },
            { "Pomeranian",          "Tiny Puffball",      0xffe88c38, 0xffffeedb, 0xffc96d1e, 0, 0, 1, 0.86f, 0.75f },
            // 11 - 20
            { "Dachshund",           "Long Sub-Bass Dog",  0xff7c3518, 0xffc4713b, 0xff52200c, 1, 1, 0, 1.35f, 0.82f },
            { "Standard Poodle",     "Curly Virtuoso",     0xffe2e8f0, 0xffffffff, 0xffcbd5e1, 1, 2, 2, 1.04f, 1.02f },
            { "Beagle",              "Sniffs Out Mud",     0xffb86932, 0xfff8fafc, 0xff292524, 1, 1, 0, 1.00f, 0.90f },
            { "Australian Shepherd", "High-BPM Herder",    0xff6b7b8c, 0xfff1f5f9, 0xff3b2f2f, 3, 3, 3, 1.06f, 1.00f },
            { "Rottweiler",          "Heavy 808 Guard",    0xff18181b, 0xffb4632b, 0xff09090b, 3, 3, 0, 1.04f, 1.12f },
            { "Chihuahua",           "Maximum Attitude",   0xffd4a373, 0xfffefae0, 0xffb07d4f, 2, 1, 0, 0.88f, 0.72f },
            { "Border Collie",       "Smartest Producer",  0xff1e293b, 0xfff8fafc, 0xff0f172a, 3, 2, 1, 1.08f, 0.98f },
            { "Pug",                 "Wrinkled Snorter",   0xffd6bc98, 0xffeae0cf, 0xff1f1d1b, 3, 0, 0, 0.88f, 0.82f },
            { "Samoyed",             "Smiling Cloud",      0xfff8fafc, 0xffffffff, 0xffe2e8f0, 0, 0, 1, 1.04f, 1.04f },
            { "Boxer",               "Bouncy Puncher",     0xffb56936, 0xfff8fafc, 0xff29231f, 3, 3, 0, 1.02f, 1.06f },
            // 21 - 30
            { "Doberman Pinscher",   "Sleek & Sharp",      0xff1c1b20, 0xffa85525, 0xff0d0c0f, 0, 3, 0, 1.10f, 1.12f },
            { "Great Dane",          "Gentle Giant",       0xff475569, 0xffe2e8f0, 0xff1e293b, 1, 1, 0, 1.16f, 1.18f },
            { "Shih Tzu",            "Royal Studio Pup",   0xffd6c2a8, 0xfffaf6f0, 0xff78593c, 1, 0, 1, 0.94f, 0.80f },
            { "Yorkshire Terrier",   "Pocket Diva",        0xff6b707c, 0xffd9954e, 0xff40434c, 0, 3, 1, 0.90f, 0.74f },
            { "Cavalier Spaniel",    "Silky Ears",         0xffa85228, 0xfffffaf5, 0xff823919, 1, 2, 1, 0.98f, 0.85f },
            { "Dalmatian",           "101 Beats Spotter",  0xfff8fafc, 0xff18181b, 0xff09090b, 1, 1, 3, 1.10f, 1.06f },
            { "Pitbull Terrier",     "Big Grin Muscle",    0xff64748b, 0xfff1f5f9, 0xff475569, 3, 1, 0, 1.00f, 1.02f },
            { "Cane Corso",          "Subwoofer Boss",     0xff27272a, 0xff52525b, 0xff18181b, 3, 3, 0, 1.08f, 1.16f },
            { "Bichon Frise",        "Cotton Ball",        0xfffffbf5, 0xffffffff, 0xffe5e7eb, 1, 0, 2, 0.92f, 0.80f },
            { "Bernese Mountain",    "Alpine Tri-Color",   0xff18181b, 0xfff8fafc, 0xffb45309, 1, 2, 1, 1.08f, 1.14f },
            // 31 - 40
            { "Chow Chow",           "Lion Mane Fluff",    0xffc2692c, 0xffe8a16b, 0xff944a1a, 0, 0, 1, 0.96f, 1.02f },
            { "Akita",               "Noble Guardian",     0xffc97a3d, 0xfffef3e2, 0xff3b2f2f, 0, 0, 1, 1.06f, 1.10f },
            { "Maltese",             "Snowy Toy Angel",    0xfff8fafc, 0xffffffff, 0xffe2e8f0, 1, 0, 1, 0.90f, 0.74f },
            { "Jack Russell",        "200 BPM Zoomies",    0xfff8fafc, 0xffb85c28, 0xff944318, 3, 1, 0, 0.96f, 0.82f },
            { "Greyhound",           "Aero Speedster",     0xff94a3b8, 0xffe2e8f0, 0xff475569, 3, 1, 0, 1.24f, 1.08f },
            { "Saint Bernard",       "Cozy Alpine Giant",  0xff9e4922, 0xfff8fafc, 0xff451a03, 1, 2, 1, 1.12f, 1.18f },
            { "Cocker Spaniel",      "Golden Velvet",      0xffc9883a, 0xfff5d6a6, 0xff9e611c, 1, 3, 1, 1.00f, 0.90f },
            { "Goldendoodle",        "Curly Sunshine",     0xffe0aa58, 0xfffef0d6, 0xffbd8332, 1, 2, 2, 1.06f, 1.04f },
            { "Mini Schnauzer",      "Distinguished Beard",0xff64748b, 0xffe2e8f0, 0xff334155, 3, 3, 1, 0.96f, 0.86f },
            { "Alaskan Malamute",    "Arctic Powerhouse",  0xff475569, 0xfff8fafc, 0xff1e293b, 0, 0, 1, 1.10f, 1.14f }
        };
        return breeds[juce::jlimit(0, NumBreeds - 1, idx)];
    }

    bool anyRoamingOnHome() const
    {
        for (const auto& d : dogs)
            if (d.adopted && d.roamOnHome) return true;
        return false;
    }

    void writeToXml(juce::XmlElement& parent) const
    {
        auto* elem = parent.createNewChildElement("PAWHOUSE_DOGS");
        for (int i = 0; i < MaxDogs; ++i)
        {
            auto* d = elem->createNewChildElement("DOG_" + juce::String(i));
            d->setAttribute("adopted", dogs[static_cast<size_t>(i)].adopted);
            d->setAttribute("breedIdx", dogs[static_cast<size_t>(i)].breedIdx);
            d->setAttribute("name", dogs[static_cast<size_t>(i)].name);
            d->setAttribute("hunger", static_cast<double>(dogs[static_cast<size_t>(i)].hunger));
            d->setAttribute("happiness", static_cast<double>(dogs[static_cast<size_t>(i)].happiness));
            d->setAttribute("energy", static_cast<double>(dogs[static_cast<size_t>(i)].energy));
            d->setAttribute("roamOnHome", dogs[static_cast<size_t>(i)].roamOnHome);
        }
    }

    void readFromXml(const juce::XmlElement& parent)
    {
        if (auto* elem = parent.getChildByName("PAWHOUSE_DOGS"))
        {
            for (int i = 0; i < MaxDogs; ++i)
            {
                if (auto* d = elem->getChildByName("DOG_" + juce::String(i)))
                {
                    auto& slot = dogs[static_cast<size_t>(i)];
                    slot.adopted    = d->getBoolAttribute("adopted", i == 0);
                    slot.breedIdx   = juce::jlimit(0, NumBreeds - 1, d->getIntAttribute("breedIdx", i));
                    slot.name       = d->getStringAttribute("name", i == 0 ? "Mochi" : "Tux");
                    slot.hunger     = static_cast<float>(d->getDoubleAttribute("hunger", 85.0));
                    slot.happiness  = static_cast<float>(d->getDoubleAttribute("happiness", 90.0));
                    slot.energy     = static_cast<float>(d->getDoubleAttribute("energy", 88.0));
                    slot.roamOnHome = d->getBoolAttribute("roamOnHome", true);
                }
            }
        }
    }
};

// ==============================================================================
// 2. High-Craft Procedural Vector Dog Renderer (Breed-Accurate + Animations)
// ==============================================================================
namespace OS18DogRenderer
{
    inline void drawDog(juce::Graphics& g, float cx, float groundY, float scale,
                        const OS18DogSlot& dog, float beatBounce = 0.0f, bool showNameTag = true)
    {
        const auto& br = OS18DogState::getBreed(dog.breedIdx);
        const float s = scale * br.sizeScale;
        const float dir = (dog.dir >= 0.0f) ? 1.0f : -1.0f;
        const bool walking  = (dog.action == 1);
        const bool sleeping = (dog.action == 2);

        const float bob = sleeping ? 4.0f * s
                        : (walking ? std::abs(std::sin(dog.walkPhase)) * -3.5f * s : 0.0f)
                        - dog.hopOffset * s - beatBounce * 5.0f * s;

        const auto pri = juce::Colour(br.primaryCol);
        const auto sec = juce::Colour(br.secondaryCol);
        const auto msk = juce::Colour(br.earMaskCol);

        // Ground shadow
        g.setColour(juce::Colours::black.withAlpha(0.32f));
        g.fillEllipse(cx - 22.0f * br.bodyLen * s, groundY - 4.0f * s, 44.0f * br.bodyLen * s, 8.0f * s);

        g.saveState();
        // Flip horizontally if facing left
        if (dir < 0.0f)
            g.addTransform(juce::AffineTransform::scale(-1.0f, 1.0f, cx, groundY));

        const float bodyW = 34.0f * br.bodyLen * s;
        const float bodyH = (sleeping ? 15.0f : 18.0f) * s;
        const float bodyY = groundY - (sleeping ? 15.0f : 26.0f) * s + bob;

        // 1. Tail (wagging smoothly!)
        const float tailWag = sleeping ? 0.0f : std::sin(dog.walkPhase * 1.8f + (dog.heartTimer > 0 ? 6.0f : 0.0f)) * 0.45f;
        const float tx = cx - bodyW * 0.45f, ty = bodyY + 4.0f * s;
        g.setColour(br.coatStyle == 1 ? sec.interpolatedWith(pri, 0.5f) : pri);
        if (br.tailStyle == 0) // Curled Shiba/Husky/Pug/Pom tail
        {
            juce::Path tail;
            tail.addCentredArc(tx - 3.0f * s, ty - 5.0f * s, 7.0f * s, 7.0f * s, tailWag, -2.6f, 1.4f, true);
            g.strokePath(tail, juce::PathStrokeType(4.5f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (br.tailStyle == 3) // Cute Corgi/Frenchie/Boston bob tail
        {
            g.fillEllipse(tx - 5.0f * s, ty - 2.0f * s, 7.0f * s, 6.0f * s);
        }
        else // Wagging or Fluffy tail
        {
            juce::Path tail;
            tail.startNewSubPath(tx, ty + 2.0f * s);
            tail.quadraticTo(tx - 9.0f * s, ty - 4.0f * s,
                             tx - (11.0f + std::sin(tailWag) * 4.0f) * s,
                             ty - (12.0f + std::cos(tailWag) * 3.0f) * s);
            g.strokePath(tail, juce::PathStrokeType((br.tailStyle == 2 ? 5.2f : 3.4f) * s,
                                                    juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // 2. Animated Trotting Legs
        if (!sleeping)
        {
            const float stride = walking ? std::sin(dog.walkPhase) * 6.5f * s : 0.0f;
            const float legH = 12.0f * s;
            const float legW = 5.2f * s;
            const float lx[4] = { cx - bodyW * 0.34f - stride, cx - bodyW * 0.20f + stride,
                                  cx + bodyW * 0.22f + stride, cx + bodyW * 0.36f - stride };
            for (int i = 0; i < 4; ++i)
            {
                g.setColour((i == 0 || i == 2) ? pri.darker(0.18f) : pri);
                g.fillRoundedRectangle(lx[i] - legW * 0.5f, bodyY + bodyH - 3.0f * s, legW, legH, 2.5f * s);
                // White sock paw
                g.setColour(sec);
                g.fillRoundedRectangle(lx[i] - legW * 0.5f, bodyY + bodyH + legH - 6.0f * s, legW + 1.0f * s, 3.6f * s, 1.8f * s);
            }
        }

        // 3. Body & Coat Texture
        auto bodyRect = juce::Rectangle<float>(cx - bodyW * 0.5f, bodyY, bodyW, bodyH);
        g.setColour(pri);
        g.fillRoundedRectangle(bodyRect, bodyH * 0.48f);

        // Belly / Chest marking
        g.setColour(sec);
        g.fillRoundedRectangle(bodyRect.withTop(bodyRect.getCentreY() + 1.0f * s).reduced(4.0f * s, 1.0f * s), 5.0f * s);

        // Curly cloud puffs (Maltipoo / Poodle / Bichon / Goldendoodle)
        if (br.coatStyle == 2)
        {
            g.setColour(pri.brighter(0.06f));
            for (int c = 0; c < 5; ++c)
                g.fillEllipse(bodyRect.getX() + c * (bodyW * 0.20f), bodyY - 2.0f * s, 10.0f * s, 10.0f * s);
        }
        // Spotted coat (Dalmatian / Aussie)
        else if (br.coatStyle == 3)
        {
            g.setColour(sec);
            g.fillEllipse(cx - 8.0f * s, bodyY + 3.0f * s, 5.5f * s, 4.5f * s);
            g.fillEllipse(cx + 2.0f * s, bodyY + 6.0f * s, 4.8f * s, 4.0f * s);
            g.fillEllipse(cx - 2.0f * s, bodyY + 1.5f * s, 4.0f * s, 3.8f * s);
        }
        // Fluffy chest ruff (Shiba / Husky / Pom / Samoyed / Malamute)
        else if (br.coatStyle == 1)
        {
            g.setColour(sec);
            g.fillEllipse(cx + bodyW * 0.24f, bodyY + 2.0f * s, 13.0f * s, 13.0f * s);
        }

        // Stylish little studio collar with gold tag
        g.setColour(juce::Colour(0xffef4444));
        g.drawLine(cx + bodyW * 0.30f, bodyY + 1.0f * s, cx + bodyW * 0.44f, bodyY + 10.0f * s, 3.0f * s);
        g.setColour(juce::Colour(0xfffacc15));
        g.fillEllipse(cx + bodyW * 0.41f, bodyY + 8.5f * s, 4.2f * s, 4.2f * s);

        // 4. Head, Snout, Ears & Facial Markings
        const float hx = cx + bodyW * 0.44f;
        const float hy = bodyY - 5.5f * s + (sleeping ? 6.0f * s : 0.0f);
        const float headR = 11.5f * s;

        // Back ear
        auto drawEar = [&](float ex, float ey, bool front)
        {
            g.setColour(front ? msk : msk.darker(0.22f));
            if (br.earStyle == 0) // Pointy Shiba / Husky / Shepherd
            {
                juce::Path e;
                e.startNewSubPath(ex - 4.0f * s, ey);
                e.lineTo(ex - 1.0f * s, ey - 11.0f * s);
                e.lineTo(ex + 4.5f * s, ey - 1.0f * s);
                e.closeSubPath();
                g.fillPath(e);
            }
            else if (br.earStyle == 2) // Large rounded Bat ears (Boston / Frenchie / Corgi / Chi)
            {
                g.fillEllipse(ex - 4.5f * s, ey - 12.5f * s, 9.0f * s, 13.0f * s);
                if (front)
                {
                    g.setColour(juce::Colour(0xfffda4af).withAlpha(0.55f));
                    g.fillEllipse(ex - 2.3f * s, ey - 9.5f * s, 4.6f * s, 8.0f * s);
                }
            }
            else if (br.earStyle == 1) // Floppy ears (Golden / Maltipoo / Beagle / Dachshund)
            {
                g.fillRoundedRectangle(ex - 4.5f * s, ey - 2.0f * s, 8.5f * s, 13.5f * s, 4.0f * s);
            }
            else // Folded ears (Pug / Pitbull / Rottweiler / Collie)
            {
                juce::Path e;
                e.startNewSubPath(ex - 4.0f * s, ey - 2.0f * s);
                e.lineTo(ex + 3.0f * s, ey - 5.0f * s);
                e.lineTo(ex + 2.0f * s, ey + 5.0f * s);
                e.closeSubPath();
                g.fillPath(e);
            }
        };

        drawEar(hx + 2.0f * s, hy - 6.0f * s, false);

        // Head shape
        g.setColour(pri);
        g.fillEllipse(hx - headR, hy - headR, headR * 2.0f, headR * 1.85f);
        if (br.coatStyle == 2) // Curly Maltipoo/Poodle crown puffs
        {
            g.fillEllipse(hx - 8.0f * s, hy - headR - 2.5f * s, 9.0f * s, 8.0f * s);
            g.fillEllipse(hx - 1.0f * s, hy - headR - 3.0f * s, 9.5f * s, 8.5f * s);
        }

        // Cream cheeks / muzzle blaze
        g.setColour(sec);
        g.fillEllipse(hx - 1.0f * s, hy - 1.5f * s, 13.5f * s, 9.5f * s);

        // Snout + cute black nose
        g.setColour(sec.interpolatedWith(pri, 0.25f));
        g.fillRoundedRectangle(hx + 6.0f * s, hy - 1.0f * s, 8.5f * s, 7.0f * s, 3.2f * s);
        g.setColour(juce::Colour(0xff111318));
        g.fillEllipse(hx + 11.2f * s, hy - 0.8f * s, 4.4f * s, 3.6f * s);

        // Happy pink tongue when joyful!
        if (!sleeping && (dog.happiness > 70.0f || dog.heartTimer > 0.0f))
        {
            g.setColour(juce::Colour(0xfffb7185));
            g.fillRoundedRectangle(hx + 9.0f * s, hy + 4.8f * s, 3.6f * s, 4.5f * s, 1.8f * s);
        }

        // Expressive eye (blinking or closed when sleeping)
        if (sleeping)
        {
            g.setColour(juce::Colour(0xff111318));
            g.drawLine(hx + 2.5f * s, hy - 2.0f * s, hx + 7.0f * s, hy - 2.0f * s, 1.6f * s);
        }
        else
        {
            g.setColour(juce::Colour(0xff090b10));
            g.fillEllipse(hx + 3.0f * s, hy - 4.8f * s, 4.2f * s, 4.4f * s);
            g.setColour(juce::Colours::white);
            g.fillEllipse(hx + 4.6f * s, hy - 4.2f * s, 1.5f * s, 1.5f * s);
        }

        // Front ear
        drawEar(hx - 4.5f * s, hy - 5.5f * s, true);
        g.restoreState();

        // Floating Hearts / Treats / Sleep Zzzs (unflipped!)
        if (dog.heartTimer > 0.0f)
        {
            const float a = juce::jlimit(0.0f, 1.0f, dog.heartTimer);
            const float rise = (1.5f - dog.heartTimer) * 18.0f * s;
            const float fx = cx + 8.0f * dir * s, fy = bodyY - 18.0f * s - rise;
            g.setColour(juce::Colour(0xfff43f5e).withAlpha(a));
            g.fillEllipse(fx - 5.0f * s, fy - 4.0f * s, 5.5f * s, 5.5f * s);
            g.fillEllipse(fx - 0.5f * s, fy - 4.0f * s, 5.5f * s, 5.5f * s);
            juce::Path tri;
            tri.startNewSubPath(fx - 5.0f * s, fy - 0.5f * s);
            tri.lineTo(fx + 5.0f * s, fy - 0.5f * s);
            tri.lineTo(fx, fy + 6.0f * s);
            tri.closeSubPath();
            g.fillPath(tri);
        }
        if (dog.treatTimer > 0.0f)
        {
            const float a = juce::jlimit(0.0f, 1.0f, dog.treatTimer);
            const float rise = (1.5f - dog.treatTimer) * 16.0f * s;
            const float fx = cx + 14.0f * dir * s, fy = bodyY - 12.0f * s - rise;
            g.setColour(juce::Colour(0xfffef3c7).withAlpha(a));
            g.fillRoundedRectangle(fx - 6.0f * s, fy - 2.0f * s, 12.0f * s, 4.0f * s, 2.0f * s);
            g.fillEllipse(fx - 8.0f * s, fy - 4.0f * s, 4.0f * s, 4.0f * s);
            g.fillEllipse(fx - 8.0f * s, fy,            4.0f * s, 4.0f * s);
            g.fillEllipse(fx + 4.0f * s, fy - 4.0f * s, 4.0f * s, 4.0f * s);
            g.fillEllipse(fx + 4.0f * s, fy,            4.0f * s, 4.0f * s);
        }
        if (sleeping)
        {
            g.setColour(juce::Colour(0xff93c5fd).withAlpha(0.75f));
            g.setFont(juce::FontOptions(10.0f * s, juce::Font::bold));
            g.drawText("zZz", static_cast<int>(cx + 12.0f * dir * s - 12), static_cast<int>(bodyY - 22.0f * s), 26, 14, juce::Justification::centred);
        }

        // Subtle Liquid Glass Name Pill above dog
        if (showNameTag && dog.name.isNotEmpty())
        {
            const float nw = std::max(44.0f, static_cast<float>(dog.name.length()) * 6.5f + 14.0f);
            auto pill = juce::Rectangle<float>(cx - nw * 0.5f, groundY + 2.0f, nw, 14.0f);
            g.setColour(juce::Colour(0xaa0b101b));
            g.fillRoundedRectangle(pill, 7.0f);
            g.setColour(juce::Colours::white.withAlpha(0.28f));
            g.drawRoundedRectangle(pill, 7.0f, 0.8f);
            g.setColour(juce::Colours::white.withAlpha(0.92f));
            g.setFont(juce::FontOptions(8.8f, juce::Font::bold));
            g.drawText(dog.name, pill.toNearestInt(), juce::Justification::centred);
        }
    }

    inline void stepDogPhysics(OS18DogSlot& d, float minX, float maxX, float dt)
    {
        if (!d.adopted) return;
        d.heartTimer = std::max(0.0f, d.heartTimer - dt);
        d.treatTimer = std::max(0.0f, d.treatTimer - dt);
        d.hopOffset  = std::max(0.0f, d.hopOffset * 0.84f);

        // Gentle care decay over long sessions
        d.hunger    = std::max(8.0f, d.hunger    - dt * 0.025f);
        d.happiness = std::max(10.0f, d.happiness - dt * 0.015f);
        if (d.action == 2) d.energy = std::min(100.0f, d.energy + dt * 0.6f);
        else               d.energy = std::max(10.0f,  d.energy - dt * 0.02f);

        d.stateTimer -= dt;
        if (d.stateTimer <= 0.0f)
        {
            auto& rng = juce::Random::getSystemRandom();
            if (d.energy < 22.0f) { d.action = 2; d.stateTimer = 5.0f; }
            else
            {
                const int roll = rng.nextInt(10);
                if (roll < 6) { d.action = 1; d.stateTimer = 2.5f + rng.nextFloat() * 3.5f; if (rng.nextBool()) d.dir = -d.dir; }
                else if (roll < 9) { d.action = 0; d.stateTimer = 1.6f + rng.nextFloat() * 2.2f; }
                else { d.action = 2; d.stateTimer = 3.5f + rng.nextFloat() * 2.5f; }
            }
        }

        if (d.action == 1)
        {
            const float speed = (d.happiness > 80.0f ? 34.0f : 22.0f);
            d.x += d.dir * speed * dt;
            d.walkPhase += dt * (d.happiness > 80.0f ? 11.0f : 7.5f);
            if (d.x < minX) { d.x = minX; d.dir = 1.0f; }
            if (d.x > maxX) { d.x = maxX; d.dir = -1.0f; }
        }
        else if (d.action == 0)
        {
            d.walkPhase += dt * 3.5f; // gentle tail wag
        }
    }
}

// ==============================================================================
// 3. Home Screen Live Roaming Dogs Overlay (Click a Dog to Pet It!)
// ==============================================================================
class OS18HomeDogOverlay : public juce::Component
{
public:
    OS18HomeDogOverlay(OS18DogState& s, std::function<float()> peakCb)
        : st(s), getPeak(std::move(peakCb)) {}

    bool hitTest(int x, int y) override
    {
        for (const auto& d : st.dogs)
        {
            if (!d.adopted || !d.roamOnHome) continue;
            if (std::abs(static_cast<float>(x) - d.x) < 28.0f && std::abs(static_cast<float>(y) - (getHeight() - 30.0f)) < 28.0f)
                return true;
        }
        return false; // Pass all other clicks through cleanly to Home Screen icons!
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        for (auto& d : st.dogs)
        {
            if (!d.adopted || !d.roamOnHome) continue;
            if (std::abs(e.position.x - d.x) < 30.0f)
            {
                d.happiness = std::min(100.0f, d.happiness + 14.0f);
                d.heartTimer = 1.5f;
                d.hopOffset = 10.0f;
                d.action = 0;
                d.stateTimer = 1.8f;
                repaint();
                return;
            }
        }
    }

    void tick()
    {
        if (!isVisible() || !st.anyRoamingOnHome()) return;
        const float minX = 46.0f, maxX = std::max(60.0f, static_cast<float>(getWidth()) - 46.0f);
        for (auto& d : st.dogs)
            if (d.adopted && d.roamOnHome)
                OS18DogRenderer::stepDogPhysics(d, minX, maxX, 1.0f / 30.0f);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const float pk = getPeak ? getPeak() : 0.0f;
        const float bounce = juce::jlimit(0.0f, 1.0f, (pk - 0.35f) * 1.8f);
        const float groundY = static_cast<float>(getHeight()) - 18.0f;
        for (const auto& d : st.dogs)
            if (d.adopted && d.roamOnHome)
                OS18DogRenderer::drawDog(g, d.x, groundY, 0.88f, d, bounce, true);
    }

private:
    OS18DogState& st;
    std::function<float()> getPeak;
};

// ==============================================================================
// 4. PawHouse App (Sanctuary + Care + 40-Breed Adoption Shelter)
// ==============================================================================
class PawHouseApp : public juce::Component
{
public:
    PawHouseApp(OS18DogState& s, OS14State& os, std::function<float()> peakCb)
        : dogState(s), osState(os), getPeak(std::move(peakCb))
    {
        slot1Btn.setButtonText("Dog 1");
        slot1Btn.onClick = [this] { activeSlot = 0; showShelter = false; syncControls(); };
        slot2Btn.setButtonText("Dog 2");
        slot2Btn.onClick = [this] { activeSlot = 1; showShelter = false; syncControls(); };
        shelterBtn.setButtonText("40 Breeds");
        shelterBtn.onClick = [this] { showShelter = !showShelter; syncControls(); };

        nameEdit.setTextToShowWhenEmpty("Dog Name...", juce::Colours::white.withAlpha(0.45f));
        nameEdit.onTextChange = [this]
        {
            auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
            if (d.adopted) d.name = nameEdit.getText().substring(0, 14);
        };

        feedBtn.setButtonText("Feed Treat");
        feedBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffd97706));
        feedBtn.onClick = [this]
        {
            auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
            if (!d.adopted) return;
            d.hunger = std::min(100.0f, d.hunger + 28.0f);
            d.happiness = std::min(100.0f, d.happiness + 10.0f);
            d.treatTimer = 1.5f; d.hopOffset = 9.0f;
            if (d.action == 2) d.action = 0;
            repaint();
        };

        petBtn.setButtonText("Pet Pup");
        petBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdb2777));
        petBtn.onClick = [this]
        {
            auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
            if (!d.adopted) return;
            d.happiness = std::min(100.0f, d.happiness + 24.0f);
            d.heartTimer = 1.5f; d.hopOffset = 11.0f;
            repaint();
        };

        playBtn.setButtonText("Play Fetch");
        playBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        playBtn.onClick = [this]
        {
            auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
            if (!d.adopted) return;
            d.happiness = std::min(100.0f, d.happiness + 26.0f);
            d.energy = std::max(10.0f, d.energy - 12.0f);
            d.action = 1; d.stateTimer = 4.5f; d.hopOffset = 13.0f; d.heartTimer = 1.2f;
            repaint();
        };

        napBtn.setButtonText("Nap / Rest");
        napBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff4f46e5));
        napBtn.onClick = [this]
        {
            auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
            if (!d.adopted) return;
            d.energy = std::min(100.0f, d.energy + 35.0f);
            d.action = 2; d.stateTimer = 6.0f;
            repaint();
        };

        roamBtn.onClick = [this]
        {
            auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
            if (!d.adopted) return;
            d.roamOnHome = !d.roamOnHome;
            syncControls();
        };

        adoptHereBtn.setButtonText("Adopt a Dog Into This Slot!");
        adoptHereBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff16a34a));
        adoptHereBtn.onClick = [this] { showShelter = true; syncControls(); };

        releaseBtn.setButtonText("Release");
        releaseBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7f1d1d));
        releaseBtn.onClick = [this]
        {
            dogState.dogs[static_cast<size_t>(activeSlot)].adopted = false;
            syncControls();
        };

        // 40-Breed Adoption Shelter Search & Pagination
        shelterSearch.setTextToShowWhenEmpty("Search 40 breeds (Shiba, Boston, Maltipoo...)", juce::Colours::white.withAlpha(0.45f));
        shelterSearch.onTextChange = [this] { shelterOffset = 0; syncShelterRows(); };

        prevShelterBtn.setButtonText("< Prev");
        prevShelterBtn.onClick = [this] { shelterOffset = std::max(0, shelterOffset - ShelterRows); syncShelterRows(); };
        nextShelterBtn.setButtonText("Next >");
        nextShelterBtn.onClick = [this]
        {
            const int maxOff = std::max(0, static_cast<int>(filteredBreeds.size()) - ShelterRows);
            shelterOffset = std::min(maxOff, shelterOffset + ShelterRows);
            syncShelterRows();
        };

        for (int r = 0; r < ShelterRows; ++r)
        {
            shelterAdoptBtns[r].setButtonText("Adopt");
            shelterAdoptBtns[r].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff16a34a));
            shelterAdoptBtns[r].onClick = [this, r]
            {
                const int pos = shelterOffset + r;
                if (pos < static_cast<int>(filteredBreeds.size()))
                {
                    const int bIdx = filteredBreeds[static_cast<size_t>(pos)];
                    auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
                    const bool wasAdopted = d.adopted;
                    d.adopted = true;
                    d.breedIdx = bIdx;
                    if (!wasAdopted || d.name.isEmpty())
                        d.name = (activeSlot == 0 ? "Mochi" : "Biscuit");
                    d.hunger = 95.0f; d.happiness = 100.0f; d.energy = 95.0f;
                    d.roamOnHome = true; d.heartTimer = 1.5f; d.hopOffset = 12.0f;
                    osState.pushBanner("PAWHOUSE ADOPTED!",
                                       d.name + " (" + juce::String(OS18DogState::getBreed(bIdx).name) + ")",
                                       "Walking live on your Home Screen now!");
                    showShelter = false;
                    syncControls();
                }
            };
            addChildComponent(shelterAdoptBtns[r]);
        }

        for (auto* c : std::initializer_list<juce::Component*>{
            &slot1Btn, &slot2Btn, &shelterBtn, &nameEdit, &feedBtn, &petBtn, &playBtn, &napBtn,
            &roamBtn, &adoptHereBtn, &releaseBtn, &shelterSearch, &prevShelterBtn, &nextShelterBtn })
            addChildComponent(*c);

        slot1Btn.setVisible(true); slot2Btn.setVisible(true); shelterBtn.setVisible(true);
        syncControls();
    }

    void syncFromState() { syncControls(); }

    void tick()
    {
        if (!isVisible()) return;
        const float minX = 54.0f, maxX = std::max(70.0f, static_cast<float>(getWidth()) - 54.0f);
        for (auto& d : dogState.dogs)
            if (d.adopted) OS18DogRenderer::stepDogPhysics(d, minX, maxX, 1.0f / 30.0f);
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (showShelter) return;
        auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
        if (d.adopted && e.position.y > 76.0f && e.position.y < 265.0f)
        {
            d.happiness = std::min(100.0f, d.happiness + 16.0f);
            d.heartTimer = 1.5f; d.hopOffset = 12.0f;
            repaint();
        }
    }

    void resized() override
    {
        const int w = getWidth(), p = 12;
        const int tw = (w - p * 2 - 12) / 3;
        slot1Btn.setBounds(p, 38, tw, 28);
        slot2Btn.setBounds(p + tw + 6, 38, tw, 28);
        shelterBtn.setBounds(p + (tw + 6) * 2, 38, tw, 28);

        // Pet Room Care Controls
        const int hw = (w - p * 2 - 8) / 2;
        nameEdit.setBounds(p, 344, w - p * 2 - 78, 30);
        releaseBtn.setBounds(w - p - 72, 344, 72, 30);
        feedBtn.setBounds(p, 382, hw, 34);           petBtn.setBounds(p + hw + 8, 382, hw, 34);
        playBtn.setBounds(p, 422, hw, 34);           napBtn.setBounds(p + hw + 8, 422, hw, 34);
        roamBtn.setBounds(p, 464, w - p * 2, 34);
        adoptHereBtn.setBounds(p + 16, 210, w - p * 2 - 32, 46);

        // 40-Breed Shelter Controls
        shelterSearch.setBounds(p, 74, w - p * 2, 28);
        for (int r = 0; r < ShelterRows; ++r)
            shelterAdoptBtns[r].setBounds(w - p - 68, 120 + r * 66, 62, 28);
        prevShelterBtn.setBounds(p, getHeight() - 36, 92, 28);
        nextShelterBtn.setBounds(w - p - 92, getHeight() - 36, 92, 28);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff080c14));
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("PAWHOUSE  •  STUDIO DOGS", 12, 10, getWidth() - 24, 22, juce::Justification::centred);

        if (showShelter)
        {
            paintShelter(g);
            return;
        }

        const auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
        // Cozy studio loft backdrop
        auto room = juce::Rectangle<float>(12.0f, 76.0f, static_cast<float>(getWidth()) - 24.0f, 186.0f);
        OS14Glass::fillGlassPanel(g, room, 18.0f, juce::Colour(0xff1e293b), 0.72f);

        // Wooden studio floor strip
        auto floorRect = room.withTop(room.getBottom() - 48.0f).reduced(2.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff452c1e), floorRect.getTopLeft(),
                                               juce::Colour(0xff261710), floorRect.getBottomLeft(), false));
        g.fillRoundedRectangle(floorRect, 12.0f);

        if (!d.adopted)
        {
            g.setColour(juce::Colours::white.withAlpha(0.75f));
            g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            g.drawText("Slot " + juce::String(activeSlot + 1) + " is Empty!",
                       room.withHeight(80.0f).toNearestInt(), juce::Justification::centred);
            return;
        }

        // Draw active dog walking in the cozy studio room!
        const auto& br = OS18DogState::getBreed(d.breedIdx);
        const float pk = getPeak ? getPeak() : 0.0f;
        const float bounce = juce::jlimit(0.0f, 1.0f, (pk - 0.35f) * 1.8f);
        const float clampedX = juce::jlimit(room.getX() + 44.0f, room.getRight() - 44.0f, d.x);
        OS18DogRenderer::drawDog(g, clampedX, room.getBottom() - 26.0f, 1.25f, d, bounce, false);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(d.name + "  —  " + juce::String(br.name), static_cast<int>(room.getX() + 12), static_cast<int>(room.getY() + 10),
                   static_cast<int>(room.getWidth() - 24), 18, juce::Justification::left);
        g.setColour(juce::Colour(0xff38bdf8));
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(juce::String(br.vibe) + "  •  Tap dog to pet!", static_cast<int>(room.getX() + 12), static_cast<int>(room.getY() + 28),
                   static_cast<int>(room.getWidth() - 24), 16, juce::Justification::left);

        // 3 Liquid Glass Care Stat Bars
        auto statBox = juce::Rectangle<float>(12.0f, 270.0f, static_cast<float>(getWidth()) - 24.0f, 66.0f);
        OS14Glass::fillGlassPanel(g, statBox, 14.0f, juce::Colour(0xff0f172a), 0.75f);

        auto drawMeter = [&](float y, const juce::String& lbl, float val, juce::Colour col)
        {
            g.setColour(juce::Colours::white.withAlpha(0.85f));
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(lbl, static_cast<int>(statBox.getX() + 10), static_cast<int>(y - 2), 68, 14, juce::Justification::left);
            auto bar = juce::Rectangle<float>(statBox.getX() + 80.0f, y, statBox.getWidth() - 126.0f, 10.0f);
            g.setColour(juce::Colours::white.withAlpha(0.12f)); g.fillRoundedRectangle(bar, 5.0f);
            g.setColour(col); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, val / 100.0f)), 5.0f);
            g.setColour(juce::Colours::white.withAlpha(0.75f));
            g.drawText(juce::String(static_cast<int>(val)) + "%", static_cast<int>(bar.getRight() + 4), static_cast<int>(y - 2), 36, 14, juce::Justification::right);
        };
        drawMeter(statBox.getY() + 10.0f, "HUNGER", d.hunger,    juce::Colour(0xfff59e0b));
        drawMeter(statBox.getY() + 28.0f, "HAPPY",  d.happiness, juce::Colour(0xfff43f5e));
        drawMeter(statBox.getY() + 46.0f, "ENERGY", d.energy,    juce::Colour(0xff38bdf8));
    }

private:
    static constexpr int ShelterRows = 6;

    void paintShelter(juce::Graphics& g) const
    {
        for (int r = 0; r < ShelterRows; ++r)
        {
            const int pos = shelterOffset + r;
            if (pos >= static_cast<int>(filteredBreeds.size())) break;
            const int bIdx = filteredBreeds[static_cast<size_t>(pos)];
            const auto& br = OS18DogState::getBreed(bIdx);

            auto card = juce::Rectangle<float>(12.0f, 108.0f + r * 66.0f, static_cast<float>(getWidth()) - 24.0f, 58.0f);
            OS14Glass::fillGlassPanel(g, card, 12.0f, juce::Colour(0xff141c2c), 0.78f);

            // Live mini vector preview of this breed!
            OS18DogSlot preview;
            preview.adopted = true; preview.breedIdx = bIdx; preview.action = 0; preview.happiness = 85.0f;
            OS18DogRenderer::drawDog(g, card.getX() + 34.0f, card.getBottom() - 10.0f, 0.70f, preview, 0.0f, false);

            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
            g.drawText(juce::String(bIdx + 1) + ". " + juce::String(br.name),
                       static_cast<int>(card.getX() + 70.0f), static_cast<int>(card.getY() + 10.0f),
                       static_cast<int>(card.getWidth() - 150.0f), 18, juce::Justification::left);
            g.setColour(juce::Colour(0xff94a3b8));
            g.setFont(juce::FontOptions(10.0f));
            g.drawText(br.vibe, static_cast<int>(card.getX() + 70.0f), static_cast<int>(card.getY() + 30.0f),
                       static_cast<int>(card.getWidth() - 150.0f), 16, juce::Justification::left);
        }

        g.setColour(juce::Colours::white.withAlpha(0.65f));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("Adopting into Slot " + juce::String(activeSlot + 1) + "  (" + juce::String(filteredBreeds.size()) + " breeds)",
                   108, getHeight() - 34, getWidth() - 216, 22, juce::Justification::centred);
    }

    void syncControls()
    {
        slot1Btn.setColour(juce::TextButton::buttonColourId, (!showShelter && activeSlot == 0) ? juce::Colour(0xff2563eb) : juce::Colour(0xff1e293b));
        slot2Btn.setColour(juce::TextButton::buttonColourId, (!showShelter && activeSlot == 1) ? juce::Colour(0xff2563eb) : juce::Colour(0xff1e293b));
        shelterBtn.setColour(juce::TextButton::buttonColourId, showShelter ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));

        const auto& d = dogState.dogs[static_cast<size_t>(activeSlot)];
        const bool showCare = (!showShelter && d.adopted);
        const bool showEmpty = (!showShelter && !d.adopted);

        nameEdit.setVisible(showCare); releaseBtn.setVisible(showCare);
        feedBtn.setVisible(showCare); petBtn.setVisible(showCare);
        playBtn.setVisible(showCare); napBtn.setVisible(showCare);
        roamBtn.setVisible(showCare);
        adoptHereBtn.setVisible(showEmpty);

        if (showCare)
        {
            nameEdit.setText(d.name, false);
            roamBtn.setButtonText(d.roamOnHome ? "Walking on Home Screen: ON" : "Walking on Home Screen: OFF");
            roamBtn.setColour(juce::TextButton::buttonColourId, d.roamOnHome ? juce::Colour(0xff16a34a) : juce::Colour(0xff334155));
        }

        shelterSearch.setVisible(showShelter);
        syncShelterRows();
        repaint();
    }

    void syncShelterRows()
    {
        filteredBreeds.clear();
        const auto q = shelterSearch.getText().trim().toLowerCase();
        for (int i = 0; i < OS18DogState::NumBreeds; ++i)
        {
            const auto& br = OS18DogState::getBreed(i);
            if (q.isEmpty() || juce::String(br.name).toLowerCase().contains(q) || juce::String(br.vibe).toLowerCase().contains(q))
                filteredBreeds.push_back(i);
        }
        const int total = static_cast<int>(filteredBreeds.size());
        shelterOffset = juce::jlimit(0, std::max(0, total - 1), shelterOffset);
        prevShelterBtn.setVisible(showShelter && shelterOffset > 0);
        nextShelterBtn.setVisible(showShelter && shelterOffset + ShelterRows < total);
        for (int r = 0; r < ShelterRows; ++r)
            shelterAdoptBtns[r].setVisible(showShelter && (shelterOffset + r) < total);
        repaint();
    }

    OS18DogState& dogState;
    OS14State& osState;
    std::function<float()> getPeak;
    int activeSlot = 0, shelterOffset = 0;
    bool showShelter = false;
    std::vector<int> filteredBreeds;

    juce::TextButton slot1Btn, slot2Btn, shelterBtn;
    juce::TextEditor nameEdit, shelterSearch;
    juce::TextButton feedBtn, petBtn, playBtn, napBtn, roamBtn, adoptHereBtn, releaseBtn;
    juce::TextButton prevShelterBtn, nextShelterBtn, shelterAdoptBtns[ShelterRows];
};
