#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

class InstaMixReelsComponent : public juce::Component
{
public:
    InstaMixReelsComponent(juce::AudioProcessorValueTreeState& state,
                           std::function<float()> audioPeakProvider)
        : apvts(state), getAudioPeak(std::move(audioPeakProvider))
    {
        loadPhotosBtn.setButtonText("+ Photos");
        loadPhotosBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.55f));
        loadPhotosBtn.onClick = [this] { openPhotoPicker(); };
        addAndMakeVisible(loadPhotosBtn);

        resetBtn.setButtonText("0");
        resetBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.55f));
        resetBtn.onClick = [this] { setScroll(0); };
        addAndMakeVisible(resetBtn);

        modeBtn.setButtonText("A");
        modeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffe1306c));
        modeBtn.onClick = [this]
        {
            if (auto* p = apvts.getParameter("insta_mode"))
            {
                const int cur = static_cast<int>(std::round(apvts.getRawParameterValue("insta_mode")->load()));
                const int next = (cur + 1) % 4;
                p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(next)));
                const char* labels[4] = { "A", "B", "C", "D" };
                modeBtn.setButtonText(labels[next]);
            }
        };
        addAndMakeVisible(modeBtn);

        prevBtn.setButtonText("^");
        prevBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.45f));
        prevBtn.onClick = [this] { advanceScroll(-1); };
        addAndMakeVisible(prevBtn);

        nextBtn.setButtonText("v");
        nextBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.45f));
        nextBtn.onClick = [this] { advanceScroll(1); };
        addAndMakeVisible(nextBtn);
    }

    void tick()
    {
        animTime += 1.0f / 30.0f;
        audioPulse = audioPulse * 0.78f + juce::jlimit(0.0f, 1.0f, getAudioPeak ? getAudioPeak() : 0.0f) * 0.22f;
        if (std::abs(slideOffset) > 0.5f)
            slideOffset *= 0.72f;
        else
            slideOffset = 0.0f;

        if (heartPopAlpha > 0.01f)
            heartPopAlpha *= 0.88f;
        else
            heartPopAlpha = 0.0f;

        repaint();
    }

    void resized() override
    {
        const int w = getWidth();
        loadPhotosBtn.setBounds(10, 40, 68, 24);
        modeBtn.setBounds(w - 76, 40, 28, 24);
        resetBtn.setBounds(w - 42, 40, 32, 24);

        prevBtn.setBounds(w - 38, 96, 28, 28);
        nextBtn.setBounds(w - 38, 130, 28, 28);
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (wheel.deltaY < -0.05f) advanceScroll(1);
        else if (wheel.deltaY > 0.05f) advanceScroll(-1);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragStartY = e.position.y;
        const int cardIdx = getCurrentScroll() % 25;

        // Check right-side Heart button hit
        auto heartBox = juce::Rectangle<float>(getWidth() - 52.0f, getHeight() - 255.0f, 44.0f, 44.0f);
        if (heartBox.contains(e.position))
        {
            likedCards[cardIdx] = !likedCards[cardIdx];
            if (likedCards[cardIdx]) { heartPopPos = e.position; heartPopAlpha = 1.0f; }
            repaint();
            return;
        }

        // Check Follow pill hit
        auto followBox = juce::Rectangle<float>(165.0f, getHeight() - 88.0f, 58.0f, 22.0f);
        if (followBox.contains(e.position))
        {
            followedCards[cardIdx] = !followedCards[cardIdx];
            repaint();
            return;
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const int cardIdx = getCurrentScroll() % 25;
        likedCards[cardIdx] = true;
        heartPopPos = e.position;
        heartPopAlpha = 1.0f;
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        const float dy = e.position.y - dragStartY;
        if (dy < -32.0f) advanceScroll(1);
        else if (dy > 32.0f) advanceScroll(-1);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        juce::Path clip;
        clip.addRoundedRectangle(b, 18.0f);
        g.saveState();
        g.reduceClipRegion(clip);

        const int scroll = getCurrentScroll();
        const int cardIdx = scroll % 25;

        // 1. Full-Bleed Portrait Reel Visual (Real Photo OR 30fps Animated Scene)
        auto media = b.translated(0.0f, slideOffset);
        if (!userPhotos.empty())
            drawRealPhotoReel(g, media, scroll % static_cast<int>(userPhotos.size()));
        else
            drawAnimatedReel(g, media, cardIdx);

        // 2. Top & Bottom Cinematic Scrims (Instagram Reels look)
        g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.72f), 0.0f, b.getY(),
                                               juce::Colours::transparentBlack, 0.0f, b.getY() + 92.0f, false));
        g.fillRect(b.withHeight(92.0f));

        g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, 0.0f, b.getBottom() - 180.0f,
                                               juce::Colours::black.withAlpha(0.86f), 0.0f, b.getBottom(), false));
        g.fillRect(b.withTrimmedTop(b.getHeight() - 180.0f));

        // 3. Top Soundgoodizer Doomscroll Progress Bar (0..100)
        auto bar = juce::Rectangle<float>(10.0f, 10.0f, b.getWidth() - 20.0f, 20.0f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(bar, 10.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff58529), bar.getTopLeft(),
                                               juce::Colour(0xffdd2a7b), bar.getTopRight(), false));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (scroll / 100.0f)), 10.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("INSTAMIX  " + juce::String(scroll) + "/100  |  MIXED: " + juce::String(scroll) + "%",
                   bar.toNearestInt(), juce::Justification::centred);

        // 4. Right-Side Vertical Reels Action Rail (Like, Comment, Repost, Share, Save, Spinning Disc)
        drawReelsActionRail(g, b, cardIdx, scroll);

        // 5. Bottom-Left Creator Overlay (Avatar, Handle, Follow, Audio Track, Caption)
        drawCreatorOverlay(g, b, cardIdx);

        // 6. Double-Tap Floating Heart Animation
        if (heartPopAlpha > 0.01f)
        {
            const float scale = 1.0f + (1.0f - heartPopAlpha) * 0.65f;
            drawHeartIcon(g, heartPopPos.x, heartPopPos.y - (1.0f - heartPopAlpha) * 35.0f,
                          24.0f * scale, juce::Colour(0xfff43f5e).withAlpha(heartPopAlpha), true);
        }

        g.restoreState();

        // Outer subtle glass border
        g.setColour(juce::Colours::white.withAlpha(0.12f));
        g.drawRoundedRectangle(b, 18.0f, 1.0f);
    }

private:
    int getCurrentScroll() const
    {
        return static_cast<int>(std::round(apvts.getRawParameterValue("insta_scroll")->load()));
    }

    void advanceScroll(int delta)
    {
        const int cur = getCurrentScroll();
        const int next = juce::jlimit(0, 100, cur + delta);
        if (next != cur)
        {
            slideOffset = (delta > 0) ? 140.0f : -140.0f;
            setScroll(next);
        }
    }

    void setScroll(int val)
    {
        if (auto* p = apvts.getParameter("insta_scroll"))
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(val)));
        repaint();
    }

    void openPhotoPicker()
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Select Meme/Photo Files for InstaMix Reels",
            juce::File::getSpecialLocation(juce::File::userPicturesDirectory),
            "*.png;*.jpg;*.jpeg");

        fileChooser->launchAsync(
            juce::FileBrowserComponent::openMode |
            juce::FileBrowserComponent::canSelectFiles |
            juce::FileBrowserComponent::canSelectMultipleItems,
            [this](const juce::FileChooser& fc)
            {
                auto results = fc.getResults();
                if (results.isEmpty()) return;
                userPhotos.clear();
                for (const auto& f : results)
                {
                    if (auto img = juce::ImageFileFormat::loadFrom(f); img.isValid())
                        userPhotos.push_back(img);
                }
                repaint();
            });
    }

    void drawRealPhotoReel(juce::Graphics& g, juce::Rectangle<float> area, int photoIdx)
    {
        const auto& img = userPhotos[static_cast<size_t>(photoIdx)];
        // Smooth Ken Burns zoom + subtle beat bounce
        const float zoom = 1.06f + 0.04f * std::sin(animTime * 0.7f) + audioPulse * 0.05f;
        const float panX = std::sin(animTime * 0.45f) * 10.0f;
        const float panY = std::cos(animTime * 0.35f) * 8.0f;
        auto zoomed = area.withSizeKeepingCentre(area.getWidth() * zoom, area.getHeight() * zoom).translated(panX, panY);
        g.drawImage(img, zoomed, juce::RectanglePlacement::fillDestination);
    }

    void drawAnimatedReel(juce::Graphics& g, juce::Rectangle<float> b, int cardIdx)
    {
        const int scene = (cardIdx == 0) ? 0 : (1 + ((cardIdx - 1) % 6));
        const auto accent = juce::Colour::fromHSV(std::fmod(cardIdx * 0.11f, 1.0f), 0.82f, 0.96f, 1.0f);

        if (scene == 0)
        {
            // SCENE 0: PS1-Style 3D Grocery Store Aisle + Bouncing Yellow Ball (Tribute!)
            const float horizonY = b.getY() + b.getHeight() * 0.48f;
            const float cx = b.getCentreX();

            // Ceiling
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a473d), 0.0f, b.getY(),
                                                   juce::Colour(0xff9a9687), 0.0f, horizonY, false));
            g.fillRect(b.withBottom(horizonY));

            // Fluorescent ceiling lights in perspective
            g.setColour(juce::Colour(0xffe2e8f0));
            for (int k = 0; k < 2; ++k)
            {
                juce::Path light;
                const float side = (k == 0) ? -1.0f : 1.0f;
                light.startNewSubPath(cx + side * 26.0f, b.getY() + 18.0f);
                light.lineTo(cx + side * 40.0f, b.getY() + 18.0f);
                light.lineTo(cx + side * 24.0f, b.getY() + 92.0f);
                light.lineTo(cx + side * 16.0f, b.getY() + 92.0f);
                light.closeSubPath();
                g.fillPath(light);
            }

            // Perspective tiled floor
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xffb8b8b2), 0.0f, horizonY,
                                                   juce::Colour(0xffe5e5e0), 0.0f, b.getBottom(), false));
            g.fillRect(b.withTop(horizonY));

            g.setColour(juce::Colours::black.withAlpha(0.22f));
            for (int i = -4; i <= 4; ++i)
                g.drawLine(cx + i * 24.0f, horizonY, cx + i * 115.0f, b.getBottom(), 1.2f);
            const float scrollZ = std::fmod(animTime * 1.4f, 1.0f);
            for (int r = 0; r < 9; ++r)
            {
                const float t = (static_cast<float>(r) + scrollZ) / 9.0f;
                const float y = horizonY + (t * t) * (b.getBottom() - horizonY);
                g.drawHorizontalLine(static_cast<int>(y), b.getX(), b.getRight());
            }

            // Left "DAIRY" Refrigerated Case
            auto dairy = juce::Rectangle<float>(b.getX() + 8.0f, horizonY - 128.0f, b.getWidth() * 0.44f, 142.0f);
            g.setColour(juce::Colour(0xff2b4c59)); g.fillRect(dairy);
            g.setColour(juce::Colour(0xff111827)); g.fillRect(dairy.withTop(dairy.getBottom() - 16.0f));
            g.setColour(juce::Colour(0xffcbd5e1)); g.fillRect(dairy.reduced(6.0f, 22.0f).withBottom(dairy.getBottom() - 18.0f));
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText("DAIRY", static_cast<int>(dairy.getX()), static_cast<int>(dairy.getY() + 3), static_cast<int>(dairy.getWidth()), 16, juce::Justification::centred);
            // Milk & OJ jugs inside cooler
            for (int row = 0; row < 3; ++row)
            {
                const float sy = dairy.getY() + 28.0f + row * 31.0f;
                g.setColour(juce::Colour(0xff334155)); g.fillRect(dairy.getX() + 6.0f, sy + 20.0f, dairy.getWidth() - 12.0f, 3.0f);
                for (int col = 0; col < 6; ++col)
                {
                    g.setColour((row == 2 && col > 2) ? juce::Colour(0xfff59e0b) : juce::Colours::white);
                    g.fillRoundedRectangle(dairy.getX() + 12.0f + col * 22.0f, sy + 4.0f, 14.0f, 16.0f, 2.0f);
                }
            }

            // Right Cereal & Snack Shelves
            auto shelf = juce::Rectangle<float>(cx + 12.0f, horizonY - 110.0f, b.getWidth() * 0.44f, 124.0f);
            g.setColour(juce::Colour(0xffd6d3c9)); g.fillRect(shelf);
            const juce::Colour boxCols[4] = { juce::Colour(0xffdc2626), juce::Colour(0xfff59e0b), juce::Colour(0xff16a34a), juce::Colour(0xff2563eb) };
            for (int row = 0; row < 4; ++row)
            {
                const float sy = shelf.getY() + 6.0f + row * 29.0f;
                g.setColour(juce::Colour(0xff78716c)); g.fillRect(shelf.getX(), sy + 22.0f, shelf.getWidth(), 3.0f);
                for (int col = 0; col < 5; ++col)
                {
                    g.setColour(boxCols[(row + col) % 4]);
                    g.fillRect(shelf.getX() + 6.0f + col * 26.0f, sy + 2.0f, 20.0f, 20.0f);
                }
            }

            // Bouncing Yellow Ball / Orange rolling down the aisle!
            const float bounce = std::abs(std::sin(animTime * 4.6f));
            const float ballX = cx - 8.0f + std::sin(animTime * 1.9f) * 34.0f;
            const float ballGroundY = horizonY + 86.0f + std::sin(animTime * 1.3f) * 20.0f;
            const float ballY = ballGroundY - bounce * (48.0f + audioPulse * 35.0f);
            const float ballR = 16.0f + audioPulse * 4.0f;

            // Floor shadow
            g.setColour(juce::Colours::black.withAlpha(0.28f * (1.0f - bounce * 0.5f)));
            g.fillEllipse(ballX - ballR * 0.9f, ballGroundY + 10.0f, ballR * 1.8f, 7.0f);
            // Yellow textured sphere
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xfffef08a), ballX - 5.0f, ballY - 6.0f,
                                                   juce::Colour(0xffca8a04), ballX + ballR, ballY + ballR, true));
            g.fillEllipse(ballX - ballR, ballY - ballR, ballR * 2.0f, ballR * 2.0f);
        }
        else if (scene == 1)
        {
            // SCENE 1: Animated 3D Synthwave Highway + Pulsing Sun
            const float hy = b.getY() + b.getHeight() * 0.52f;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0f0524), 0.0f, b.getY(),
                                                   juce::Colour(0xff581c87), 0.0f, hy, false));
            g.fillRect(b.withBottom(hy));
            g.setColour(juce::Colour(0xff090414)); g.fillRect(b.withTop(hy));

            const float sunR = 68.0f + audioPulse * 18.0f;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xfffde047), b.getCentreX(), hy - sunR,
                                                   juce::Colour(0xffec4899), b.getCentreX(), hy + 10.0f, false));
            g.fillEllipse(b.getCentreX() - sunR, hy - sunR * 0.85f, sunR * 2.0f, sunR * 2.0f);

            g.setColour(juce::Colour(0xffec4899).withAlpha(0.7f));
            for (int i = -5; i <= 5; ++i)
                g.drawLine(b.getCentreX() + i * 18.0f, hy, b.getCentreX() + i * 95.0f, b.getBottom(), 1.4f);
            const float z = std::fmod(animTime * 1.8f, 1.0f);
            for (int r = 0; r < 10; ++r)
            {
                float t = (static_cast<float>(r) + z) / 10.0f;
                float y = hy + (t * t) * (b.getBottom() - hy);
                g.drawHorizontalLine(static_cast<int>(y), b.getX(), b.getRight());
            }
        }
        else if (scene == 2)
        {
            // SCENE 2: Beat-Reactive 808 Subwoofer Cone + Shockwaves
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff111827), b.getTopLeft(),
                                                   juce::Colour(0xff030712), b.getBottomRight(), false));
            g.fillRect(b);
            const float cx = b.getCentreX(), cy = b.getCentreY() - 20.0f;
            const float kick = std::pow(std::abs(std::sin(animTime * 5.2f)), 4.0f) * 0.45f + audioPulse * 0.85f;
            for (int r = 0; r < 3; ++r)
            {
                float phase = std::fmod(animTime * 0.9f + r * 0.33f, 1.0f);
                float rad = 75.0f + phase * 130.0f;
                g.setColour(accent.withAlpha((1.0f - phase) * 0.45f));
                g.drawEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, 3.0f);
            }
            const float coneR = 96.0f + kick * 16.0f;
            g.setColour(juce::Colour(0xff1f2937)); g.fillEllipse(cx - 115.0f, cy - 115.0f, 230.0f, 230.0f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff374151), cx - coneR, cy - coneR,
                                                   juce::Colour(0xff090b10), cx + coneR, cy + coneR, true));
            g.fillEllipse(cx - coneR, cy - coneR, coneR * 2.0f, coneR * 2.0f);
            const float capR = 38.0f + kick * 10.0f;
            g.setColour(accent); g.drawEllipse(cx - coneR, cy - coneR, coneR * 2.0f, coneR * 2.0f, 3.0f);
            g.setColour(juce::Colour(0xff0f172a)); g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
            g.setColour(juce::Colours::white.withAlpha(0.7f)); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            g.drawText("808", static_cast<int>(cx - 30), static_cast<int>(cy - 10), 60, 20, juce::Justification::centred);
        }
        else if (scene == 3)
        {
            // SCENE 3: Real-Time 3D Rotating Wireframe Cube
            g.setGradientFill(juce::ColourGradient(accent.withMultipliedBrightness(0.22f), b.getTopLeft(),
                                                   juce::Colour(0xff05070e), b.getBottomRight(), false));
            g.fillRect(b);
            const float ax = animTime * 0.9f, ay = animTime * 1.25f;
            const float cx = b.getCentreX(), cy = b.getCentreY() - 25.0f;
            const float sz = 78.0f + audioPulse * 24.0f;
            std::array<juce::Point<float>, 8> pts;
            for (int i = 0; i < 8; ++i)
            {
                float x = (i & 1) ? 1.0f : -1.0f, y = (i & 2) ? 1.0f : -1.0f, z = (i & 4) ? 1.0f : -1.0f;
                float ry = y * std::cos(ax) - z * std::sin(ax), rz = y * std::sin(ax) + z * std::cos(ax);
                float rx = x * std::cos(ay) + rz * std::sin(ay); rz = -x * std::sin(ay) + rz * std::cos(ay);
                float persp = 3.2f / (4.4f - rz);
                pts[i] = { cx + rx * sz * persp, cy + ry * sz * persp };
            }
            const int edges[12][2] = { {0,1},{1,3},{3,2},{2,0},{4,5},{5,7},{7,6},{6,4},{0,4},{1,5},{2,6},{3,7} };
            g.setColour(accent);
            for (auto& e : edges) g.drawLine(pts[e[0]].x, pts[e[0]].y, pts[e[1]].x, pts[e[1]].y, 2.8f);
            g.setColour(juce::Colours::white);
            for (auto& p : pts) g.fillEllipse(p.x - 4.0f, p.y - 4.0f, 8.0f, 8.0f);
        }
        else if (scene == 4)
        {
            // SCENE 4: 3D Warp-Speed Starfield
            g.fillAll(juce::Colour(0xff030612));
            const float cx = b.getCentreX(), cy = b.getCentreY() - 10.0f;
            for (int i = 0; i < 60; ++i)
            {
                const float angle = i * 2.39996f;
                const float depth = std::fmod(animTime * (0.65f + audioPulse * 0.6f) + i * 0.017f, 1.0f);
                const float r = depth * depth * 260.0f;
                const float px = cx + std::cos(angle) * r, py = cy + std::sin(angle) * r;
                const float sz = 1.5f + depth * 5.0f;
                g.setColour(accent.interpolatedWith(juce::Colours::white, depth).withAlpha(depth));
                g.fillEllipse(px - sz * 0.5f, py - sz * 0.5f, sz, sz);
            }
        }
        else if (scene == 5)
        {
            // SCENE 5: Spinning Vinyl Turntable
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1c1917), b.getTopLeft(),
                                                   juce::Colour(0xff09090b), b.getBottomRight(), false));
            g.fillRect(b);
            const float cx = b.getCentreX(), cy = b.getCentreY() - 24.0f, r = 115.0f;
            g.setColour(juce::Colour(0xff0a0a0c)); g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
            g.setColour(juce::Colours::white.withAlpha(0.12f));
            for (float gr = 48.0f; gr < r - 4.0f; gr += 9.0f) g.drawEllipse(cx - gr, cy - gr, gr * 2.0f, gr * 2.0f, 1.0f);
            const float a = animTime * 2.6f;
            g.setColour(accent); g.fillEllipse(cx - 38.0f, cy - 38.0f, 76.0f, 76.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f));
            g.drawLine(cx, cy, cx + std::cos(a) * 34.0f, cy + std::sin(a) * 34.0f, 3.0f);
            g.setColour(juce::Colour(0xff09090b)); g.fillEllipse(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f);
        }
        else
        {
            // SCENE 6: Neon Studio Equalizer Bars + Terminal Rain
            g.fillAll(juce::Colour(0xff050911));
            const int bars = 14;
            const float bw = (b.getWidth() - 40.0f) / bars;
            for (int i = 0; i < bars; ++i)
            {
                const float h = (0.25f + 0.45f * std::abs(std::sin(animTime * 3.8f + i * 0.55f)) + audioPulse * 0.4f) * 230.0f;
                auto col = juce::Colour::fromHSV(std::fmod(i / 14.0f + animTime * 0.1f, 1.0f), 0.85f, 0.95f, 0.9f);
                g.setColour(col);
                g.fillRoundedRectangle(20.0f + i * bw, b.getCentreY() + 90.0f - h, bw - 5.0f, h, 4.0f);
            }
        }
    }

    void drawHeartIcon(juce::Graphics& g, float cx, float cy, float sz, juce::Colour col, bool filled)
    {
        juce::Path p;
        p.startNewSubPath(cx, cy + sz * 0.45f);
        p.cubicTo(cx - sz * 0.9f, cy - sz * 0.05f, cx - sz * 0.55f, cy - sz * 0.72f, cx, cy - sz * 0.22f);
        p.cubicTo(cx + sz * 0.55f, cy - sz * 0.72f, cx + sz * 0.9f, cy - sz * 0.05f, cx, cy + sz * 0.45f);
        p.closeSubPath();
        g.setColour(col);
        if (filled) g.fillPath(p); else g.strokePath(p, juce::PathStrokeType(2.2f));
    }

    void drawReelsActionRail(juce::Graphics& g, juce::Rectangle<float> b, int cardIdx, int scroll)
    {
        const float rx = b.getRight() - 28.0f;
        const float baseY = b.getBottom() - 235.0f;
        const bool liked = likedCards[cardIdx];

        // Heart + count
        drawHeartIcon(g, rx, baseY, 17.0f, liked ? juce::Colour(0xfff43f5e) : juce::Colours::white, liked);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(juce::String(121 + cardIdx * 7 + (liked ? 1 : 0)) + "K", static_cast<int>(rx - 22), static_cast<int>(baseY + 11), 44, 14, juce::Justification::centred);

        // Comment bubble
        g.drawEllipse(rx - 9.0f, baseY + 40.0f, 18.0f, 16.0f, 2.0f);
        g.drawText(juce::String(135 + scroll * 3), static_cast<int>(rx - 22), static_cast<int>(baseY + 59), 44, 14, juce::Justification::centred);

        // Repost / Share arrows
        g.drawRoundedRectangle(rx - 8.0f, baseY + 88.0f, 16.0f, 12.0f, 3.0f, 1.8f);
        g.drawText("12.5K", static_cast<int>(rx - 22), static_cast<int>(baseY + 104), 44, 14, juce::Justification::centred);

        // Share paper plane
        juce::Path plane;
        plane.startNewSubPath(rx - 9.0f, baseY + 134.0f);
        plane.lineTo(rx + 9.0f, baseY + 128.0f);
        plane.lineTo(rx + 1.0f, baseY + 144.0f);
        plane.closeSubPath();
        g.strokePath(plane, juce::PathStrokeType(1.9f));
        g.drawText("37.9K", static_cast<int>(rx - 22), static_cast<int>(baseY + 147), 44, 14, juce::Justification::centred);

        // Spinning Audio Thumbnail at bottom-right
        auto disc = juce::Rectangle<float>(rx - 14.0f, b.getBottom() - 42.0f, 28.0f, 28.0f);
        g.setColour(juce::Colour::fromHSV(cardIdx / 25.0f, 0.8f, 0.85f, 1.0f));
        g.fillRoundedRectangle(disc, 6.0f);
        g.setColour(juce::Colours::white); g.drawRoundedRectangle(disc, 6.0f, 1.6f);
        const float a = animTime * 3.0f;
        g.drawLine(disc.getCentreX(), disc.getCentreY(), disc.getCentreX() + std::cos(a) * 8.0f, disc.getCentreY() + std::sin(a) * 8.0f, 2.0f);
    }

    void drawCreatorOverlay(juce::Graphics& g, juce::Rectangle<float> b, int cardIdx)
    {
        static const char* handles[25] = {
            "tony_destructor", "johnpork_beats", "soundgoodizer_daily", "flstudio_gremlin", "808_mafia_intern",
            "mixbus_crimes", "trap_hihats_247", "ott_at_100pct", "bedroom_grammy", "type_beat_ceo",
            "clipping_is_warmth", "no_sleep_producers", "synth_wizard99", "sub_bass_cult", "vocal_chain_god",
            "lofi_potato_fm", "plugin_hoarder", "grossbeat_enjoyer", "mastering_myth", "delay_lama_fan",
            "midnight_bounce", "stem_dealer", "gain_stage_police", "pork_records", "final_final_v9"
        };
        static const char* tracks[25] = {
            "Red Hot Chili Peppers · Californication", "John Pork · Ringtone Trap Remix", "FL Studio · Soundgoodizer A",
            "Metro · 808 Sub Check", "Mixbus · +6dB Clipping", "Producer · 3 AM Loop", "TrapPhone · HalfTime",
            "Valhalla · Supermassive Cloud", "Waves · R-Pork Vocal", "iMaster · Stereo Wide"
        };
        static const char* captions[25] = {
            "nobody said anything about the oranges", "John Pork is calling... do you answer?",
            "POV: 4 Soundgoodizers on the master bus", "Me: one quick EQ tweak (4 hours later)",
            "When the 808 shakes the whole room", "Redlining = Headlining (certified)",
            "That hi-hat roll that saves the whole beat", "Scrolling reels while my loop plays 400x",
            "Is this muddy or just 'vintage warmth'?", "Exporting Final_Mix_v12_REAL.wav",
            "HalfTime turned a trash melody into a hit", "Supermassive at 100% wet = instant movie",
            "Just one more plugin and I'm famous", "My laptop fan sounds like a jet engine",
            "Client asked for 'more vibe'???", "Car test in a 2006 Honda Civic",
            "R-Vox on vocals is basically a cheat code", "Why does my beat slap at 3 AM?",
            "Muted the snare by accident -> fire", "Adding saturation until it screams",
            "Doomscrolling literally mixing my track", "Zero music theory, 100% vibes",
            "When the sidechain pump hits just right", "Who needs sleep at 140 BPM?",
            "100/100 MAX MIXED! Certified Soundgoodized!"
        };

        const float yBase = b.getBottom() - 88.0f;
        const auto accent = juce::Colour::fromHSV(cardIdx / 25.0f, 0.8f, 0.9f, 1.0f);

        // Avatar
        g.setColour(accent); g.fillEllipse(14.0f, yBase, 26.0f, 26.0f);
        g.setColour(juce::Colours::white); g.drawEllipse(14.0f, yBase, 26.0f, 26.0f, 1.2f);

        // Handle + Follow pill
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(handles[cardIdx], 46, static_cast<int>(yBase + 2), 118, 20, juce::Justification::left);

        auto fBox = juce::Rectangle<float>(166.0f, yBase + 2.0f, 58.0f, 20.0f);
        g.setColour(followedCards[cardIdx] ? juce::Colours::white.withAlpha(0.22f) : juce::Colour(0xff2563eb));
        g.fillRoundedRectangle(fBox, 6.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(followedCards[cardIdx] ? "Following" : "Follow", fBox.toNearestInt(), juce::Justification::centred);

        // Audio Track Line
        g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(10.5f));
        g.drawText("-> " + juce::String(tracks[cardIdx % 10]), 14, static_cast<int>(yBase + 28), static_cast<int>(b.getWidth() - 82), 15, juce::Justification::left);

        // Caption
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(captions[cardIdx], 14, static_cast<int>(yBase + 46), static_cast<int>(b.getWidth() - 82), 34, juce::Justification::topLeft, 2);
    }

    juce::AudioProcessorValueTreeState& apvts;
    std::function<float()> getAudioPeak;
    juce::TextButton loadPhotosBtn, resetBtn, modeBtn, prevBtn, nextBtn;
    std::vector<juce::Image> userPhotos;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::array<bool, 25> likedCards {};
    std::array<bool, 25> followedCards {};
    float animTime = 0.0f, audioPulse = 0.0f, slideOffset = 0.0f, dragStartY = 0.0f, heartPopAlpha = 0.0f;
    juce::Point<float> heartPopPos;
};
