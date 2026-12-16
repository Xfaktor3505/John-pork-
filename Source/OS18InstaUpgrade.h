#pragma once
#include "OS14Core.h"
#include "InstaMixReels.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

// ==============================================================================
// InstaMix Pro Hub (Wraps Existing Video Reels + Adds Photo Posts, Better
// Animations, Expanding Double-Tap Hearts & 6x Faster Viral Follower Growth)
// ==============================================================================
class OS18InstaHubComponent : public juce::Component
{
public:
    OS18InstaHubComponent(juce::AudioProcessorValueTreeState& state,
                          InstaMixProfileState& profileRef,
                          InstaMixReelsComponent& existingReels,
                          std::function<float()> peakCb)
        : apvts(state), profile(profileRef), reelsComp(existingReels), getPeak(std::move(peakCb))
    {
        reelsTabBtn.setButtonText("Reels (Videos)");
        reelsTabBtn.onClick = [this] { activeTab = 0; syncTabs(); };
        postsTabBtn.setButtonText("Studio Posts");
        postsTabBtn.onClick = [this] { activeTab = 1; syncTabs(); };

        boostBtn.setButtonText("Boost +Viral");
        boostBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdb2777));
        boostBtn.onClick = [this]
        {
            awardFollowers(1250 + juce::Random::getSystemRandom().nextInt(1800));
            spawnHeartBurst(getWidth() * 0.5f, getHeight() * 0.45f);
            bumpSoundgoodizer(18.0f);
        };

        prevPostBtn.setButtonText("< Prev Post");
        prevPostBtn.onClick = [this] { switchPost((postIdx + NumPosts - 1) % NumPosts, -1.0f); };
        nextPostBtn.setButtonText("Next Post >");
        nextPostBtn.onClick = [this] { switchPost((postIdx + 1) % NumPosts, 1.0f); };

        likePostBtn.setButtonText("Like (+Clout)");
        likePostBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffe11d48));
        likePostBtn.onClick = [this] { triggerPostLike(); };

        repostBtn.setButtonText("Repost (+2x)");
        repostBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        repostBtn.onClick = [this]
        {
            awardFollowers(850 + juce::Random::getSystemRandom().nextInt(1100));
            spawnHeartBurst(getWidth() * 0.5f, 260.0f);
            bumpSoundgoodizer(14.0f);
        };

        addAndMakeVisible(reelsComp);
        for (auto* b : { &reelsTabBtn, &postsTabBtn, &boostBtn, &prevPostBtn, &nextPostBtn, &likePostBtn, &repostBtn })
            addChildComponent(*b);

        reelsTabBtn.setVisible(true);
        postsTabBtn.setVisible(true);
        boostBtn.setVisible(true);

        displayedFollowers = static_cast<float>(profile.followers);
        lastObservedFollowers = profile.followers;
        syncTabs();
    }

    void setAppActive(bool active)
    {
        isActive = active;
        reelsComp.setAppActive(active && activeTab == 0);
        if (active)
        {
            displayedFollowers = static_cast<float>(profile.followers);
            lastObservedFollowers = profile.followers;
        }
    }

    void tick()
    {
        if (!isVisible()) return;
        if (activeTab == 0) reelsComp.tick();

        // Detect any follower gain from scrolling/liking video reels -> amplify 6x!
        if (profile.followers > lastObservedFollowers)
        {
            const int delta = profile.followers - lastObservedFollowers;
            const int bonus = delta * 5; // 6x total growth rate!
            profile.followers += bonus;
            lastObservedFollowers = profile.followers;
            spawnCloutPopup("+" + formatCompact(delta + bonus));
            spawnHeartBurst(getWidth() * 0.72f, 220.0f);
        }

        // Passive viral follower climb while FL Studio audio is playing!
        const float pk = getPeak ? getPeak() : 0.0f;
        if (pk > 0.06f && (++viralTick % 12 == 0))
        {
            const int gain = 18 + static_cast<int>(pk * 85.0f);
            profile.followers += gain;
            lastObservedFollowers = profile.followers;
            if ((viralTick % 36) == 0) spawnCloutPopup("+" + formatCompact(gain * 3));
        }

        // Smooth spring roll-up for displayed follower count
        const float targetF = static_cast<float>(profile.followers);
        displayedFollowers += (targetF - displayedFollowers) * 0.22f;
        if (std::abs(targetF - displayedFollowers) < 1.0f) displayedFollowers = targetF;

        // Smooth post slide transition & heart burst animations
        slideAnim *= 0.76f;
        if (std::abs(slideAnim) < 0.01f) slideAnim = 0.0f;
        if (bigHeartTimer > 0.0f) bigHeartTimer = std::max(0.0f, bigHeartTimer - 0.06f);

        for (auto& h : hearts)
        {
            if (h.life <= 0.0f) continue;
            h.y -= h.vy;
            h.x += std::sin(h.life * 8.0f) * 1.1f;
            h.life -= 0.045f;
        }
        if (popupTimer > 0.0f) popupTimer = std::max(0.0f, popupTimer - 0.04f);

        repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (activeTab == 1 && e.position.y > 100.0f && e.position.y < getHeight() - 90.0f)
            triggerPostLike();
    }

    void resized() override
    {
        const int w = getWidth(), p = 10;
        const int tw = (w - p * 2 - 12) / 3;
        reelsTabBtn.setBounds(p, 56, tw + 12, 26);
        postsTabBtn.setBounds(p + tw + 18, 56, tw + 4, 26);
        boostBtn.setBounds(w - p - (tw - 14), 56, tw - 14, 26);

        // Existing Video Reels component sits cleanly below the Liquid Glass header!
        reelsComp.setBounds(0, 88, w, getHeight() - 88);

        // Photo Posts action buttons
        const int hw = (w - p * 2 - 8) / 2;
        likePostBtn.setBounds(p, getHeight() - 84, hw, 34);
        repostBtn.setBounds(p + hw + 8, getHeight() - 84, hw, 34);
        prevPostBtn.setBounds(p, getHeight() - 42, hw, 32);
        nextPostBtn.setBounds(p + hw + 8, getHeight() - 42, hw, 32);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff06080f));

        // Top Liquid Glass Clout Header
        auto hdr = juce::Rectangle<float>(8.0f, 6.0f, static_cast<float>(getWidth()) - 16.0f, 44.0f);
        OS14Glass::fillGlassPanel(g, hdr, 14.0f, juce::Colour(0xff1e1b4b), 0.78f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(14.5f, juce::Font::bold));
        g.drawText("InstaMix Pro", static_cast<int>(hdr.getX() + 12), static_cast<int>(hdr.getY() + 6), 110, 18, juce::Justification::left);

        g.setColour(juce::Colour(0xfff472b6));
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("Soundgoodizer: " + juce::String(static_cast<int>(apvts.getRawParameterValue("insta_scroll")->load())) + "%",
                   static_cast<int>(hdr.getX() + 12), static_cast<int>(hdr.getY() + 24), 140, 14, juce::Justification::left);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
        g.drawText(formatCompact(static_cast<int>(std::round(displayedFollowers))),
                   static_cast<int>(hdr.getRight() - 130), static_cast<int>(hdr.getY() + 5), 118, 20, juce::Justification::right);

        g.setColour(juce::Colour(0xff38bdf8));
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText("FOLLOWERS  •  6X BOOST",
                   static_cast<int>(hdr.getRight() - 148), static_cast<int>(hdr.getY() + 25), 136, 14, juce::Justification::right);

        // Floating "+1.2K" Clout Popup
        if (popupTimer > 0.0f)
        {
            const float a = juce::jlimit(0.0f, 1.0f, popupTimer * 1.4f);
            g.setColour(juce::Colour(0xff4ade80).withAlpha(a));
            g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText(popupText, getWidth() - 120, static_cast<int>(16.0f - (1.0f - popupTimer) * 16.0f), 108, 18, juce::Justification::right);
        }

        if (activeTab == 1)
            paintStudioPostCard(g);
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        // Floating animated heart particles (works over BOTH Video Reels and Photo Posts!)
        for (const auto& h : hearts)
        {
            if (h.life <= 0.0f) continue;
            const float a = juce::jlimit(0.0f, 1.0f, h.life);
            drawHeart(g, h.x, h.y, h.size, juce::Colour(0xfff43f5e).withAlpha(a));
        }
        if (bigHeartTimer > 0.0f)
        {
            const float scale = 1.0f + (1.0f - bigHeartTimer) * 0.7f;
            drawHeart(g, getWidth() * 0.5f, 255.0f, 28.0f * scale, juce::Colours::white.withAlpha(bigHeartTimer * 0.92f));
        }
    }

private:
    static constexpr int NumPosts = 8;
    struct HeartP { float x = 0, y = 0, vy = 2.0f, size = 8.0f, life = 0.0f; };

    struct StudioPost
    {
        const char* handle;
        const char* location;
        const char* caption;
        int likes;
        uint32_t c1, c2, accent;
        int artKind;
    };

    static const StudioPost& getPost(int idx)
    {
        static const StudioPost posts[NumPosts] = {
            { "@metro.boomin.vibes", "Atlanta, GA • 3:14 AM",  "808s rattling the ceiling tile again. Double-tap for stems!",       48200, 0xff1e1b4b, 0xff4c1d95, 0xfffacc15, 0 },
            { "@trapphone.official", "Titanium Lab • Studio A", "Porq-Q 4 surgical cut at 240Hz saved the whole mix.",              91400, 0xff0f172a, 0xff1e3a8a, 0xff38bdf8, 1 },
            { "@808mafia.cookups",   "Civic 2006 Car Test",     "If the trunk license plate doesn't buzz, turn DeepFry up.",        63900, 0xff450a0a, 0xff9a3412, 0xfff97316, 2 },
            { "@platinum.plaques",   "RIAA Certified • LA",     "Went 4x Platinum using nothing but TrapPhone on the master.",     184000, 0xff1c1917, 0xff44403c, 0xffe2e8f0, 3 },
            { "@analog.cassette94",  "Brooklyn Lo-Fi Basement", "Retro-20 wobble + Rain mode = instant late-night therapy.",        37500, 0xff3b0764, 0xff831843, 0xfff472b6, 4 },
            { "@mainstage.bass",     "Rolling Loud Mainstage",  "60,000 people jumping when the HalfBaked drop flipped.",          219000, 0xff064e3b, 0xff0f766e, 0xff4ade80, 5 },
            { "@fl.piano.roll.god",  "FL Studio 2026 • 148 BPM","Counter-melody went crazy at 4AM. Drop a fire emoji!",             52800, 0xff172554, 0xff312e81, 0xff818cf8, 6 },
            { "@pawhouse.studios",   "Studio Loft • With Mochi","My Shiba Inu literally fell asleep on the subwoofer.",            128500, 0xff78350f, 0xffb45309, 0xfffde047, 7 }
        };
        return posts[juce::jlimit(0, NumPosts - 1, idx)];
    }

    void paintStudioPostCard(juce::Graphics& g) const
    {
        const auto& p = getPost(postIdx);
        const float ox = slideAnim * 120.0f;
        auto card = juce::Rectangle<float>(10.0f + ox, 92.0f, static_cast<float>(getWidth()) - 20.0f,
                                           static_cast<float>(getHeight()) - 186.0f);
        OS14Glass::fillGlassPanel(g, card, 18.0f, juce::Colour(0xff0f172a), 0.85f);

        // Post Author Header
        g.setColour(juce::Colour(p.accent));
        g.fillEllipse(card.getX() + 12.0f, card.getY() + 10.0f, 28.0f, 28.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(p.handle, static_cast<int>(card.getX() + 48), static_cast<int>(card.getY() + 9), 200, 16, juce::Justification::left);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.setFont(juce::FontOptions(9.8f));
        g.drawText(p.location, static_cast<int>(card.getX() + 48), static_cast<int>(card.getY() + 24), 200, 14, juce::Justification::left);

        // Rich Procedural Photo Artwork Canvas (Audio-Reactive!)
        auto photo = juce::Rectangle<float>(card.getX() + 10.0f, card.getY() + 46.0f,
                                            card.getWidth() - 20.0f, card.getHeight() - 122.0f);
        {
            juce::Path clip; clip.addRoundedRectangle(photo, 14.0f);
            g.saveState(); g.reduceClipRegion(clip);
            g.setGradientFill(juce::ColourGradient(juce::Colour(p.c1), photo.getTopLeft(),
                                                   juce::Colour(p.c2), photo.getBottomRight(), false));
            g.fillRect(photo);

            const float pk = getPeak ? getPeak() : 0.25f;
            const float pulse = 1.0f + juce::jlimit(0.0f, 0.45f, pk * 0.45f);
            const float cx = photo.getCentreX(), cy = photo.getCentreY();
            const auto ac = juce::Colour(p.accent);

            // Ambient radial studio light
            g.setGradientFill(juce::ColourGradient(ac.withAlpha(0.35f), cx, cy,
                                                   juce::Colours::transparentBlack, cx + 110.0f, cy + 110.0f, true));
            g.fillRect(photo);

            // Unique procedural studio graphic per post!
            if (p.artKind == 0 || p.artKind == 5) // Live Audio Bars / Festival Stage
            {
                for (int i = 0; i < 16; ++i)
                {
                    const float h = (26.0f + std::abs(std::sin(i * 0.7f + pk * 6.0f)) * 95.0f) * pulse;
                    g.setColour(ac.withAlpha(0.85f));
                    g.fillRoundedRectangle(photo.getX() + 16.0f + i * ((photo.getWidth() - 32.0f) / 16.0f),
                                           photo.getBottom() - h - 12.0f, 10.0f, h, 4.0f);
                }
            }
            else if (p.artKind == 1) // Pro-Q 4 EQ Curve Art
            {
                juce::Path curve;
                curve.startNewSubPath(photo.getX(), cy + 20.0f);
                curve.cubicTo(cx - 50.0f, cy + 20.0f, cx - 35.0f, cy - 55.0f * pulse, cx, cy - 55.0f * pulse);
                curve.cubicTo(cx + 35.0f, cy - 55.0f * pulse, cx + 45.0f, cy + 45.0f, photo.getRight(), cy + 15.0f);
                g.setColour(ac.withAlpha(0.28f)); g.strokePath(curve, juce::PathStrokeType(9.0f));
                g.setColour(ac); g.strokePath(curve, juce::PathStrokeType(3.0f));
                g.setColour(juce::Colours::white); g.fillEllipse(cx - 6.0f, cy - 55.0f * pulse - 6.0f, 12.0f, 12.0f);
            }
            else if (p.artKind == 3) // Platinum RIAA Disc Plaque
            {
                const float r = 68.0f * pulse;
                g.setGradientFill(juce::ColourGradient(juce::Colours::white, cx - r, cy - r,
                                                       juce::Colour(0xff64748b), cx + r, cy + r, false));
                g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
                g.setColour(juce::Colour(0xff1e293b)); g.drawEllipse(cx - r * 0.72f, cy - r * 0.72f, r * 1.44f, r * 1.44f, 1.5f);
                g.setColour(juce::Colour(0xff0f172a)); g.fillEllipse(cx - 20.0f, cy - 20.0f, 40.0f, 40.0f);
                g.setColour(juce::Colour(0xfffacc15)); g.fillEllipse(cx - 6.0f, cy - 6.0f, 12.0f, 12.0f);
            }
            else // Neon Piano Roll / Synth / Vinyl Waves
            {
                for (int i = 0; i < 6; ++i)
                {
                    const float ry = photo.getY() + 24.0f + i * 28.0f;
                    const float rw = 55.0f + ((i * 37) % 110);
                    const float rx = photo.getX() + 18.0f + ((i * 53) % 90);
                    g.setColour(ac.withAlpha(0.82f));
                    g.fillRoundedRectangle(rx, ry, rw * pulse, 16.0f, 6.0f);
                }
            }

            // Double-tap hint pill
            g.setColour(juce::Colour(0x88000000));
            g.fillRoundedRectangle(photo.getRight() - 118.0f, photo.getY() + 8.0f, 110.0f, 20.0f, 10.0f);
            g.setColour(juce::Colours::white.withAlpha(0.9f));
            g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText("Double-Tap to Like", static_cast<int>(photo.getRight() - 118.0f), static_cast<int>(photo.getY() + 8.0f), 110, 20, juce::Justification::centred);
            g.restoreState();
        }

        // Likes + Caption
        const int totalLikes = p.likes + extraLikes[static_cast<size_t>(postIdx)];
        g.setColour(likedFlags[static_cast<size_t>(postIdx)] ? juce::Colour(0xfff43f5e) : juce::Colours::white);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(formatCompact(totalLikes) + " likes  •  Post " + juce::String(postIdx + 1) + "/" + juce::String(NumPosts),
                   static_cast<int>(card.getX() + 14), static_cast<int>(photo.getBottom() + 8), static_cast<int>(card.getWidth() - 28), 16, juce::Justification::left);

        g.setColour(juce::Colours::white.withAlpha(0.86f));
        g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText(p.caption,
                         static_cast<int>(card.getX() + 14), static_cast<int>(photo.getBottom() + 26),
                         static_cast<int>(card.getWidth() - 28), 40, juce::Justification::topLeft, 2);
    }

    static void drawHeart(juce::Graphics& g, float cx, float cy, float r, juce::Colour col)
    {
        g.setColour(col);
        g.fillEllipse(cx - r * 0.9f, cy - r * 0.7f, r, r);
        g.fillEllipse(cx - r * 0.1f, cy - r * 0.7f, r, r);
        juce::Path tri;
        tri.startNewSubPath(cx - r * 0.85f, cy - r * 0.05f);
        tri.lineTo(cx + r * 0.85f, cy - r * 0.05f);
        tri.lineTo(cx, cy + r * 1.05f);
        tri.closeSubPath();
        g.fillPath(tri);
    }

    static juce::String formatCompact(int n)
    {
        if (n >= 1000000) return juce::String(static_cast<double>(n) / 1000000.0, 2) + "M";
        if (n >= 1000)    return juce::String(static_cast<double>(n) / 1000.0, 1) + "K";
        return juce::String(n);
    }

    void triggerPostLike()
    {
        likedFlags[static_cast<size_t>(postIdx)] = true;
        extraLikes[static_cast<size_t>(postIdx)] += 1;
        bigHeartTimer = 1.0f;
        awardFollowers(420 + juce::Random::getSystemRandom().nextInt(650));
        spawnHeartBurst(getWidth() * 0.5f, 255.0f);
        bumpSoundgoodizer(10.0f);
    }

    void switchPost(int next, float dir)
    {
        postIdx = next;
        slideAnim = dir;
        awardFollowers(160 + juce::Random::getSystemRandom().nextInt(240));
        bumpSoundgoodizer(6.0f);
        repaint();
    }

    void awardFollowers(int amount)
    {
        profile.followers += amount;
        lastObservedFollowers = profile.followers;
        spawnCloutPopup("+" + formatCompact(amount));
    }

    void spawnCloutPopup(const juce::String& txt) { popupText = txt; popupTimer = 1.0f; }

    void spawnHeartBurst(float cx, float cy)
    {
        auto& rng = juce::Random::getSystemRandom();
        for (int i = 0; i < 6; ++i)
        {
            hearts[static_cast<size_t>(heartCursor)] = {
                cx + (rng.nextFloat() - 0.5f) * 60.0f,
                cy + (rng.nextFloat() - 0.5f) * 28.0f,
                1.6f + rng.nextFloat() * 2.4f,
                6.0f + rng.nextFloat() * 6.0f,
                1.0f
            };
            heartCursor = (heartCursor + 1) % static_cast<int>(hearts.size());
        }
    }

    void bumpSoundgoodizer(float addPct)
    {
        if (auto* p = apvts.getParameter("insta_scroll"))
        {
            const float cur = apvts.getRawParameterValue("insta_scroll")->load();
            const float next = std::min(100.0f, cur + addPct);
            p->setValueNotifyingHost(p->convertTo0to1(next));
        }
    }

    void syncTabs()
    {
        const bool isReels = (activeTab == 0);
        reelsComp.setVisible(isReels);
        reelsComp.setAppActive(isActive && isReels);
        reelsTabBtn.setColour(juce::TextButton::buttonColourId, isReels ? juce::Colour(0xffdb2777) : juce::Colour(0xff1e293b));
        postsTabBtn.setColour(juce::TextButton::buttonColourId, !isReels ? juce::Colour(0xffdb2777) : juce::Colour(0xff1e293b));

        prevPostBtn.setVisible(!isReels); nextPostBtn.setVisible(!isReels);
        likePostBtn.setVisible(!isReels); repostBtn.setVisible(!isReels);
        repaint();
    }

    juce::AudioProcessorValueTreeState& apvts;
    InstaMixProfileState& profile;
    InstaMixReelsComponent& reelsComp;
    std::function<float()> getPeak;

    int activeTab = 0, postIdx = 0, lastObservedFollowers = 0, viralTick = 0, heartCursor = 0;
    bool isActive = false;
    float displayedFollowers = 12.0f, slideAnim = 0.0f, bigHeartTimer = 0.0f, popupTimer = 0.0f;
    juce::String popupText;
    std::array<bool, NumPosts> likedFlags {};
    std::array<int, NumPosts> extraLikes {};
    std::array<HeartP, 18> hearts {};

    juce::TextButton reelsTabBtn, postsTabBtn, boostBtn;
    juce::TextButton prevPostBtn, nextPostBtn, likePostBtn, repostBtn;
};
