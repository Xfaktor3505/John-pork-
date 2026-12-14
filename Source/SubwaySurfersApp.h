#pragma once
#include "VideoReelPlayer.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

// ==============================================================================
// Custom iPhone Squircle App Icon for SubwaySurf
// ==============================================================================
class SubwayIconButton : public juce::Button
{
public:
    SubwayIconButton() : juce::Button("SubwaySurf") {}

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        auto iconBox = area.removeFromTop(area.getWidth()).reduced(5.0f);
        if (down) iconBox = iconBox.reduced(2.0f);

        // Shadow
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(iconBox.translated(0.0f, 4.0f), 15.0f);

        // Subway Surfers Sky-Blue to Electric-Teal Gradient
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0284c7), iconBox.getTopLeft(),
                                               juce::Colour(0xff0f172a), iconBox.getBottomRight(), false));
        g.fillRoundedRectangle(iconBox, 15.0f);

        // Mini Perspective Subway Tracks inside icon
        const float cx = iconBox.getCentreX();
        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.drawLine(cx - 5.0f, iconBox.getY() + 18.0f, iconBox.getX() + 8.0f, iconBox.getBottom() - 6.0f, 2.0f);
        g.drawLine(cx + 5.0f, iconBox.getY() + 18.0f, iconBox.getRight() - 8.0f, iconBox.getBottom() - 6.0f, 2.0f);

        // Graffiti Yellow / Orange Spray-Paint "SUB" Badge
        g.setColour(juce::Colour(0xffea580c));
        g.setFont(juce::FontOptions(17.5f, juce::Font::bold));
        g.drawText("SURF", iconBox.translated(1.5f, 1.5f).toNearestInt(), juce::Justification::centred);
        g.setColour(juce::Colour(0xfffacc15));
        g.drawText("SURF", iconBox.toNearestInt(), juce::Justification::centred);

        // Gold Coin Dot in Top-Right
        g.setColour(juce::Colour(0xfffacc15));
        g.fillEllipse(iconBox.getRight() - 15.0f, iconBox.getY() + 6.0f, 9.0f, 9.0f);
        g.setColour(juce::Colour(0xffb45309));
        g.drawEllipse(iconBox.getRight() - 15.0f, iconBox.getY() + 6.0f, 9.0f, 9.0f, 1.2f);

        if (hover)
        {
            g.setColour(juce::Colours::white.withAlpha(0.12f));
            g.fillRoundedRectangle(iconBox, 15.0f);
        }
        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.drawRoundedRectangle(iconBox, 15.0f, 1.1f);

        // App Label
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(getButtonText(), area.toNearestInt(), juce::Justification::centred);
    }
};

// ==============================================================================
// SubwaySurf — Hour-Long Gameplay Video Player + Built-in Auto-Runner Fallback
// ==============================================================================
class SubwaySurfersApp : public juce::Component,
                         public juce::FileDragAndDropTarget
{
public:
    SubwaySurfersApp(VideoReelPlayer& videoPlayerRef,
                     std::function<float()> audioPeakProvider = nullptr)
        : videoPlayer(videoPlayerRef), getAudioPeak(std::move(audioPeakProvider))
    {
        auto styleBtn = [this](juce::TextButton& b, const juce::String& txt, juce::Colour bg)
        {
            b.setButtonText(txt);
            b.setColour(juce::TextButton::buttonColourId, bg);
            b.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
            addAndMakeVisible(b);
        };

        styleBtn(loadVideoBtn, "+ Video", juce::Colours::black.withAlpha(0.62f));
        loadVideoBtn.onClick = [this] { openVideoPicker(); };

        styleBtn(syncBtn, "Sync", juce::Colours::black.withAlpha(0.62f));
        syncBtn.onClick = [this]
        {
            scanSubwayFolder();
            syncVideoPlayback(true);
            showToast(videos.empty()
                          ? "Drop a 1-hr .mp4 in Documents\\TrapPhone\\SubwaySurfers"
                          : ("Loaded " + juce::String(videos.size()) + " Subway Gameplay Video(s)!"));
        };

        styleBtn(nextBtn, "Next", juce::Colours::black.withAlpha(0.62f));
        nextBtn.onClick = [this]
        {
            if (videos.size() > 1)
            {
                currentVideoIdx = (currentVideoIdx + 1) % static_cast<int>(videos.size());
                syncVideoPlayback(true);
                showToast("Playing: " + videos[static_cast<size_t>(currentVideoIdx)].getFileNameWithoutExtension());
            }
        };

        styleBtn(muteBtn, "MUTE", juce::Colours::black.withAlpha(0.65f));
        muteBtn.onClick = [this]
        {
            const bool nextMuted = !videoPlayer.isMuted();
            videoPlayer.setMuted(nextMuted);
            muteBtn.setButtonText(nextMuted ? "MUTE" : "SFX");
            muteBtn.setColour(juce::TextButton::buttonColourId,
                              nextMuted ? juce::Colours::black.withAlpha(0.65f) : juce::Colour(0xff22c55e));
        };

        styleBtn(hudBtn, "HUD", juce::Colour(0xff0284c7).withAlpha(0.82f));
        hudBtn.onClick = [this]
        {
            showHud = !showHud;
            hudBtn.setColour(juce::TextButton::buttonColourId,
                             showHud ? juce::Colour(0xff0284c7).withAlpha(0.82f) : juce::Colours::black.withAlpha(0.50f));
            updateControlVisibility();
            repaint();
        };

        // Seed built-in fallback trains
        trains[0] = { 0, 0.20f, juce::Colour(0xffdc2626) };
        trains[1] = { 2, 0.55f, juce::Colour(0xff2563eb) };
        trains[2] = { 1, 0.88f, juce::Colour(0xffeab308) };

        scanSubwayFolder();
        updateControlVisibility();
    }

    ~SubwaySurfersApp() override
    {
        if (isAppOpen)
            videoPlayer.stopPlayback();
    }

    void setAppActive(bool active)
    {
        if (isAppOpen == active) return;
        isAppOpen = active;
        if (active && videos.empty())
            scanSubwayFolder();
        syncVideoPlayback(true);
    }

    void scanSubwayFolder()
    {
        videos.clear();
        std::vector<juce::File> dirs;
        auto addDir = [&](const juce::File& d)
        {
            if (d.isDirectory())
            {
                for (const auto& existing : dirs)
                    if (existing == d) return;
                dirs.push_back(d);
            }
        };

        addDir(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("TrapPhone").getChildFile("SubwaySurfers"));
        addDir(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("OneDrive").getChildFile("Documents").getChildFile("TrapPhone").getChildFile("SubwaySurfers"));
        addDir(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Documents").getChildFile("TrapPhone").getChildFile("SubwaySurfers"));

        for (const auto& dir : dirs)
        {
            auto files = dir.findChildFiles(juce::File::findFiles, false, "*.mp4;*.mov;*.m4v;*.wmv");
            for (const auto& f : files)
                videos.push_back(f);
        }

        std::sort(videos.begin(), videos.end(),
                  [](const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural(b.getFileName()) < 0; });

        currentVideoIdx = 0;
        activeVideoPath.clear();
        updateControlVisibility();
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& f : files)
            if (VideoReelPlayer::isSupportedVideoFile(f))
                return true;
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override { isDragHovering = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { isDragHovering = false; repaint(); }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        isDragHovering = false;
        bool added = false;
        for (const auto& path : files)
        {
            if (VideoReelPlayer::isSupportedVideoFile(path))
            {
                videos.push_back(juce::File(path));
                currentVideoIdx = static_cast<int>(videos.size()) - 1;
                added = true;
            }
        }
        if (added)
        {
            activeVideoPath.clear();
            updateControlVisibility();
            syncVideoPlayback(true);
            showToast("Loaded Gameplay Video!");
        }
        repaint();
    }

    void tick()
    {
        const float dt = 1.0f / 30.0f;
        animTime += dt;
        sessionSeconds += dt;
        const float pk = juce::jlimit(0.0f, 1.0f, getAudioPeak ? getAudioPeak() : 0.0f);
        audioPulse = audioPulse * 0.78f + pk * 0.22f;

        if (toastTimer > 0.0f)
            toastTimer = std::max(0.0f, toastTimer - dt);

        // Keep endless score & coins ticking up
        simScore += 3 + static_cast<int>(audioPulse * 8.0f);
        if (static_cast<int>(animTime * 30.0f) % 9 == 0)
            simCoins++;

        // Animate built-in fallback auto-runner (3 lanes + oncoming trains)
        const float speed = 0.018f + audioPulse * 0.012f;
        trackScroll = std::fmod(trackScroll + speed * 4.5f, 1.0f);

        auto& rng = juce::Random::getSystemRandom();
        const juce::Colour trainPalette[4] = {
            juce::Colour(0xffdc2626), juce::Colour(0xff2563eb),
            juce::Colour(0xffeab308), juce::Colour(0xff16a34a)
        };

        bool laneBlocked[3] = { false, false, false };
        for (auto& tr : trains)
        {
            tr.z += speed;
            if (tr.z > 1.18f)
            {
                tr.z = -0.15f - rng.nextFloat() * 0.35f;
                tr.lane = rng.nextInt(3);
                tr.col = trainPalette[rng.nextInt(4)];
            }
            if (tr.z > 0.42f && tr.z < 0.98f && tr.lane >= 0 && tr.lane < 3)
                laneBlocked[tr.lane] = true;
        }

        // Auto-dodge surfer AI so the fallback looks like a real pro playthrough
        if (laneBlocked[targetLane])
        {
            for (int candidate = 0; candidate < 3; ++candidate)
            {
                if (!laneBlocked[candidate]) { targetLane = candidate; break; }
            }
        }
        surferLaneX += (static_cast<float>(targetLane - 1) - surferLaneX) * 0.22f;

        if (isAppOpen)
            syncVideoPlayback(false);

        repaint();
    }

    void resized() override
    {
        const int w = getWidth();
        loadVideoBtn.setBounds(10, 10, 62, 22);
        syncBtn.setBounds(76, 10, 44, 22);
        nextBtn.setBounds(124, 10, 42, 22);
        muteBtn.setBounds(w - 94, 10, 42, 22);
        hudBtn.setBounds(w - 48, 10, 38, 22);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        juce::Path clip; clip.addRoundedRectangle(b, 18.0f);
        g.saveState(); g.reduceClipRegion(clip);

        g.fillAll(juce::Colour(0xff070a12));

        // 1. Real 1-Hour Gameplay Video Frame (if present in Documents\TrapPhone\SubwaySurfers)
        bool drewRealVideo = false;
        if (!videos.empty())
        {
            auto frame = videoPlayer.getLatestFrame();
            if (frame.isValid())
            {
                g.drawImage(frame, b, juce::RectanglePlacement(juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination));
                drewRealVideo = true;
            }
        }

        // 2. Built-in 3-Lane Auto-Playthrough Fallback
        if (!drewRealVideo)
            drawBuiltInPlaythrough(g, b);

        // 3. Optional Subway Surfers HUD Overlay
        if (showHud)
        {
            g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.70f), 0.0f, b.getY(),
                                                   juce::Colours::transparentBlack, 0.0f, b.getY() + 86.0f, false));
            g.fillRect(b.withHeight(86.0f));

            g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, 0.0f, b.getBottom() - 88.0f,
                                                   juce::Colours::black.withAlpha(0.84f), 0.0f, b.getBottom(), false));
            g.fillRect(b.withTrimmedTop(b.getHeight() - 88.0f));

            // Score + Multiplier Pill (Subway Surfers style)
            auto scorePill = juce::Rectangle<float>(b.getRight() - 122.0f, 40.0f, 112.0f, 24.0f);
            g.setColour(juce::Colour(0xaa0f172a)); g.fillRoundedRectangle(scorePill, 8.0f);
            g.setColour(juce::Colour(0xfffacc15)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText("x30  " + juce::String(simScore).paddedLeft('0', 6), scorePill.toNearestInt(), juce::Justification::centred);

            // Session Focus Timer (counting toward 1 hour)
            const int totalSec = static_cast<int>(sessionSeconds);
            const int mins = (totalSec / 60) % 60;
            const int secs = totalSec % 60;
            const int hrs  = totalSec / 3600;
            const juce::String timerStr = juce::String(hrs).paddedLeft('0', 2) + ":"
                                        + juce::String(mins).paddedLeft('0', 2) + ":"
                                        + juce::String(secs).paddedLeft('0', 2);

            auto timePill = juce::Rectangle<float>(10.0f, 40.0f, 120.0f, 24.0f);
            g.setColour(juce::Colour(0xaa0f172a)); g.fillRoundedRectangle(timePill, 8.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText("LOCKED IN  " + timerStr, timePill.toNearestInt(), juce::Justification::centred);

            // Bottom Now-Playing Status
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            if (drewRealVideo)
            {
                const auto& curFile = videos[static_cast<size_t>(currentVideoIdx % static_cast<int>(videos.size()))];
                g.drawText("PLAYTHROUGH: " + curFile.getFileNameWithoutExtension().substring(0, 32),
                           14, static_cast<int>(b.getBottom() - 48), static_cast<int>(b.getWidth() - 28), 18, juce::Justification::left);
                g.setColour(juce::Colours::white.withAlpha(0.68f)); g.setFont(juce::FontOptions(10.0f));
                g.drawText("Looping real MP4  |  Click HUD to hide overlays",
                           14, static_cast<int>(b.getBottom() - 28), static_cast<int>(b.getWidth() - 28), 16, juce::Justification::left);
            }
            else
            {
                g.drawText("AUTO-RUNNER SIM  |  COINS: " + juce::String(simCoins),
                           14, static_cast<int>(b.getBottom() - 48), static_cast<int>(b.getWidth() - 28), 18, juce::Justification::left);
                g.setColour(juce::Colours::white.withAlpha(0.70f)); g.setFont(juce::FontOptions(10.0f));
                g.drawText("Drop a 1-hr .mp4 here or in Documents\\TrapPhone\\SubwaySurfers",
                           14, static_cast<int>(b.getBottom() - 28), static_cast<int>(b.getWidth() - 28), 16, juce::Justification::left);
            }
        }

        if (isDragHovering)
        {
            g.setColour(juce::Colour(0xcc0f172a)); g.fillRect(b);
            g.setColour(juce::Colour(0xfffacc15)); g.drawRoundedRectangle(b.reduced(12.0f), 14.0f, 3.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(16.5f, juce::Font::bold));
            g.drawText("DROP SUBWAY SURFERS .MP4\nTO PLAY FULLSCREEN", b.toNearestInt(), juce::Justification::centred);
        }

        if (toastTimer > 0.0f)
        {
            const float a = juce::jlimit(0.0f, 1.0f, toastTimer * 1.5f);
            auto tb = juce::Rectangle<float>(16.0f, 74.0f, b.getWidth() - 32.0f, 26.0f);
            g.setColour(juce::Colour(0xff22c55e).withAlpha(0.92f * a)); g.fillRoundedRectangle(tb, 8.0f);
            g.setColour(juce::Colours::white.withAlpha(a)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText(toastMessage, tb.toNearestInt(), juce::Justification::centred);
        }

        g.restoreState();
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawRoundedRectangle(b, 18.0f, 1.0f);
    }

private:
    struct SimTrain
    {
        int lane = 0; // 0 = left, 1 = mid, 2 = right
        float z = 0.0f;
        juce::Colour col { 0xffdc2626 };
    };

    void updateControlVisibility()
    {
        loadVideoBtn.setVisible(showHud);
        syncBtn.setVisible(showHud);
        nextBtn.setVisible(showHud && videos.size() > 1);
        muteBtn.setVisible(showHud && !videos.empty());
        hudBtn.setVisible(true);
    }

    void syncVideoPlayback(bool forceReload)
    {
        if (!isAppOpen || videos.empty())
        {
            if (videoRunning)
            {
                videoPlayer.stopPlayback();
                videoRunning = false;
                activeVideoPath.clear();
            }
            return;
        }

        const auto& targetFile = videos[static_cast<size_t>(currentVideoIdx % static_cast<int>(videos.size()))];
        if (forceReload || !videoRunning || activeVideoPath != targetFile.getFullPathName())
        {
            activeVideoPath = targetFile.getFullPathName();
            videoRunning = true;
            videoPlayer.loadVideo(targetFile);
        }
    }

    void openVideoPicker()
    {
        const auto startDir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("TrapPhone").getChildFile("SubwaySurfers");
        fileChooser = std::make_unique<juce::FileChooser>(
            "Select Subway Surfers Gameplay (.mp4 / .mov)",
            startDir.isDirectory() ? startDir : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
            "*.mp4;*.mov;*.m4v;*.wmv");

        fileChooser->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
            [this](const juce::FileChooser& fc)
            {
                auto res = fc.getResults();
                if (res.isEmpty()) return;
                videos.clear();
                for (const auto& f : res)
                    if (VideoReelPlayer::isSupportedVideoFile(f.getFullPathName()))
                        videos.push_back(f);
                currentVideoIdx = 0;
                activeVideoPath.clear();
                updateControlVisibility();
                syncVideoPlayback(true);
                showToast("Loaded " + juce::String(videos.size()) + " Gameplay Video(s)!");
                repaint();
            });
    }

    void showToast(const juce::String& msg) { toastMessage = msg; toastTimer = 2.5f; }

    void drawBuiltInPlaythrough(juce::Graphics& g, juce::Rectangle<float> b)
    {
        const float hy = b.getY() + b.getHeight() * 0.36f;
        const float cx = b.getCentreX();

        // Sunny Subway Sky + Distant City Silhouette
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0284c7), 0.0f, b.getY(),
                                               juce::Colour(0xff38bdf8), 0.0f, hy, false));
        g.fillRect(b.withBottom(hy));

        g.setColour(juce::Colour(0xff0c4a6e));
        for (int i = 0; i < 9; ++i)
        {
            const float bw = b.getWidth() / 9.0f;
            const float bh = 32.0f + static_cast<float>((i * 29) % 58);
            g.fillRect(b.getX() + i * bw, hy - bh, bw - 3.0f, bh);
        }

        // Gravel Track Bed
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff475569), 0.0f, hy,
                                               juce::Colour(0xff1e293b), 0.0f, b.getBottom(), false));
        g.fillRect(b.withTop(hy));

        // 3 Perspective Subway Tracks
        const float topSpread = 22.0f, botSpread = 122.0f;
        for (int lane = -1; lane <= 1; ++lane)
        {
            const float tx = cx + lane * topSpread;
            const float bx = cx + lane * botSpread;
            g.setColour(juce::Colour(0xff94a3b8).withAlpha(0.72f));
            g.drawLine(tx - 5.0f, hy, bx - 30.0f, b.getBottom(), 2.2f);
            g.drawLine(tx + 5.0f, hy, bx + 30.0f, b.getBottom(), 2.2f);
        }

        // Scrolling Wooden Railroad Ties
        g.setColour(juce::Colour(0xff334155));
        for (int r = 0; r < 14; ++r)
        {
            const float t = (static_cast<float>(r) + trackScroll) / 14.0f;
            const float p = t * t;
            const float y = hy + p * (b.getBottom() - hy);
            const float halfW = 36.0f + p * 155.0f;
            g.fillRect(cx - halfW, y, halfW * 2.0f, 2.0f + p * 4.5f);
        }

        // Golden Coins Stream in Surfer's Current Target Lane
        for (int c = 0; c < 6; ++c)
        {
            const float t = std::fmod(trackScroll + c * 0.165f, 1.0f);
            const float p = t * t;
            const float laneOff = static_cast<float>(targetLane - 1);
            const float coinX = cx + laneOff * (topSpread + p * (botSpread - topSpread));
            const float coinY = hy + p * (b.getBottom() - hy - 80.0f);
            const float rad = 3.0f + p * 9.0f;
            g.setColour(juce::Colour(0xfffacc15));
            g.fillEllipse(coinX - rad * 0.8f, coinY - rad, rad * 1.6f, rad * 2.0f);
            g.setColour(juce::Colour(0xffca8a04));
            g.drawEllipse(coinX - rad * 0.8f, coinY - rad, rad * 1.6f, rad * 2.0f, 1.2f);
        }

        // Draw Oncoming Subway Trains (Back-to-Front painter's order)
        std::array<int, 3> order = { 0, 1, 2 };
        std::sort(order.begin(), order.end(), [this](int a, int b) { return trains[static_cast<size_t>(a)].z < trains[static_cast<size_t>(b)].z; });

        for (int idx : order)
        {
            const auto& tr = trains[static_cast<size_t>(idx)];
            if (tr.z <= 0.02f || tr.z > 1.12f) continue;
            const float p = tr.z * tr.z;
            const float laneOff = static_cast<float>(tr.lane - 1);
            const float tx = cx + laneOff * (topSpread + p * (botSpread - topSpread));
            const float ty = hy + p * (b.getBottom() - hy);
            const float tw = 16.0f + p * 78.0f;
            const float th = 18.0f + p * 92.0f;

            auto front = juce::Rectangle<float>(tx - tw * 0.5f, ty - th, tw, th);
            g.setColour(tr.col.darker(0.35f));
            g.fillRoundedRectangle(front.translated(0.0f, -th * 0.14f).reduced(tw * 0.06f, 0.0f), 6.0f);
            g.setColour(tr.col);
            g.fillRoundedRectangle(front, 6.0f);
            // Windshield + Headlights
            g.setColour(juce::Colour(0xff0f172a));
            g.fillRoundedRectangle(front.reduced(tw * 0.12f, th * 0.14f).withHeight(th * 0.34f), 3.0f);
            g.setColour(juce::Colour(0xfffef08a));
            g.fillEllipse(front.getX() + tw * 0.14f, front.getBottom() - th * 0.24f, tw * 0.16f, tw * 0.16f);
            g.fillEllipse(front.getRight() - tw * 0.30f, front.getBottom() - th * 0.24f, tw * 0.16f, tw * 0.16f);
        }

        // Hoverboard Surfer Sprite (Bottom Foreground)
        const float sx = cx + surferLaneX * 92.0f;
        const float sy = b.getBottom() - 108.0f - std::abs(std::sin(animTime * 9.0f)) * (7.0f + audioPulse * 12.0f);

        // Glowing Hoverboard
        g.setColour(juce::Colour(0xffec4899).withAlpha(0.42f));
        g.fillEllipse(sx - 26.0f, sy + 18.0f, 52.0f, 16.0f);
        g.setColour(juce::Colour(0xff22d3ee));
        g.fillRoundedRectangle(sx - 22.0f, sy + 14.0f, 44.0f, 11.0f, 5.0f);

        // Surfer Hoodie + Cap
        g.setColour(juce::Colour(0xff2563eb));
        g.fillRoundedRectangle(sx - 13.0f, sy - 20.0f, 26.0f, 34.0f, 8.0f);
        g.setColour(juce::Colour(0xfffef08a));
        g.fillEllipse(sx - 11.0f, sy - 40.0f, 22.0f, 22.0f);
        g.setColour(juce::Colour(0xffef4444));
        g.fillRoundedRectangle(sx - 13.0f, sy - 43.0f, 26.0f, 9.0f, 4.0f);
    }

    VideoReelPlayer& videoPlayer;
    std::function<float()> getAudioPeak;

    juce::TextButton loadVideoBtn, syncBtn, nextBtn, muteBtn, hudBtn;
    std::vector<juce::File> videos;
    std::unique_ptr<juce::FileChooser> fileChooser;

    bool isAppOpen = false, videoRunning = false, showHud = true, isDragHovering = false;
    int currentVideoIdx = 0, targetLane = 1, simScore = 10420, simCoins = 84;
    float animTime = 0.0f, sessionSeconds = 0.0f, audioPulse = 0.0f, trackScroll = 0.0f, surferLaneX = 0.0f, toastTimer = 0.0f;
    juce::String activeVideoPath, toastMessage;
    std::array<SimTrain, 3> trains;
};
