#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

// ==============================================================================
// Custom iPhone Squircle App Icon for Googol (4-Color Vector "G")
// ==============================================================================
class GoogolIconButton : public juce::Button
{
public:
    GoogolIconButton() : juce::Button("Googol") {}

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        auto iconBox = area.removeFromTop(area.getWidth()).reduced(5.0f);
        if (down) iconBox = iconBox.reduced(2.0f);

        // Ambient shadow
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(iconBox.translated(0.0f, 4.0f), 15.0f);

        // Clean glossy white iOS squircle
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xffffffff), iconBox.getTopLeft(),
                                               juce::Colour(0xffe2e8f0), iconBox.getBottomRight(), false));
        g.fillRoundedRectangle(iconBox, 15.0f);
        if (hover)
        {
            g.setColour(juce::Colours::black.withAlpha(0.06f));
            g.fillRoundedRectangle(iconBox, 15.0f);
        }
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.drawRoundedRectangle(iconBox, 15.0f, 1.0f);

        // 4-Color Vector "G" Ring
        const float cx = iconBox.getCentreX(), cy = iconBox.getCentreY();
        const float r = iconBox.getWidth() * 0.27f;
        const float stroke = 5.4f;
        const float pi = juce::MathConstants<float>::pi;

        auto drawSeg = [&](float a0, float a1, juce::Colour col)
        {
            juce::Path p;
            p.addCentredArc(cx, cy, r, r, 0.0f, a0, a1, true);
            g.setColour(col);
            g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        };

        // Top Red, Left Yellow, Bottom Green, Right Blue + horizontal bar
        drawSeg(-0.85f, 0.72f, juce::Colour(0xffea4335));          // Red
        drawSeg(0.72f, 2.35f, juce::Colour(0xff4285f4));           // Blue right
        drawSeg(2.35f, 3.92f, juce::Colour(0xff34a853));           // Green bottom
        drawSeg(3.92f, pi * 2.0f - 0.85f, juce::Colour(0xfffbbc05)); // Yellow left

        // Blue horizontal crossbar of the "G"
        g.setColour(juce::Colour(0xff4285f4));
        g.fillRect(cx - 1.0f, cy - 2.6f, r + 2.6f, 5.2f);

        // App Label
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(getButtonText(), area.toNearestInt(), juce::Justification::centred);
    }
};

// ==============================================================================
// Googol Search App -> "No Internet" -> Playable Chrome Dinosaur Runner
// ==============================================================================
class GoogolDinoApp : public juce::Component
{
public:
    GoogolDinoApp(std::function<void()> onJumpSfx = nullptr,
                  std::function<void()> onScoreSfx = nullptr,
                  std::function<void()> onCrashSfx = nullptr)
        : playJumpSfx(std::move(onJumpSfx)),
          playScoreSfx(std::move(onScoreSfx)),
          playCrashSfx(std::move(onCrashSfx))
    {
        setWantsKeyboardFocus(true);

        searchBox.setTextToShowWhenEmpty("Search Googol or type a URL...", juce::Colour(0xff94a3b8));
        searchBox.setFont(juce::FontOptions(13.5f));
        searchBox.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff1e293b));
        searchBox.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff475569));
        searchBox.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff38bdf8));
        searchBox.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        searchBox.onReturnKey = [this] { triggerSearch(searchBox.getText()); };
        addAndMakeVisible(searchBox);

        searchBtn.setButtonText("Search");
        searchBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        searchBtn.onClick = [this] { triggerSearch(searchBox.getText()); };
        addAndMakeVisible(searchBtn);

        static const char* suggestions[4] = {
            "how to mix 808s",
            "free serum presets",
            "why is my beat quiet",
            "john pork real name"
        };
        for (int i = 0; i < 4; ++i)
        {
            chipBtns[i].setButtonText(suggestions[i]);
            chipBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff182032));
            chipBtns[i].setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcbd5e1));
            chipBtns[i].onClick = [this, q = juce::String(suggestions[i])]
            {
                searchBox.setText(q, false);
                triggerSearch(q);
            };
            addAndMakeVisible(chipBtns[i]);
        }

        backToSearchBtn.setButtonText("< Search");
        backToSearchBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        backToSearchBtn.onClick = [this]
        {
            mode = Mode::SearchHome;
            resetDino(false);
            updateVisibility();
            repaint();
        };
        addChildComponent(backToSearchBtn);

        jumpBtn.setButtonText("JUMP");
        jumpBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        jumpBtn.onClick = [this] { doJump(); };
        addChildComponent(jumpBtn);

        duckBtn.setButtonText("HOLD DUCK");
        duckBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        duckBtn.onStateChange = [this] { isDucking = duckBtn.isDown(); };
        addChildComponent(duckBtn);

        resetDino(false);
        updateVisibility();
    }

    void tick()
    {
        animFrame++;

        if (mode == Mode::Loading)
        {
            loadProgress += 0.09f;
            if (loadProgress >= 1.0f)
            {
                loadProgress = 1.0f;
                mode = Mode::OfflineDino;
                resetDino(false);
                updateVisibility();
                grabKeyboardFocus();
            }
            repaint();
            return;
        }

        if (mode != Mode::OfflineDino) return;

        if (dinoRunning && !dinoGameOver)
        {
            // Speed ramps up smoothly with score
            const float speed = std::min(12.5f, 5.2f + static_cast<float>(score) * 0.0045f);
            groundScroll = std::fmod(groundScroll + speed, 48.0f);
            cloudScroll = std::fmod(cloudScroll + 0.6f, 400.0f);

            // Jump & gravity physics
            if (dinoY > 0.0f || dinoVelY != 0.0f)
            {
                dinoY += dinoVelY;
                dinoVelY -= isDucking ? 1.85f : 0.92f; // Fast-drop when ducking in mid-air
                if (dinoY <= 0.0f)
                {
                    dinoY = 0.0f;
                    dinoVelY = 0.0f;
                }
            }

            // Spawn cacti & pterodactyls
            spawnCooldown -= speed;
            if (spawnCooldown <= 0.0f)
            {
                auto& rng = juce::Random::getSystemRandom();
                Obstacle ob;
                ob.x = static_cast<float>(getWidth()) + 16.0f;
                const bool spawnBird = (score >= 150) && (rng.nextInt(100) < 34);
                if (spawnBird)
                {
                    ob.isBird = true;
                    ob.w = 28.0f;
                    ob.h = 18.0f;
                    // Low (jump over) or Mid-High (duck under)
                    ob.yFromGround = (rng.nextInt(2) == 0) ? 14.0f : 32.0f;
                }
                else
                {
                    ob.isBird = false;
                    const int variant = rng.nextInt(3);
                    ob.w = (variant == 0) ? 16.0f : (variant == 1 ? 26.0f : 18.0f);
                    ob.h = (variant == 2) ? 38.0f : 28.0f;
                    ob.yFromGround = 0.0f;
                }
                obstacles.push_back(ob);
                spawnCooldown = 165.0f + rng.nextFloat() * 145.0f;
            }

            // Move obstacles & check AABB collision
            const float dinoX = 44.0f;
            const float dinoW = isDucking && dinoY <= 1.0f ? 32.0f : 22.0f;
            const float dinoH = isDucking && dinoY <= 1.0f ? 20.0f : 36.0f;
            const auto dinoBox = juce::Rectangle<float>(dinoX + 3.0f, dinoY + 2.0f, dinoW - 6.0f, dinoH - 4.0f);

            for (auto& ob : obstacles)
            {
                ob.x -= speed * (ob.isBird ? 1.12f : 1.0f);
                const auto obBox = juce::Rectangle<float>(ob.x + 2.0f, ob.yFromGround + 2.0f, ob.w - 4.0f, ob.h - 4.0f);
                if (dinoBox.intersects(obBox))
                {
                    dinoGameOver = true;
                    if (playCrashSfx) playCrashSfx();
                    break;
                }
            }

            obstacles.erase(std::remove_if(obstacles.begin(), obstacles.end(),
                                           [](const Obstacle& o) { return o.x < -50.0f; }),
                            obstacles.end());

            // Score counter
            scoreAccum += 0.34f;
            if (scoreAccum >= 1.0f)
            {
                const int prevHundred = score / 100;
                score += static_cast<int>(scoreAccum);
                scoreAccum -= std::floor(scoreAccum);
                if (score > highScore) highScore = score;
                if (score / 100 > prevHundred)
                {
                    milestoneFlash = 18;
                    if (playScoreSfx) playScoreSfx();
                }
            }
            if (milestoneFlash > 0) milestoneFlash--;
        }

        repaint();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (mode != Mode::OfflineDino) return false;
        if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::upKey || key.getTextCharacter() == 'w')
        {
            doJump();
            return true;
        }
        if (key == juce::KeyPress::downKey || key.getTextCharacter() == 's')
        {
            isDucking = true;
            return true;
        }
        return false;
    }

    bool keyStateChanged(bool) override
    {
        if (mode == Mode::OfflineDino && !duckBtn.isDown())
            isDucking = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::downKey) ||
                        juce::KeyPress::isKeyCurrentlyDown('s');
        return false;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (mode == Mode::OfflineDino && gameCanvas.contains(e.position))
        {
            grabKeyboardFocus();
            doJump();
        }
    }

    void resized() override
    {
        const int w = getWidth(), h = getHeight();

        // Search Home Layout
        searchBox.setBounds(20, 210, w - 108, 36);
        searchBtn.setBounds(w - 82, 210, 64, 36);
        for (int i = 0; i < 4; ++i)
            chipBtns[i].setBounds(28, 282 + i * 40, w - 56, 32);

        // Offline Dino Layout
        backToSearchBtn.setBounds(10, 10, 74, 24);
        gameCanvas = juce::Rectangle<float>(12.0f, 56.0f, static_cast<float>(w - 24), 235.0f);
        jumpBtn.setBounds(16, h - 56, (w - 42) / 2, 42);
        duckBtn.setBounds(26 + (w - 42) / 2, h - 56, (w - 42) / 2, 42);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        juce::Path clip; clip.addRoundedRectangle(b, 18.0f);
        g.saveState(); g.reduceClipRegion(clip);

        if (mode == Mode::SearchHome || mode == Mode::Loading)
            paintSearchHome(g, b);
        else
            paintOfflineDinoPage(g, b);

        g.restoreState();
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawRoundedRectangle(b, 18.0f, 1.0f);
    }

private:
    enum class Mode { SearchHome, Loading, OfflineDino };

    struct Obstacle
    {
        float x = 0.0f, w = 18.0f, h = 28.0f, yFromGround = 0.0f;
        bool isBird = false;
    };

    void triggerSearch(const juce::String& q)
    {
        lastQuery = q.trim().isEmpty() ? "best 808 vst" : q.trim();
        mode = Mode::Loading;
        loadProgress = 0.0f;
        updateVisibility();
        repaint();
    }

    void resetDino(bool autoStart)
    {
        dinoY = 0.0f; dinoVelY = 0.0f; isDucking = false;
        obstacles.clear();
        spawnCooldown = 140.0f;
        score = 0; scoreAccum = 0.0f; milestoneFlash = 0;
        dinoGameOver = false;
        dinoRunning = autoStart;
    }

    void doJump()
    {
        if (dinoGameOver)
        {
            resetDino(true);
            dinoVelY = 12.2f;
            if (playJumpSfx) playJumpSfx();
            return;
        }
        if (!dinoRunning)
        {
            dinoRunning = true;
            dinoVelY = 12.2f;
            if (playJumpSfx) playJumpSfx();
            return;
        }
        if (dinoY <= 1.0f)
        {
            dinoVelY = 12.2f;
            if (playJumpSfx) playJumpSfx();
        }
    }

    void updateVisibility()
    {
        const bool isHome = (mode == Mode::SearchHome || mode == Mode::Loading);
        const bool isDino = (mode == Mode::OfflineDino);

        searchBox.setVisible(isHome);
        searchBtn.setVisible(isHome);
        for (auto& c : chipBtns) c.setVisible(isHome);

        backToSearchBtn.setVisible(isDino);
        jumpBtn.setVisible(isDino);
        duckBtn.setVisible(isDino);
    }

    void paintSearchHome(juce::Graphics& g, juce::Rectangle<float> b)
    {
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff131722), b.getTopLeft(),
                                               juce::Colour(0xff0a0d14), b.getBottomRight(), false));
        g.fillRect(b);

        // Top browser bar
        g.setColour(juce::Colour(0xff1e2433));
        g.fillRect(b.withHeight(38.0f));
        g.setColour(juce::Colours::white.withAlpha(0.65f));
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText("googol.com", b.withHeight(38.0f).toNearestInt(), juce::Justification::centred);

        // Animated loading bar when searching
        if (mode == Mode::Loading)
        {
            g.setColour(juce::Colour(0xff38bdf8));
            g.fillRect(0.0f, 36.0f, b.getWidth() * loadProgress, 3.0f);
            g.setColour(juce::Colour(0xff94a3b8));
            g.setFont(juce::FontOptions(11.5f));
            g.drawText("Connecting to googol.com...", 16, 178, static_cast<int>(b.getWidth() - 32), 20, juce::Justification::centred);
        }

        // Multicolor "Googol" Logo
        const char* letters[6] = { "G", "o", "o", "g", "o", "l" };
        const juce::Colour cols[6] = {
            juce::Colour(0xff4285f4), juce::Colour(0xffea4335), juce::Colour(0xfffbbc05),
            juce::Colour(0xff4285f4), juce::Colour(0xff34a853), juce::Colour(0xffea4335)
        };
        g.setFont(juce::FontOptions(44.0f, juce::Font::bold));
        const float startX = b.getCentreX() - 94.0f;
        for (int i = 0; i < 6; ++i)
        {
            g.setColour(cols[i]);
            g.drawText(letters[i], static_cast<int>(startX + i * 31.0f), 115, 34, 52, juce::Justification::centred);
        }

        g.setColour(juce::Colours::white.withAlpha(0.45f));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("TRENDING PRODUCER SEARCHES", 20, 258, static_cast<int>(b.getWidth() - 40), 18, juce::Justification::centred);
    }

    void paintOfflineDinoPage(juce::Graphics& g, juce::Rectangle<float> b)
    {
        const bool nightMode = ((score / 500) % 2 == 1);
        const juce::Colour pageBg = nightMode ? juce::Colour(0xff14161d) : juce::Colour(0xfff1f5f9);
        const juce::Colour inkCol = nightMode ? juce::Colour(0xffe2e8f0) : juce::Colour(0xff334155);
        const juce::Colour subCol = nightMode ? juce::Colour(0xff94a3b8) : juce::Colour(0xff64748b);

        g.fillAll(pageBg);

        // Browser Address Bar showing failed query
        g.setColour(nightMode ? juce::Colour(0xff1e2433) : juce::Colour(0xffe2e8f0));
        g.fillRect(b.withHeight(44.0f));
        g.setColour(inkCol.withAlpha(0.75f));
        g.setFont(juce::FontOptions(11.0f));
        g.drawText("googol.com/search?q=" + lastQuery, 90, 12, static_cast<int>(b.getWidth() - 102), 20, juce::Justification::left);

        // --- Dino Game Canvas ---
        auto c = gameCanvas;
        g.setColour(nightMode ? juce::Colour(0xff0b0d13) : juce::Colours::white);
        g.fillRoundedRectangle(c, 12.0f);
        g.setColour(inkCol.withAlpha(0.22f));
        g.drawRoundedRectangle(c, 12.0f, 1.2f);

        juce::Path cClip; cClip.addRoundedRectangle(c, 12.0f);
        g.saveState(); g.reduceClipRegion(cClip);

        const float groundY = c.getBottom() - 34.0f;

        // Score + HI Counter
        const bool flashHide = (milestoneFlash > 0 && ((milestoneFlash / 3) % 2 == 0));
        if (!flashHide)
        {
            g.setColour(inkCol);
            g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::bold));
            const juce::String hiStr = "HI " + juce::String(highScore).paddedLeft('0', 5);
            const juce::String scStr = juce::String(score).paddedLeft('0', 5);
            g.drawText(hiStr + "   " + scStr, static_cast<int>(c.getX() + 12), static_cast<int>(c.getY() + 10),
                       static_cast<int>(c.getWidth() - 24), 18, juce::Justification::right);
        }

        // Moon / Stars in Night Mode
        if (nightMode)
        {
            g.setColour(juce::Colours::white.withAlpha(0.55f));
            g.fillEllipse(c.getX() + 55.0f, c.getY() + 28.0f, 14.0f, 14.0f);
            g.setColour(juce::Colour(0xff0b0d13));
            g.fillEllipse(c.getX() + 60.0f, c.getY() + 26.0f, 12.0f, 12.0f);
        }

        // Pixel Clouds
        g.setColour(subCol.withAlpha(0.32f));
        for (int i = 0; i < 3; ++i)
        {
            const float cx = c.getX() + std::fmod(i * 135.0f - cloudScroll + 400.0f, 400.0f) - 30.0f;
            const float cy = c.getY() + 44.0f + (i % 2) * 28.0f;
            g.fillRect(cx, cy, 34.0f, 8.0f);
            g.fillRect(cx + 8.0f, cy - 5.0f, 18.0f, 6.0f);
        }

        // Scrolling Desert Ground Line + Pebbles
        g.setColour(inkCol.withAlpha(0.65f));
        g.drawHorizontalLine(static_cast<int>(groundY), c.getX(), c.getRight());
        for (float gx = -48.0f; gx < c.getWidth() + 48.0f; gx += 48.0f)
        {
            const float px = c.getX() + gx - groundScroll;
            g.fillRect(px + 6.0f, groundY + 5.0f, 8.0f, 2.0f);
            g.fillRect(px + 26.0f, groundY + 11.0f, 5.0f, 2.0f);
            g.fillRect(px + 38.0f, groundY + 4.0f, 3.0f, 2.0f);
        }

        // Obstacles (Pixel Cacti & Flapping Pterodactyls)
        g.setColour(inkCol);
        for (const auto& ob : obstacles)
        {
            const float ox = c.getX() + ob.x;
            const float oy = groundY - ob.yFromGround - ob.h;
            if (ob.isBird)
            {
                const bool wingUp = ((animFrame / 6) % 2 == 0);
                g.fillRect(ox + 6.0f, oy + 6.0f, 16.0f, 6.0f);   // Body
                g.fillRect(ox, oy + 4.0f, 8.0f, 4.0f);           // Beak
                if (wingUp) g.fillRect(ox + 10.0f, oy - 4.0f, 7.0f, 10.0f);
                else        g.fillRect(ox + 10.0f, oy + 12.0f, 7.0f, 8.0f);
            }
            else
            {
                // Pixel Cactus
                const float trunkX = ox + ob.w * 0.5f - 3.5f;
                g.fillRect(trunkX, oy, 7.0f, ob.h);
                g.fillRect(ox + 1.0f, oy + ob.h * 0.30f, 5.0f, 10.0f);
                g.fillRect(ox + 1.0f, oy + ob.h * 0.52f, trunkX - ox, 4.0f);
                g.fillRect(ox + ob.w - 6.0f, oy + ob.h * 0.22f, 5.0f, 11.0f);
                g.fillRect(trunkX + 6.0f, oy + ob.h * 0.45f, ob.w * 0.5f - 4.0f, 4.0f);
            }
        }

        // Pixel T-Rex Dinosaur Sprite
        drawPixelDino(g, c.getX() + 44.0f, groundY - dinoY, inkCol, nightMode ? juce::Colour(0xff0b0d13) : juce::Colours::white);

        // Prompt / Game Over Banner inside Canvas
        if (!dinoRunning)
        {
            g.setColour(subCol);
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawText("TAP OR PRESS SPACE TO JUMP", c.withTrimmedTop(66.0f).withHeight(24.0f).toNearestInt(), juce::Justification::centred);
        }
        else if (dinoGameOver)
        {
            g.setColour(inkCol);
            g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 16.0f, juce::Font::bold));
            g.drawText("G A M E   O V E R", c.withTrimmedTop(64.0f).withHeight(24.0f).toNearestInt(), juce::Justification::centred);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText("Tap or Space to Restart", c.withTrimmedTop(92.0f).withHeight(20.0f).toNearestInt(), juce::Justification::centred);
        }

        g.restoreState();

        // Classic Chrome "No internet" Offline Text Below Canvas
        const int ty = static_cast<int>(c.getBottom()) + 16;
        g.setColour(inkCol);
        g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
        g.drawText("No internet", 20, ty, static_cast<int>(b.getWidth() - 40), 26, juce::Justification::left);

        g.setColour(subCol);
        g.setFont(juce::FontOptions(11.5f));
        g.drawMultiLineText("Try:\n  • Checking your TrapPhone Airplane Mode\n  • Finishing the beat instead of Googling\n  • Jumping over the cacti above",
                            20, ty + 34, static_cast<int>(b.getWidth() - 40), juce::Justification::left);

        g.setColour(subCol.withAlpha(0.75f));
        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold));
        g.drawText("ERR_INTERNET_DISCONNECTED", 20, ty + 114, static_cast<int>(b.getWidth() - 40), 18, juce::Justification::left);
    }

    void drawPixelDino(juce::Graphics& g, float x, float feetY, juce::Colour col, juce::Colour eyeBg)
    {
        g.setColour(col);
        const bool duckPose = isDucking && dinoY <= 1.0f;
        const bool legToggle = dinoRunning && !dinoGameOver && ((animFrame / 4) % 2 == 0);

        if (duckPose)
        {
            // Low crouching T-Rex
            g.fillRect(x, feetY - 18.0f, 22.0f, 12.0f);       // Body
            g.fillRect(x + 20.0f, feetY - 21.0f, 14.0f, 10.0f); // Extended head
            g.fillRect(x - 6.0f, feetY - 16.0f, 6.0f, 5.0f);  // Tail
            g.setColour(eyeBg); g.fillRect(x + 25.0f, feetY - 19.0f, 3.0f, 3.0f);
            g.setColour(col);
            g.fillRect(x + (legToggle ? 4.0f : 12.0f), feetY - 6.0f, 5.0f, 6.0f);
            return;
        }

        // Standing / Jumping T-Rex
        g.fillRect(x + 10.0f, feetY - 36.0f, 14.0f, 12.0f);   // Head
        g.fillRect(x + 16.0f, feetY - 26.0f, 9.0f, 3.0f);     // Jaw
        g.fillRect(x + 4.0f, feetY - 24.0f, 14.0f, 14.0f);    // Torso
        g.fillRect(x - 3.0f, feetY - 20.0f, 7.0f, 7.0f);      // Tail
        g.fillRect(x + 18.0f, feetY - 18.0f, 4.0f, 3.0f);     // Tiny arm

        // Eye
        g.setColour(eyeBg);
        g.fillRect(x + 14.0f, feetY - 33.0f, dinoGameOver ? 4.0f : 3.0f, dinoGameOver ? 4.0f : 3.0f);
        if (dinoGameOver) { g.setColour(col); g.fillRect(x + 15.0f, feetY - 32.0f, 2.0f, 2.0f); }

        // Running Legs
        g.setColour(col);
        if (dinoY > 1.0f || !dinoRunning || dinoGameOver)
        {
            g.fillRect(x + 5.0f, feetY - 10.0f, 4.0f, 10.0f);
            g.fillRect(x + 12.0f, feetY - 10.0f, 4.0f, 10.0f);
        }
        else if (legToggle)
        {
            g.fillRect(x + 5.0f, feetY - 10.0f, 4.0f, 10.0f);
            g.fillRect(x + 12.0f, feetY - 10.0f, 4.0f, 5.0f);
        }
        else
        {
            g.fillRect(x + 5.0f, feetY - 10.0f, 4.0f, 5.0f);
            g.fillRect(x + 12.0f, feetY - 10.0f, 4.0f, 10.0f);
        }
    }

    std::function<void()> playJumpSfx, playScoreSfx, playCrashSfx;
    Mode mode = Mode::SearchHome;
    juce::String lastQuery = "best 808 vst";

    juce::TextEditor searchBox;
    juce::TextButton searchBtn, backToSearchBtn, jumpBtn, duckBtn;
    std::array<juce::TextButton, 4> chipBtns;
    juce::Rectangle<float> gameCanvas;

    float loadProgress = 0.0f;
    float dinoY = 0.0f, dinoVelY = 0.0f, groundScroll = 0.0f, cloudScroll = 0.0f, spawnCooldown = 140.0f, scoreAccum = 0.0f;
    int score = 0, highScore = 0, animFrame = 0, milestoneFlash = 0;
    bool dinoRunning = false, dinoGameOver = false, isDucking = false;
    std::vector<Obstacle> obstacles;
};
