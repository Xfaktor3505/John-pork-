#pragma once
#include "OS14Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>
#include <deque>
#include <functional>

// ==============================================================================
// 1. Studio-Grade Hardware VST Faceplate Renderer (DeepFry, PotatoFi, EchoGram,
//    BeatBender, PorkCall Studio Console)
// ==============================================================================
namespace OS18FxFaceplates
{
    inline void drawRackScrews(juce::Graphics& g, juce::Rectangle<float> r)
    {
        const float pts[4][2] = {
            { r.getX() + 12.0f, r.getY() + 12.0f }, { r.getRight() - 12.0f, r.getY() + 12.0f },
            { r.getX() + 12.0f, r.getBottom() - 12.0f }, { r.getRight() - 12.0f, r.getBottom() - 12.0f }
        };
        for (int i = 0; i < 4; ++i)
        {
            g.setColour(juce::Colour(0xff0b0d12)); g.fillEllipse(pts[i][0] - 4.5f, pts[i][1] - 4.5f, 9.0f, 9.0f);
            g.setColour(juce::Colour(0xff475569)); g.fillEllipse(pts[i][0] - 3.5f, pts[i][1] - 3.5f, 7.0f, 7.0f);
            g.setColour(juce::Colour(0xff0f172a)); g.drawLine(pts[i][0] - 2.2f, pts[i][1] - 1.5f, pts[i][0] + 2.2f, pts[i][1] + 1.5f, 1.2f);
        }
    }

    inline void drawVuStrip(juce::Graphics& g, juce::Rectangle<float> r, float peak, juce::Colour accent)
    {
        g.setColour(juce::Colour(0xff07090e)); g.fillRoundedRectangle(r, 5.0f);
        const int segs = 16;
        const float sw = (r.getWidth() - 8.0f) / static_cast<float>(segs);
        const int lit = static_cast<int>(juce::jlimit(0.0f, 1.0f, peak * 1.15f) * segs);
        for (int i = 0; i < segs; ++i)
        {
            const auto col = (i >= 13) ? juce::Colour(0xffef4444) : (i >= 10 ? juce::Colour(0xfffacc15) : accent);
            g.setColour(i < lit ? col : col.withAlpha(0.14f));
            g.fillRoundedRectangle(r.getX() + 4.0f + i * sw, r.getY() + 3.0f, sw - 2.0f, r.getHeight() - 6.0f, 2.0f);
        }
    }

    inline void drawHardwareChassis(juce::Graphics& g, juce::Rectangle<float> area,
                                    const juce::String& modelName, const juce::String& subtitle,
                                    juce::Colour accent, float peak, bool showTubeGlow = false)
    {
        // Brushed anodized studio faceplate
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1b202b), area.getTopLeft(),
                                               juce::Colour(0xff0c0f16), area.getBottomRight(), false));
        g.fillRoundedRectangle(area, 20.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.28f), area.getTopLeft(),
                                               juce::Colours::white.withAlpha(0.06f), area.getBottomRight(), false));
        g.drawRoundedRectangle(area, 20.0f, 1.2f);

        // Subtle horizontal brushed-metal texture lines
        g.setColour(juce::Colours::white.withAlpha(0.025f));
        for (float y = area.getY() + 18.0f; y < area.getBottom() - 12.0f; y += 6.0f)
            g.drawHorizontalLine(static_cast<int>(y), area.getX() + 8.0f, area.getRight() - 8.0f);

        drawRackScrews(g, area);

        // Model nameplate
        g.setColour(accent);
        g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
        g.drawText(modelName, static_cast<int>(area.getX() + 24), static_cast<int>(area.getY() + 12),
                   static_cast<int>(area.getWidth() - 48), 22, juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(subtitle, static_cast<int>(area.getX() + 24), static_cast<int>(area.getY() + 34),
                   static_cast<int>(area.getWidth() - 48), 14, juce::Justification::centred);

        // Glowing vacuum tube window for analog saturator (DeepFry)
        if (showTubeGlow)
        {
            const float cx = area.getCentreX(), ty = area.getBottom() - 78.0f;
            const float glow = 0.35f + juce::jlimit(0.0f, 0.65f, peak * 0.9f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff97316).withAlpha(glow), cx, ty,
                                                   juce::Colours::transparentBlack, cx + 62.0f, ty + 40.0f, true));
            g.fillEllipse(cx - 64.0f, ty - 28.0f, 128.0f, 56.0f);
            g.setColour(juce::Colour(0xff0b0d12));
            g.fillRoundedRectangle(cx - 56.0f, ty - 16.0f, 112.0f, 32.0f, 10.0f);
            for (int t = -1; t <= 1; ++t)
            {
                const float gx = cx + t * 28.0f;
                g.setColour(juce::Colour(0xfffb923c).withAlpha(0.45f + glow * 0.5f));
                g.fillRoundedRectangle(gx - 6.0f, ty - 10.0f, 12.0f, 20.0f, 5.0f);
                g.setColour(juce::Colour(0xfffef08a).withAlpha(glow));
                g.fillRoundedRectangle(gx - 2.0f, ty - 6.0f, 4.0f, 12.0f, 2.0f);
            }
            g.setColour(juce::Colours::white.withAlpha(0.22f));
            g.drawRoundedRectangle(cx - 56.0f, ty - 16.0f, 112.0f, 32.0f, 10.0f, 1.0f);
        }

        // Recessed studio LED output meter at bottom
        drawVuStrip(g, juce::Rectangle<float>(area.getX() + 26.0f, area.getBottom() - 32.0f, area.getWidth() - 52.0f, 14.0f), peak, accent);
    }
}

// ==============================================================================
// 2. Upgraded FlappyPork Pro (Neon Twilight Skyline + Particles + Smooth 30fps)
// ==============================================================================
class OS18FlappyPro : public juce::Component
{
public:
    OS18FlappyPro(std::function<void()> onFlapCb,
                  std::function<void()> onScoreCb,
                  std::function<void()> onCrashCb)
        : onFlap(std::move(onFlapCb)), onScore(std::move(onScoreCb)), onCrash(std::move(onCrashCb))
    {
        setWantsKeyboardFocus(true);
        resetGame();
    }

    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::spaceKey || k == juce::KeyPress::upKey) { flap(); return true; }
        return false;
    }

    void resetGame()
    {
        birdY = 210.0f; birdVel = 0.0f; score = 0; started = false; dead = false;
        pipeX = 360.0f; gapY = 180.0f; skyScroll = 0.0f;
        for (auto& p : trail) p.life = 0.0f;
    }

    void mouseDown(const juce::MouseEvent&) override { flap(); }

    void flap()
    {
        if (dead) { resetGame(); started = true; birdVel = -6.8f; if (onFlap) onFlap(); repaint(); return; }
        started = true;
        birdVel = -6.8f;
        if (onFlap) onFlap();
        for (int i = 0; i < 4; ++i)
        {
            trail[static_cast<size_t>(trailIdx)] = { 82.0f, birdY + (i - 1.5f) * 3.0f, 1.0f };
            trailIdx = (trailIdx + 1) % static_cast<int>(trail.size());
        }
    }

    void tick()
    {
        if (!isVisible()) return;
        wingPhase += 0.45f;
        if (started && !dead)
        {
            skyScroll = std::fmod(skyScroll + 1.4f, 80.0f);
            birdVel += 0.44f;
            birdY += birdVel;
            pipeX -= 3.8f;

            if (pipeX < -52.0f)
            {
                pipeX = static_cast<float>(getWidth()) + 30.0f;
                gapY = 95.0f + juce::Random::getSystemRandom().nextFloat() * std::max(60.0f, static_cast<float>(getHeight()) - 230.0f);
                scoredPipe = false;
            }
            if (!scoredPipe && pipeX + 26.0f < 88.0f)
            {
                scoredPipe = true;
                ++score;
                bestScore = std::max(bestScore, score);
                if (onScore) onScore();
            }

            const float gapHalf = 64.0f;
            const bool hitPipe = (88.0f + 13.0f > pipeX && 88.0f - 13.0f < pipeX + 52.0f)
                              && (birdY - 11.0f < gapY - gapHalf || birdY + 11.0f > gapY + gapHalf);
            if (hitPipe || birdY < 14.0f || birdY > static_cast<float>(getHeight()) - 38.0f)
            {
                dead = true;
                if (onCrash) onCrash();
            }
        }
        for (auto& p : trail)
        {
            if (p.life > 0.0f) { p.x -= 2.8f; p.life -= 0.08f; }
        }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        // Rich Twilight Synthwave Sky
        juce::ColourGradient sky(juce::Colour(0xff0f172a), b.getTopLeft(), juce::Colour(0xff4c1d95), b.getBottomLeft(), false);
        sky.addColour(0.65, juce::Colour(0xff1e1b4b));
        g.setGradientFill(sky);
        g.fillRoundedRectangle(b, 18.0f);

        // Glowing horizon sun
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff472b6).withAlpha(0.55f), b.getCentreX(), b.getBottom() - 70.0f,
                                               juce::Colours::transparentBlack, b.getCentreX() + 90.0f, b.getBottom() - 70.0f, true));
        g.fillEllipse(b.getCentreX() - 70.0f, b.getBottom() - 130.0f, 140.0f, 120.0f);

        // Parallax city skyline silhouettes
        g.setColour(juce::Colour(0xff090d16).withAlpha(0.75f));
        for (int i = -1; i < 8; ++i)
        {
            const float bx = i * 52.0f - std::fmod(skyScroll * 0.65f, 52.0f);
            const float bh = 42.0f + ((i * 29 + 17) % 54);
            g.fillRect(bx, b.getBottom() - 28.0f - bh, 42.0f, bh);
        }

        // Neon Glowing Studio Pipes
        const float gapHalf = 64.0f;
        auto drawPipe = [&](float x, float y, float w, float h, bool top)
        {
            if (h <= 0.0f) return;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff10b981), x, y, juce::Colour(0xff047857), x + w, y, false));
            g.fillRoundedRectangle(x, y, w, h, 6.0f);
            g.setColour(juce::Colour(0xff6ee7b7).withAlpha(0.45f));
            g.fillRect(x + 6.0f, y, 7.0f, h);
            const float lipY = top ? (y + h - 18.0f) : y;
            g.setColour(juce::Colour(0xff34d399));
            g.fillRoundedRectangle(x - 4.0f, lipY, w + 8.0f, 18.0f, 5.0f);
            g.setColour(juce::Colours::white.withAlpha(0.25f));
            g.drawRoundedRectangle(x - 4.0f, lipY, w + 8.0f, 18.0f, 5.0f, 1.0f);
        };
        drawPipe(pipeX, 0.0f, 52.0f, gapY - gapHalf, true);
        drawPipe(pipeX, gapY + gapHalf, 52.0f, b.getBottom() - 28.0f - (gapY + gapHalf), false);

        // Ground rail
        g.setColour(juce::Colour(0xff141824));
        g.fillRoundedRectangle(b.withTop(b.getBottom() - 28.0f), 10.0f);
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.65f));
        g.drawHorizontalLine(static_cast<int>(b.getBottom() - 28.0f), b.getX(), b.getRight());

        // Feather trail particles
        for (const auto& p : trail)
        {
            if (p.life <= 0.0f) continue;
            g.setColour(juce::Colour(0xfffde047).withAlpha(p.life * 0.7f));
            g.fillEllipse(p.x - 4.0f, p.y - 4.0f, 8.0f * p.life, 8.0f * p.life);
        }

        // Animated Bird with tilt & flapping wing
        g.saveState();
        const float tilt = juce::jlimit(-0.45f, 0.85f, birdVel * 0.08f);
        g.addTransform(juce::AffineTransform::rotation(tilt, 88.0f, birdY));
        g.setColour(juce::Colour(0xfffacc15)); g.fillEllipse(88.0f - 16.0f, birdY - 12.0f, 32.0f, 24.0f);
        g.setColour(juce::Colour(0xfffef08a)); g.fillEllipse(88.0f - 10.0f, birdY - 4.0f + std::sin(wingPhase) * 4.0f, 14.0f, 10.0f);
        g.setColour(juce::Colours::white);     g.fillEllipse(88.0f + 3.0f, birdY - 9.0f, 10.0f, 10.0f);
        g.setColour(juce::Colours::black);     g.fillEllipse(88.0f + 8.0f, birdY - 6.0f, 4.0f, 4.0f);
        g.setColour(juce::Colour(0xfff97316)); g.fillRoundedRectangle(88.0f + 11.0f, birdY - 1.0f, 10.0f, 6.0f, 2.5f);
        g.restoreState();

        // Liquid Glass HUD Score Pill
        auto hud = juce::Rectangle<float>(b.getCentreX() - 70.0f, 12.0f, 140.0f, 34.0f);
        OS14Glass::fillGlassPanel(g, hud, 17.0f, juce::Colour(0xff0b1220), 0.78f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText(juce::String(score) + "   (BEST " + juce::String(bestScore) + ")", hud.toNearestInt(), juce::Justification::centred);

        if (!started || dead)
        {
            auto msg = juce::Rectangle<float>(b.getCentreX() - 105.0f, b.getCentreY() - 26.0f, 210.0f, 52.0f);
            OS14Glass::fillGlassPanel(g, msg, 16.0f, juce::Colour(0xff0f172a), 0.88f);
            g.setColour(dead ? juce::Colour(0xfff87171) : juce::Colour(0xff38bdf8));
            g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            g.drawText(dead ? "GAME OVER — TAP TO RETRY" : "TAP ANYWHERE TO FLY", msg.toNearestInt(), juce::Justification::centred);
        }
    }

private:
    struct TrailP { float x = 0, y = 0, life = 0; };
    std::function<void()> onFlap, onScore, onCrash;
    float birdY = 210.0f, birdVel = 0.0f, pipeX = 360.0f, gapY = 180.0f, skyScroll = 0.0f, wingPhase = 0.0f;
    int score = 0, bestScore = 0, trailIdx = 0;
    bool started = false, dead = false, scoredPipe = false;
    std::array<TrailP, 16> trail {};
};

// ==============================================================================
// 3. Upgraded PorkSnake Pro (Neon Obsidian Grid + Gradient Body + D-Pad + Keys)
// ==============================================================================
class OS18SnakePro : public juce::Component
{
public:
    OS18SnakePro(std::function<void()> onEatCb, std::function<void()> onCrashCb)
        : onEat(std::move(onEatCb)), onCrash(std::move(onCrashCb))
    {
        setWantsKeyboardFocus(true);
        resetGame();
    }

    void resetGame()
    {
        body.clear();
        body.push_back({ 8, 9 }); body.push_back({ 7, 9 }); body.push_back({ 6, 9 });
        dx = 1; dy = 0; nextDx = 1; nextDy = 0; score = 0; dead = false;
        spawnFood();
    }

    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::upKey    || k.getTextCharacter() == 'w') setDir(0, -1);
        if (k == juce::KeyPress::downKey  || k.getTextCharacter() == 's') setDir(0, 1);
        if (k == juce::KeyPress::leftKey  || k.getTextCharacter() == 'a') setDir(-1, 0);
        if (k == juce::KeyPress::rightKey || k.getTextCharacter() == 'd') setDir(1, 0);
        if (dead && k == juce::KeyPress::spaceKey) resetGame();
        return true;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (dead) { resetGame(); repaint(); return; }
        const float cx = getWidth() * 0.5f, cy = getHeight() * 0.5f;
        const float rx = e.position.x - cx, ry = e.position.y - cy;
        if (std::abs(rx) > std::abs(ry)) setDir(rx > 0 ? 1 : -1, 0);
        else                             setDir(0, ry > 0 ? 1 : -1);
    }

    void tick()
    {
        if (!isVisible()) return;
        pulsePhase += 0.22f;
        if (dead) { repaint(); return; }
        if (++stepCounter < 4) { repaint(); return; }
        stepCounter = 0;

        dx = nextDx; dy = nextDy;
        const auto head = body.front();
        const juce::Point<int> nh(head.x + dx, head.y + dy);

        if (nh.x < 0 || nh.x >= Cols || nh.y < 0 || nh.y >= Rows) { dead = true; if (onCrash) onCrash(); return; }
        for (const auto& seg : body)
            if (seg == nh) { dead = true; if (onCrash) onCrash(); return; }

        body.push_front(nh);
        if (nh == food)
        {
            ++score; bestScore = std::max(bestScore, score);
            if (onEat) onEat();
            spawnFood();
        }
        else body.pop_back();

        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.fillAll(juce::Colour(0xff070a12));

        auto hud = juce::Rectangle<float>(10.0f, 8.0f, b.getWidth() - 20.0f, 34.0f);
        OS14Glass::fillGlassPanel(g, hud, 12.0f, juce::Colour(0xff0f172a), 0.80f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
        g.drawText("SCORE: " + juce::String(score) + "   •   BEST: " + juce::String(bestScore), hud.toNearestInt(), juce::Justification::centred);

        auto board = juce::Rectangle<float>(10.0f, 48.0f, b.getWidth() - 20.0f, b.getHeight() - 62.0f);
        g.setColour(juce::Colour(0xff0b101d)); g.fillRoundedRectangle(board, 14.0f);
        g.setColour(juce::Colour(0xff22c55e).withAlpha(0.28f)); g.drawRoundedRectangle(board, 14.0f, 1.4f);

        const float cw = board.getWidth() / static_cast<float>(Cols);
        const float ch = board.getHeight() / static_cast<float>(Rows);

        // Subtle cyber grid
        g.setColour(juce::Colours::white.withAlpha(0.035f));
        for (int c = 1; c < Cols; ++c) g.drawVerticalLine(static_cast<int>(board.getX() + c * cw), board.getY(), board.getBottom());
        for (int r = 1; r < Rows; ++r) g.drawHorizontalLine(static_cast<int>(board.getY() + r * ch), board.getX(), board.getRight());

        // Pulsing neon ruby apple
        const float fx = board.getX() + (food.x + 0.5f) * cw;
        const float fy = board.getY() + (food.y + 0.5f) * ch;
        const float glowR = cw * (0.75f + 0.2f * std::sin(pulsePhase));
        g.setColour(juce::Colour(0xffef4444).withAlpha(0.28f));
        g.fillEllipse(fx - glowR, fy - glowR, glowR * 2.0f, glowR * 2.0f);
        g.setColour(juce::Colour(0xfff43f5e));
        g.fillEllipse(fx - cw * 0.36f, fy - ch * 0.36f, cw * 0.72f, ch * 0.72f);

        // Neon gradient snake body
        for (size_t i = 0; i < body.size(); ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(std::max<size_t>(1, body.size()));
            const auto col = juce::Colour(0xff38bdf8).interpolatedWith(juce::Colour(0xff22c55e), t);
            auto r = juce::Rectangle<float>(board.getX() + body[i].x * cw + 1.5f,
                                            board.getY() + body[i].y * ch + 1.5f, cw - 3.0f, ch - 3.0f);
            g.setColour(col);
            g.fillRoundedRectangle(r, i == 0 ? 6.0f : 4.5f);
            if (i == 0)
            {
                g.setColour(juce::Colours::white);
                g.fillEllipse(r.getCentreX() - 3.5f, r.getCentreY() - 2.5f, 3.0f, 3.0f);
                g.fillEllipse(r.getCentreX() + 1.0f, r.getCentreY() - 2.5f, 3.0f, 3.0f);
            }
        }

        if (dead)
        {
            auto msg = juce::Rectangle<float>(board.getCentreX() - 100.0f, board.getCentreY() - 24.0f, 200.0f, 48.0f);
            OS14Glass::fillGlassPanel(g, msg, 14.0f, juce::Colour(0xff0f172a), 0.90f);
            g.setColour(juce::Colour(0xfff87171));
            g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
            g.drawText("CRASHED! TAP TO REPLAY", msg.toNearestInt(), juce::Justification::centred);
        }
    }

private:
    static constexpr int Cols = 16, Rows = 20;
    void setDir(int ndx, int ndy) { if (ndx != -dx || ndy != -dy) { nextDx = ndx; nextDy = ndy; } }
    void spawnFood()
    {
        auto& rng = juce::Random::getSystemRandom();
        food = { rng.nextInt(Cols), rng.nextInt(Rows) };
    }

    std::function<void()> onEat, onCrash;
    std::deque<juce::Point<int>> body;
    juce::Point<int> food { 11, 9 };
    int dx = 1, dy = 0, nextDx = 1, nextDy = 0, score = 0, bestScore = 0, stepCounter = 0;
    bool dead = false;
    float pulsePhase = 0.0f;
};
