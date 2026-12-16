#pragma once
#include "OS14Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <functional>

// ==============================================================================
// 1. CarPlay ("The Car Test" — Widescreen Speaker Simulator)
// ==============================================================================
class CarPlayApp : public juce::Component
{
public:
    explicit CarPlayApp(OS14State& s) : st(s)
    {
        const char* names[6] = { "Studio Monitors", "2006 Civic (Trunk Sub)", "Club Bathroom", "Gas Station", "AirPods Pro", "Phone on Bed" };
        for (int i = 0; i < 6; ++i)
        {
            btns[i].setButtonText(names[i]);
            btns[i].onClick = [this, i] { st.speakerSim.store(i); repaint(); };
            addAndMakeVisible(btns[i]);
        }
    }

    void tick() { roadPhase += 0.08f; repaint(); }

    void resized() override
    {
        const int cols = (getWidth() > 500) ? 3 : 2;
        const int bw = (getWidth() - 28 - (cols - 1) * 8) / cols;
        const int y0 = getHeight() - (cols == 3 ? 104 : 150);
        for (int i = 0; i < 6; ++i)
            btns[i].setBounds(14 + (i % cols) * (bw + 8), y0 + (i / cols) * 44, bw, 36);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0f172a), b.getTopLeft(), juce::Colour(0xff020617), b.getBottomRight(), false));
        g.fillRoundedRectangle(b, 18.0f);

        // Night highway dashboard preview
        auto road = b.withTrimmedTop(34.0f).withHeight(b.getHeight() * 0.42f).reduced(14.0f, 4.0f);
        g.setColour(juce::Colour(0xff090d16)); g.fillRoundedRectangle(road, 14.0f);
        const float hy = road.getY() + road.getHeight() * 0.32f, cx = road.getCentreX();
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.35f));
        g.drawLine(cx - 12.0f, hy, road.getX() + 18.0f, road.getBottom(), 2.0f);
        g.drawLine(cx + 12.0f, hy, road.getRight() - 18.0f, road.getBottom(), 2.0f);
        for (int i = 0; i < 5; ++i)
        {
            const float t = std::fmod(roadPhase * 0.25f + i * 0.2f, 1.0f);
            const float y = hy + t * t * (road.getBottom() - hy);
            g.setColour(juce::Colour(0xfffacc15).withAlpha(t));
            g.fillRect(cx - 2.0f, y, 4.0f, 4.0f + t * 14.0f);
        }

        const int cur = st.speakerSim.load();
        for (int i = 0; i < 6; ++i)
            btns[i].setColour(juce::TextButton::buttonColourId, i == cur ? juce::Colour(0xff2563eb) : juce::Colour(0xff1e293b));

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("CARPLAY  —  THE CAR TEST", 14, 8, getWidth() - 28, 22, juce::Justification::centred);
    }

private:
    OS14State& st;
    juce::TextButton btns[6];
    float roadPhase = 0.0f;
};

// ==============================================================================
// 2. Maps (3D Spatial & Doppler Panner)
// ==============================================================================
class MapsApp : public juce::Component
{
public:
    explicit MapsApp(OS14State& s) : st(s)
    {
        enableBtn.setButtonText("Maps 3D: OFF");
        enableBtn.onClick = [this] { st.mapsOn.store(!st.mapsOn.load()); sync(); };
        addAndMakeVisible(enableBtn);

        driveByBtn.setButtonText("Drive-By Doppler: OFF");
        driveByBtn.onClick = [this] { st.mapsDriveBy.store(!st.mapsDriveBy.load()); if (st.mapsDriveBy.load()) st.mapsOn.store(true); sync(); };
        addAndMakeVisible(driveByBtn);
        sync();
    }

    void sync()
    {
        enableBtn.setButtonText(st.mapsOn.load() ? "Maps 3D: ON" : "Maps 3D: OFF");
        enableBtn.setColour(juce::TextButton::buttonColourId, st.mapsOn.load() ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));
        driveByBtn.setButtonText(st.mapsDriveBy.load() ? "Drive-By: ON" : "Drive-By: OFF");
        driveByBtn.setColour(juce::TextButton::buttonColourId, st.mapsDriveBy.load() ? juce::Colour(0xff2563eb) : juce::Colour(0xff1e293b));
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override { updatePos(e.position); }
    void mouseDrag(const juce::MouseEvent& e) override { updatePos(e.position); }

    void resized() override
    {
        enableBtn.setBounds(14, getHeight() - 84, getWidth() - 28, 34);
        driveByBtn.setBounds(14, getHeight() - 44, getWidth() - 28, 34);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0b1320)); g.fillRoundedRectangle(b, 18.0f);
        auto map = mapArea();
        g.setColour(juce::Colour(0xff172554)); g.fillRoundedRectangle(map, 14.0f);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        for (int i = 1; i < 4; ++i)
        {
            g.drawHorizontalLine(static_cast<int>(map.getY() + map.getHeight() * i / 4.0f), map.getX(), map.getRight());
            g.drawVerticalLine(static_cast<int>(map.getX() + map.getWidth() * i / 4.0f), map.getY(), map.getBottom());
        }
        // Listener blue dot
        g.setColour(juce::Colour(0xff38bdf8));
        g.fillEllipse(map.getCentreX() - 8.0f, map.getCentreY() - 8.0f, 16.0f, 16.0f);
        // Audio car dot
        const float cx = map.getCentreX() + st.mapsX.load() * (map.getWidth() * 0.44f);
        const float cy = map.getCentreY() - st.mapsY.load() * (map.getHeight() * 0.44f);
        g.setColour(juce::Colour(0xfff97316));
        g.fillEllipse(cx - 10.0f, cy - 10.0f, 20.0f, 20.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("MAPS — 3D SPATIAL PANNER", 14, 10, getWidth() - 28, 22, juce::Justification::centred);
    }

private:
    juce::Rectangle<float> mapArea() const { return juce::Rectangle<float>(14.0f, 40.0f, getWidth() - 28.0f, getHeight() - 134.0f); }
    void updatePos(juce::Point<float> p)
    {
        auto m = mapArea();
        if (!m.contains(p)) return;
        st.mapsOn.store(true);
        st.mapsX.store(juce::jlimit(-1.0f, 1.0f, (p.x - m.getCentreX()) / (m.getWidth() * 0.44f)));
        st.mapsY.store(juce::jlimit(-1.0f, 1.0f, (m.getCentreY() - p.y) / (m.getHeight() * 0.44f)));
        sync();
    }
    OS14State& st;
    juce::TextButton enableBtn, driveByBtn;
};

// ==============================================================================
// 3. Weather (Rain / Blizzard / Heatwave / Thunderstorm Texture Engine)
// ==============================================================================
class WeatherApp : public juce::Component
{
public:
    explicit WeatherApp(OS14State& s) : st(s)
    {
        const char* names[5] = { "Clear (Off)", "Rain (Lo-Fi)", "Blizzard (Air)", "Heatwave (Sat)", "Storm (Dark)" };
        for (int i = 0; i < 5; ++i)
        {
            btns[i].setButtonText(names[i]);
            btns[i].onClick = [this, i] { st.weatherMode.store(i); repaint(); };
            addAndMakeVisible(btns[i]);
        }
        mixSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        mixSlider.setRange(0.0, 1.0, 0.01); mixSlider.setValue(0.55);
        mixSlider.onValueChange = [this] { st.weatherMix.store(static_cast<float>(mixSlider.getValue())); };
        addAndMakeVisible(mixSlider);
    }

    void resized() override
    {
        for (int i = 0; i < 5; ++i) btns[i].setBounds(18, 120 + i * 44, getWidth() - 36, 36);
        mixSlider.setBounds(18, getHeight() - 56, getWidth() - 36, 30);
    }

    void paint(juce::Graphics& g) override
    {
        const int m = st.weatherMode.load();
        const juce::Colour topCols[5] = { juce::Colour(0xff0284c7), juce::Colour(0xff1e293b), juce::Colour(0xff0891b2), juce::Colour(0xffea580c), juce::Colour(0xff1e1b4b) };
        g.setGradientFill(juce::ColourGradient(topCols[m], 0.0f, 0.0f, juce::Colour(0xff090b12), 0.0f, static_cast<float>(getHeight()), false));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 18.0f);
        for (int i = 0; i < 5; ++i)
            btns[i].setColour(juce::TextButton::buttonColourId, i == m ? juce::Colour(0xff38bdf8) : juce::Colour(0x880f172a));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(28.0f, juce::Font::bold));
        const char* temps[5] = { "72 F", "54 F", "18 F", "104 F", "48 F" };
        g.drawText(temps[m], 14, 24, getWidth() - 28, 36, juce::Justification::centred);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("WEATHER VIBE ENGINE", 14, 68, getWidth() - 28, 20, juce::Justification::centred);

        // Live Weather Particles (Rain / Blizzard / Storm)
        if (m == 1 || m == 4) // Rain / Thunderstorm streaks
        {
            g.setColour(juce::Colour(0xffbae6fd).withAlpha(0.45f));
            for (int i = 0; i < 18; ++i)
            {
                const float rx = std::fmod(i * 37.0f + animPhase * 12.0f, static_cast<float>(getWidth()));
                const float ry = std::fmod(i * 53.0f + animPhase * 85.0f, static_cast<float>(getHeight()));
                g.drawLine(rx, ry, rx - 3.0f, ry + 14.0f, 1.4f);
            }
            if (m == 4 && std::fmod(animPhase, 4.0f) < 0.14f)
            {
                g.setColour(juce::Colours::white.withAlpha(0.24f));
                g.fillAll();
            }
        }
        else if (m == 2) // Blizzard snowflakes
        {
            g.setColour(juce::Colours::white.withAlpha(0.65f));
            for (int i = 0; i < 20; ++i)
            {
                const float sx = std::fmod(i * 41.0f + std::sin(animPhase + i) * 18.0f + 400.0f, static_cast<float>(getWidth()));
                const float sy = std::fmod(i * 47.0f + animPhase * 32.0f, static_cast<float>(getHeight()));
                g.fillEllipse(sx, sy, 3.8f, 3.8f);
            }
        }
    }

    void tick()
    {
        if (st.weatherMode.load() > 0) { animPhase += 0.08f; repaint(); }
    }

private:
    OS14State& st;
    juce::TextButton btns[5];
    juce::Slider mixSlider;
    float animPhase = 0.0f;
};

// ==============================================================================
// 4. Camera ("Live Concert Phone Mic")
// ==============================================================================
class CameraApp : public juce::Component
{
public:
    explicit CameraApp(OS14State& s) : st(s)
    {
        powerBtn.onClick = [this] { st.camOn.store(!st.camOn.load()); sync(); };
        zoomBtn.onClick  = [this] { st.camZoom.store((st.camZoom.load() + 1) % 3); st.camOn.store(true); sync(); };
        cineBtn.onClick  = [this] { st.camCinematic.store(!st.camCinematic.load()); st.camOn.store(true); sync(); };
        flashBtn.setButtonText("FLASH PUNCH");
        flashBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xfffacc15));
        flashBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
        flashBtn.onClick = [this] { st.camOn.store(true); st.camFlashEnv.store(1.0f); sync(); };
        for (auto* b : { &powerBtn, &zoomBtn, &cineBtn, &flashBtn }) addAndMakeVisible(*b);
        sync();
    }

    void sync()
    {
        const char* zNames[3] = { "0.5x Ultra-Wide", "1x Normal", "5x Close Mono" };
        powerBtn.setButtonText(st.camOn.load() ? "Concert Mic: ON" : "Concert Mic: OFF");
        powerBtn.setColour(juce::TextButton::buttonColourId, st.camOn.load() ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));
        zoomBtn.setButtonText(zNames[juce::jlimit(0, 2, st.camZoom.load())]);
        cineBtn.setButtonText(st.camCinematic.load() ? "Cinematic Blur: ON" : "Cinematic Blur: OFF");
        repaint();
    }

    void resized() override
    {
        powerBtn.setBounds(18, 120, getWidth() - 36, 40);
        zoomBtn.setBounds(18, 174, getWidth() - 36, 40);
        cineBtn.setBounds(18, 228, getWidth() - 36, 40);
        flashBtn.setBounds(18, 290, getWidth() - 36, 46);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.fillAll(juce::Colour(0xff050608));
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawRoundedRectangle(b.reduced(8.0f), 14.0f, 1.5f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("CAMERA — CONCERT PHONE MIC", 14, 18, getWidth() - 28, 24, juce::Justification::centred);
    }

private:
    OS14State& st;
    juce::TextButton powerBtn, zoomBtn, cineBtn, flashBtn;
};

// ==============================================================================
// 5. iMessage (Emoji-to-FX Studio Group Chat)
// ==============================================================================
class IMessageApp : public juce::Component
{
public:
    explicit IMessageApp(std::function<juce::String(const juce::String&)> macroCb) : runMacro(std::move(macroCb))
    {
        const char* labels[6] = { "FIRE (DeepFry+OTT)", "ICE (Freeze Space)", "GHOST (EchoGram)", "CHOP (GrossPork)", "CAR (Civic 06)", "CLEAN (Reset)" };
        const char* cmds[6]   = { "destroy 808", "wide", "ghost", "chop", "car", "clean" };
        for (int i = 0; i < 6; ++i)
        {
            btns[i].setButtonText(labels[i]);
            btns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
            btns[i].onClick = [this, cmd = juce::String(cmds[i]), lbl = juce::String(labels[i])]
            {
                lastSent = "You: " + lbl;
                if (runMacro) lastReply = "Engineer: " + runMacro(cmd);
                repaint();
            };
            addAndMakeVisible(btns[i]);
        }
    }

    void resized() override
    {
        const int hw = (getWidth() - 34) / 2;
        for (int i = 0; i < 6; ++i)
            btns[i].setBounds(14 + (i % 2) * (hw + 6), getHeight() - 140 + (i / 2) * 42, hw, 34);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("STUDIO GROUP CHAT", 14, 10, getWidth() - 28, 22, juce::Justification::centred);

        auto drawBubble = [&](float y, const juce::String& txt, bool right, juce::Colour col)
        {
            auto r = juce::Rectangle<float>(right ? 54.0f : 14.0f, y, getWidth() - 68.0f, 44.0f);
            g.setColour(col); g.fillRoundedRectangle(r, 14.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(11.5f));
            g.drawFittedText(txt, r.reduced(10.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 2);
        };
        drawBubble(54.0f, "A&R: Send an emoji to flip the mix!", false, juce::Colour(0xff1e293b));
        drawBubble(110.0f, lastSent, true, juce::Colour(0xff2563eb));
        drawBubble(166.0f, lastReply, false, juce::Colour(0xff1e293b));
    }

private:
    std::function<juce::String(const juce::String&)> runMacro;
    juce::TextButton btns[6];
    juce::String lastSent = "You: Tap a button below...", lastReply = "Engineer: Waiting on your move.";
};

// ==============================================================================
// 6. App Store (Preset & Chain Marketplace)
// ==============================================================================
class AppStoreApp : public juce::Component
{
public:
    explicit AppStoreApp(std::function<void(int)> loadPresetCb) : loadPreset(std::move(loadPresetCb))
    {
        const char* titles[5] = { "John Pork Vocal Chain", "Max Doomscroll Master", "HalfTime Cloud 9", "R-Pork Studio Lead", "Retro-20 VHS Tape" };
        for (int i = 0; i < 5; ++i)
        {
            getBtns[i].setButtonText("GET");
            getBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
            getBtns[i].onClick = [this, i] { if (loadPreset) loadPreset(i + 1); status = "Installed Chain #" + juce::String(i + 1) + "!"; repaint(); };
            addAndMakeVisible(getBtns[i]);
            names[i] = titles[i];
        }
    }

    void resized() override
    {
        for (int i = 0; i < 5; ++i) getBtns[i].setBounds(getWidth() - 78, 56 + i * 74, 62, 28);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("TRAPPHONE APP STORE", 14, 12, getWidth() - 28, 22, juce::Justification::centred);
        const char* revs[5] = { "5.0* - Landlord raised my rent", "4.9* - Instant Billboard bounce", "5.0* - Pure dark trap sauce", "4.8* - Crisp upfront vocals", "5.0* - Dusty 1994 cassette" };
        for (int i = 0; i < 5; ++i)
        {
            auto card = juce::Rectangle<float>(12.0f, 44.0f + i * 74.0f, getWidth() - 24.0f, 62.0f);
            OS14Glass::fillGlassPanel(g, card, 12.0f, juce::Colour(0xff141c2c), 0.80f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText(names[i], 22, static_cast<int>(card.getY() + 10), getWidth() - 110, 18, juce::Justification::left);
            g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(10.5f));
            g.drawText(revs[i], 22, static_cast<int>(card.getY() + 32), getWidth() - 110, 16, juce::Justification::left);
        }
        g.setColour(juce::Colour(0xff4ade80)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(status, 14, getHeight() - 36, getWidth() - 28, 20, juce::Justification::centred);
    }

private:
    std::function<void(int)> loadPreset;
    juce::TextButton getBtns[5];
    juce::String names[5], status;
};

// ==============================================================================
// 7. StandBy Mode (Widescreen Studio Desk LUFS / Peak / Clock Monitor)
// ==============================================================================
class StandByApp : public juce::Component
{
public:
    explicit StandByApp(std::function<std::pair<float, float>()> peakCb) : getPeaks(std::move(peakCb)) {}
    void tick() { repaint(); }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.fillAll(juce::Colours::black);
        auto [pL, pR] = getPeaks ? getPeaks() : std::make_pair(0.0f, 0.0f);
        const float peakDb = juce::Decibels::gainToDecibels(std::max(0.0001f, std::max(pL, pR)));

        g.setColour(juce::Colour(0xffef4444));
        g.setFont(juce::FontOptions(getWidth() > 500 ? 78.0f : 52.0f, juce::Font::bold));
        g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), b.removeFromTop(b.getHeight() * 0.45f).toNearestInt(), juce::Justification::centred);

        g.setColour(juce::Colour(0xff38bdf8));
        g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
        g.drawText("PEAK: " + juce::String(peakDb, 1) + " dBFS", b.removeFromTop(42.0f).toNearestInt(), juce::Justification::centred);

        auto meter = b.reduced(36.0f, 18.0f).withHeight(22.0f);
        g.setColour(juce::Colour(0xff1e293b)); g.fillRoundedRectangle(meter, 8.0f);
        g.setColour(peakDb > -1.0f ? juce::Colour(0xffef4444) : juce::Colour(0xff22c55e));
        g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * juce::jlimit(0.0f, 1.0f, std::max(pL, pR))), 8.0f);
    }

private:
    std::function<std::pair<float, float>()> getPeaks;
};

// ==============================================================================
// 8. Calculator (Studio BPM-to-ms & 808 Hz-to-Note)
// ==============================================================================
class CalculatorApp : public juce::Component
{
public:
    CalculatorApp()
    {
        bpmSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        bpmSlider.setRange(60.0, 200.0, 1.0); bpmSlider.setValue(140.0);
        bpmSlider.onValueChange = [this] { repaint(); };
        addAndMakeVisible(bpmSlider);

        noteSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        noteSlider.setRange(24.0, 60.0, 1.0); noteSlider.setValue(36.0);
        noteSlider.onValueChange = [this] { repaint(); };
        addAndMakeVisible(noteSlider);
    }

    void resized() override
    {
        bpmSlider.setBounds(18, 66, getWidth() - 36, 28);
        noteSlider.setBounds(18, 250, getWidth() - 36, 28);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        const double bpm = bpmSlider.getValue();
        const double qMs = 60000.0 / bpm;
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("STUDIO CALCULATOR", 14, 12, getWidth() - 28, 22, juce::Justification::centred);
        g.setColour(juce::Colour(0xfff97316)); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("BPM: " + juce::String(static_cast<int>(bpm)), 18, 44, 200, 18, juce::Justification::left);

        g.setColour(juce::Colours::white.withAlpha(0.9f)); g.setFont(juce::FontOptions(12.5f));
        g.drawText("1/4 Note: " + juce::String(qMs, 1) + " ms", 18, 106, 260, 20, juce::Justification::left);
        g.drawText("1/8 Note: " + juce::String(qMs * 0.5, 1) + " ms", 18, 130, 260, 20, juce::Justification::left);
        g.drawText("1/8 Dotted: " + juce::String(qMs * 0.75, 1) + " ms", 18, 154, 260, 20, juce::Justification::left);
        g.drawText("1/16 Triplet: " + juce::String(qMs / 6.0, 1) + " ms", 18, 178, 260, 20, juce::Justification::left);

        const int midi = static_cast<int>(noteSlider.getValue());
        const double hz = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
        static const char* nNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("808 TUNER: " + juce::String(nNames[midi % 12]) + juce::String(midi / 12 - 1) + "  =  " + juce::String(hz, 2) + " Hz",
                   18, 224, getWidth() - 36, 20, juce::Justification::left);
    }

private:
    juce::Slider bpmSlider, noteSlider;
};

// ==============================================================================
// 9. Clock (10-Min Beat Challenge Timer + Synced Radar Drop Alarm)
// ==============================================================================
class ClockApp : public juce::Component
{
public:
    explicit ClockApp(OS14State& s) : st(s)
    {
        startBtn.setButtonText("Start / Pause 10m Challenge");
        startBtn.onClick = [this] { running = !running; repaint(); };
        resetBtn.setButtonText("Reset Timer");
        resetBtn.onClick = [this] { running = false; secsLeft = 600.0f; repaint(); };
        alarmBtn.setButtonText("Radar Drop Alarm: OFF");
        alarmBtn.onClick = [this]
        {
            const bool n = !st.radarAlarmOn.load();
            st.radarAlarmOn.store(n);
            alarmBtn.setButtonText(n ? "Radar Drop Alarm: ON" : "Radar Drop Alarm: OFF");
            alarmBtn.setColour(juce::TextButton::buttonColourId, n ? juce::Colour(0xffdc2626) : juce::Colour(0xff1e293b));
        };
        for (auto* b : { &startBtn, &resetBtn, &alarmBtn }) addAndMakeVisible(*b);
    }

    void tick() { if (running && secsLeft > 0.0f) { secsLeft = std::max(0.0f, secsLeft - 1.0f / 30.0f); repaint(); } }

    void resized() override
    {
        startBtn.setBounds(20, 190, getWidth() - 40, 40);
        resetBtn.setBounds(20, 240, getWidth() - 40, 36);
        alarmBtn.setBounds(20, 296, getWidth() - 40, 42);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("BEAT CHALLENGE CLOCK", 14, 14, getWidth() - 28, 22, juce::Justification::centred);
        const int m = static_cast<int>(secsLeft) / 60, s = static_cast<int>(secsLeft) % 60;
        g.setFont(juce::FontOptions(56.0f, juce::Font::bold));
        g.setColour(secsLeft < 60.0f ? juce::Colour(0xffef4444) : juce::Colour(0xfff97316));
        g.drawText(juce::String::formatted("%02d:%02d", m, s), 14, 80, getWidth() - 28, 70, juce::Justification::centred);
    }

private:
    OS14State& st;
    juce::TextButton startBtn, resetBtn, alarmBtn;
    bool running = false;
    float secsLeft = 600.0f;
};

// ==============================================================================
// 10. Notes (Saved Inside FL Studio Project)
// ==============================================================================
class NotesApp : public juce::Component
{
public:
    explicit NotesApp(OS14State& s) : st(s)
    {
        editor.setMultiLine(true); editor.setReturnKeyStartsNewLine(true);
        editor.setText(st.projectNotes, false);
        editor.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff141824));
        editor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        editor.onTextChange = [this] { st.projectNotes = editor.getText(); };
        addAndMakeVisible(editor);
    }
    void syncFromState() { editor.setText(st.projectNotes, false); }
    void resized() override { editor.setBounds(14, 44, getWidth() - 28, getHeight() - 58); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        g.setColour(juce::Colour(0xfffacc15)); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("PROJECT NOTES (AUTO-SAVED)", 14, 12, getWidth() - 28, 22, juce::Justification::centred);
    }

private:
    OS14State& st;
    juce::TextEditor editor;
};

// ==============================================================================
// 11. Screen Time (Mixing vs. Brainrot Analytics)
// ==============================================================================
class ScreenTimeApp : public juce::Component
{
public:
    explicit ScreenTimeApp(OS14State& s) : st(s) {}
    void tick() { repaint(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        const float mix = static_cast<float>(st.mixingTicks.load()) / 30.0f;
        const float rot = static_cast<float>(st.brainrotTicks.load()) / 30.0f;
        const float tot = std::max(1.0f, mix + rot);
        const int prodPct = static_cast<int>(std::round((mix / tot) * 100.0f));

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("SCREEN TIME ANALYTICS", 14, 14, getWidth() - 28, 22, juce::Justification::centred);

        g.setFont(juce::FontOptions(44.0f, juce::Font::bold));
        g.setColour(prodPct >= 50 ? juce::Colour(0xff22c55e) : juce::Colour(0xffef4444));
        g.drawText(juce::String(prodPct) + "%", 14, 64, getWidth() - 28, 54, juce::Justification::centred);

        g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(prodPct >= 50 ? "Actually Mixing (Respect)" : "Certified Brainrot Session", 14, 122, getWidth() - 28, 20, juce::Justification::centred);

        auto bar = juce::Rectangle<float>(20.0f, 180.0f, getWidth() - 40.0f, 26.0f);
        g.setColour(juce::Colour(0xffef4444)); g.fillRoundedRectangle(bar, 8.0f);
        g.setColour(juce::Colour(0xff22c55e)); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (mix / tot)), 8.0f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.5f));
        g.drawText("Mixing Apps: " + juce::String(static_cast<int>(mix)) + "s", 20, 226, 240, 20, juce::Justification::left);
        g.drawText("Reels / Games: " + juce::String(static_cast<int>(rot)) + "s", 20, 254, 240, 20, juce::Justification::left);
    }

private:
    OS14State& st;
};
