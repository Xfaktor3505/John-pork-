#pragma once
#include "OS15Engine.h"
#include "OS14Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>
#include <functional>

// ==============================================================================
// 1. Voice Memos App (2/4/8-Bar Looper, Scrub, Reverse, Half-Speed, Phone Mic)
// ==============================================================================
class VoiceMemosApp : public juce::Component
{
public:
    VoiceMemosApp(OS15VoiceMemosDSP& d, std::function<double()> bpmCb)
        : dsp(d), getBpm(std::move(bpmCb))
    {
        recBtn.setButtonText("REC");
        recBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626));
        recBtn.onClick = [this]
        {
            if (dsp.recording.load()) dsp.stopAll();
            else dsp.startRecord(getBpm ? getBpm() : 140.0);
            sync();
        };

        playBtn.setButtonText("PLAY / STOP");
        playBtn.onClick = [this] { dsp.togglePlay(); sync(); };

        barsBtn.onClick = [this]
        {
            const int b = dsp.barMode.load();
            dsp.barMode.store(b == 2 ? 4 : (b == 4 ? 8 : 2));
            sync();
        };

        revBtn.onClick  = [this] { dsp.reverseOn.store(!dsp.reverseOn.load()); sync(); };
        halfBtn.onClick = [this] { dsp.halfSpeedOn.store(!dsp.halfSpeedOn.load()); sync(); };
        micBtn.onClick  = [this] { dsp.phoneMicOn.store(!dsp.phoneMicOn.load()); sync(); };

        scrubSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        scrubSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        scrubSlider.setRange(0.0, 1.0, 0.005);
        scrubSlider.onValueChange = [this] { dsp.scrubOverride.store(static_cast<float>(scrubSlider.getValue())); };

        for (auto* c : std::initializer_list<juce::Component*>{ &recBtn, &playBtn, &barsBtn, &revBtn, &halfBtn, &micBtn, &scrubSlider })
            addAndMakeVisible(*c);
        sync();
    }

    void tick() { repaint(); }

    void sync()
    {
        recBtn.setButtonText(dsp.recording.load() ? "STOP REC" : "REC LOOP");
        playBtn.setButtonText(dsp.playing.load() ? "STOP LOOP" : "PLAY LOOP");
        playBtn.setColour(juce::TextButton::buttonColourId, dsp.playing.load() ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));
        barsBtn.setButtonText("Length: " + juce::String(dsp.barMode.load()) + " Bars");
        revBtn.setButtonText(dsp.reverseOn.load() ? "Reverse: ON" : "Reverse: OFF");
        revBtn.setColour(juce::TextButton::buttonColourId, dsp.reverseOn.load() ? juce::Colour(0xff7c3aed) : juce::Colour(0xff1e293b));
        halfBtn.setButtonText(dsp.halfSpeedOn.load() ? "Half-Speed: ON" : "Half-Speed: OFF");
        halfBtn.setColour(juce::TextButton::buttonColourId, dsp.halfSpeedOn.load() ? juce::Colour(0xff0284c7) : juce::Colour(0xff1e293b));
        micBtn.setButtonText(dsp.phoneMicOn.load() ? "Phone Mic: ON" : "Phone Mic: OFF");
        micBtn.setColour(juce::TextButton::buttonColourId, dsp.phoneMicOn.load() ? juce::Colour(0xfff97316) : juce::Colour(0xff1e293b));
        repaint();
    }

    void resized() override
    {
        const int p = 14, hw = (getWidth() - p * 2 - 8) / 2;
        scrubSlider.setBounds(p, 212, getWidth() - p * 2, 24);
        recBtn.setBounds(p, 250, hw, 44);        playBtn.setBounds(p + hw + 8, 250, hw, 44);
        barsBtn.setBounds(p, 306, getWidth() - p * 2, 34);
        revBtn.setBounds(p, 348, hw, 36);        halfBtn.setBounds(p + hw + 8, 348, hw, 36);
        micBtn.setBounds(p, 392, getWidth() - p * 2, 36);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("VOICE MEMOS — RESAMPLER", 14, 10, getWidth() - 28, 22, juce::Justification::centred);

        auto waveBox = juce::Rectangle<float>(14.0f, 44.0f, getWidth() - 28.0f, 158.0f);
        g.setColour(juce::Colour(0xff141824)); g.fillRoundedRectangle(waveBox, 14.0f);

        std::array<float, 48> preview {};
        dsp.copyPreviewWave(preview.data(), 48);
        const float bw = (waveBox.getWidth() - 16.0f) / 48.0f;
        for (int i = 0; i < 48; ++i)
        {
            const float bh = preview[static_cast<size_t>(i)] * 124.0f;
            g.setColour(dsp.recording.load() ? juce::Colour(0xffef4444) : juce::Colour(0xff38bdf8));
            g.fillRoundedRectangle(waveBox.getX() + 8.0f + i * bw, waveBox.getCentreY() - bh * 0.5f, bw - 2.0f, bh, 2.0f);
        }

        if (dsp.playing.load())
        {
            const float px = waveBox.getX() + 8.0f + dsp.playheadNorm.load() * (waveBox.getWidth() - 16.0f);
            g.setColour(juce::Colours::white);
            g.drawVerticalLine(static_cast<int>(px), waveBox.getY() + 8.0f, waveBox.getBottom() - 8.0f);
        }
    }

private:
    OS15VoiceMemosDSP& dsp;
    std::function<double()> getBpm;
    juce::TextButton recBtn, playBtn, barsBtn, revBtn, halfBtn, micBtn;
    juce::Slider scrubSlider;
};

// ==============================================================================
// 2. Find My (Resonance & Mud Hunter -> Auto-Notch in TrapQ4)
// ==============================================================================
class FindMyApp : public juce::Component
{
public:
    FindMyApp(std::function<OS15AudioAnalyzer::AnalysisResult()> scanCb,
              std::function<void(float)> notchCb)
        : runScan(std::move(scanCb)), applyNotch(std::move(notchCb))
    {
        pingBtn.setButtonText("PLAY SOUND (HUNT RESONANCE)");
        pingBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff16a34a));
        pingBtn.onClick = [this]
        {
            if (runScan) lastRes = runScan();
            hasScan = true;
            repaint();
        };

        eraseBtn.setButtonText("ERASE DEVICE (AUTO-NOTCH IN TRAPQ4)");
        eraseBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626));
        eraseBtn.onClick = [this]
        {
            if (hasScan && applyNotch)
            {
                applyNotch(lastRes.resonantHz);
                statusText = "Carved -8 dB Notch at " + juce::String(static_cast<int>(lastRes.resonantHz)) + " Hz!";
                repaint();
            }
        };

        addAndMakeVisible(pingBtn);
        addAndMakeVisible(eraseBtn);
    }

    void tick() { radarAngle += 0.09f; repaint(); }

    void resized() override
    {
        pingBtn.setBounds(16, getHeight() - 102, getWidth() - 32, 40);
        eraseBtn.setBounds(16, getHeight() - 52, getWidth() - 32, 40);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff071318));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("FIND MY — RESONANCE HUNTER", 14, 12, getWidth() - 28, 22, juce::Justification::centred);

        const float cx = getWidth() * 0.5f, cy = 175.0f;
        for (int i = 1; i <= 3; ++i)
        {
            const float r = i * 36.0f;
            g.setColour(juce::Colour(0xff22c55e).withAlpha(0.28f));
            g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 1.5f);
        }
        g.setColour(juce::Colour(0xff4ade80));
        g.drawLine(cx, cy, cx + std::cos(radarAngle) * 108.0f, cy + std::sin(radarAngle) * 108.0f, 2.5f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
        g.drawText(hasScan ? (juce::String(static_cast<int>(lastRes.resonantHz)) + " Hz Peak Found") : "Tap Hunt while audio plays",
                   14, 300, getWidth() - 28, 28, juce::Justification::centred);
        g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(12.0f));
        g.drawText(statusText, 14, 334, getWidth() - 28, 22, juce::Justification::centred);
    }

private:
    std::function<OS15AudioAnalyzer::AnalysisResult()> runScan;
    std::function<void(float)> applyNotch;
    OS15AudioAnalyzer::AnalysisResult lastRes;
    bool hasScan = false;
    float radarAngle = 0.0f;
    juce::String statusText = "Finds harsh ringing frequencies & auto-notches TrapQ4.";
    juce::TextButton pingBtn, eraseBtn;
};

// ==============================================================================
// 3. Porkzam (Instant Key, Scale & BPM Detector)
// ==============================================================================
class PorkzamApp : public juce::Component
{
public:
    explicit PorkzamApp(std::function<OS15AudioAnalyzer::AnalysisResult()> scanCb)
        : runScan(std::move(scanCb))
    {
        listenBtn.setButtonText("TAP TO PORKZAM");
        listenBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff0284c7));
        listenBtn.onClick = [this]
        {
            if (runScan) lastRes = runScan();
            scanned = true;
            pulse = 1.0f;
            repaint();
        };
        addAndMakeVisible(listenBtn);
    }

    void tick() { pulse *= 0.92f; repaint(); }
    void resized() override { listenBtn.setBounds(getWidth() / 2 - 90, getHeight() - 78, 180, 44); }

    void paint(juce::Graphics& g) override
    {
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0369a1), 0.0f, 0.0f, juce::Colour(0xff090d16), 0.0f, static_cast<float>(getHeight()), false));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 18.0f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        g.drawText("PORKZAM — KEY & BPM", 14, 14, getWidth() - 28, 22, juce::Justification::centred);

        const float cx = getWidth() * 0.5f, cy = 190.0f, r = 64.0f + pulse * 24.0f;
        g.setColour(juce::Colours::white.withAlpha(0.18f + pulse * 0.35f));
        g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(38.0f, juce::Font::bold));
        g.drawText("S", static_cast<int>(cx - 40), static_cast<int>(cy - 30), 80, 60, juce::Justification::centred);

        g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        g.drawText(scanned ? (lastRes.detectedKey + "  •  " + juce::String(lastRes.detectedBpm) + " BPM") : "Listening Ready",
                   14, 300, getWidth() - 28, 34, juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(12.0f));
        g.drawText(scanned ? ("Detected Source: " + lastRes.sourceType) : "Play your loop or sample in FL Studio",
                   14, 340, getWidth() - 28, 22, juce::Justification::centred);
    }

private:
    std::function<OS15AudioAnalyzer::AnalysisResult()> runScan;
    OS15AudioAnalyzer::AnalysisResult lastRes;
    bool scanned = false;
    float pulse = 0.0f;
    juce::TextButton listenBtn;
};

// ==============================================================================
// 4. Face ID "Audio ID" Auto-Mix App
// ==============================================================================
class FaceIdAutoMixApp : public juce::Component
{
public:
    FaceIdAutoMixApp(std::function<OS15AudioAnalyzer::AnalysisResult()> scanCb,
                     std::function<juce::String(const juce::String&)> autoMixCb)
        : runScan(std::move(scanCb)), applyAutoMix(std::move(autoMixCb))
    {
        scanBtn.setButtonText("SCAN AUDIO ID & AUTO-MIX");
        scanBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff22c55e));
        scanBtn.onClick = [this]
        {
            if (runScan)
            {
                auto r = runScan();
                detectedSrc = r.sourceType;
                if (applyAutoMix) appliedMsg = applyAutoMix(r.sourceType);
                scanAnim = 1.0f;
                repaint();
            }
        };
        addAndMakeVisible(scanBtn);
    }

    void tick() { scanAnim *= 0.93f; repaint(); }
    void resized() override { scanBtn.setBounds(24, getHeight() - 78, getWidth() - 48, 44); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff06090f));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("AUDIO ID — AUTO-MIX", 14, 14, getWidth() - 28, 22, juce::Justification::centred);

        const float cx = getWidth() * 0.5f, cy = 175.0f, sz = 110.0f + scanAnim * 14.0f;
        g.setColour(juce::Colour(0xff22c55e));
        g.drawRoundedRectangle(cx - sz * 0.5f, cy - sz * 0.5f, sz, sz, 24.0f, 3.5f);
        g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
        g.drawText("ID", static_cast<int>(cx - 40), static_cast<int>(cy - 20), 80, 40, juce::Justification::centred);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
        g.drawText("Detected: " + detectedSrc, 14, 275, getWidth() - 28, 28, juce::Justification::centred);
        g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(appliedMsg, 20, 315, getWidth() - 40, 56, juce::Justification::centred, 3);
    }

private:
    std::function<OS15AudioAnalyzer::AnalysisResult()> runScan;
    std::function<juce::String(const juce::String&)> applyAutoMix;
    juce::String detectedSrc = "Waiting...", appliedMsg = "Play audio in FL Studio and tap Scan to auto-dial TrapQ4, R-Pork, OverPork & iMaster.";
    float scanAnim = 0.0f;
    juce::TextButton scanBtn;
};

// ==============================================================================
// 5. AirDrop Inter-Plugin App (Beam Presets + Sidechain Duck Across Tracks)
// ==============================================================================
class AirDropApp : public juce::Component
{
public:
    AirDropApp(OS15AirDropHub& h, int myId, std::atomic<int>& duckSrcRef, std::atomic<float>& duckAmtRef,
               std::function<juce::String()> exportXmlCb)
        : hub(h), instanceId(myId), duckSourceId(duckSrcRef), duckAmount(duckAmtRef), exportXml(std::move(exportXmlCb))
    {
        nameEdit.setText("Track #" + juce::String(instanceId));
        nameEdit.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff141824));
        nameEdit.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        nameEdit.onTextChange = [this] { hub.setTrackName(instanceId, nameEdit.getText()); };
        addAndMakeVisible(nameEdit);

        refreshBtn.setButtonText("Scan FL Studio Tracks");
        refreshBtn.onClick = [this] { refreshPeers(); };
        addAndMakeVisible(refreshBtn);

        for (int i = 0; i < 4; ++i)
        {
            beamBtns[i].setButtonText("Beam Preset");
            beamBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
            beamBtns[i].onClick = [this, i]
            {
                if (i < static_cast<int>(peers.size()) && exportXml)
                {
                    hub.beamPresetTo(peers[static_cast<size_t>(i)].first, exportXml());
                    status = "Beamed preset to " + peers[static_cast<size_t>(i)].second + "!";
                    repaint();
                }
            };
            duckBtns[i].setButtonText("Duck");
            duckBtns[i].onClick = [this, i]
            {
                if (i < static_cast<int>(peers.size()))
                {
                    const int pid = peers[static_cast<size_t>(i)].first;
                    duckSourceId.store(duckSourceId.load() == pid ? 0 : pid);
                    status = duckSourceId.load() == pid ? ("Ducking from " + peers[static_cast<size_t>(i)].second) : "AirDrop Ducking OFF";
                    refreshPeers();
                }
            };
            addChildComponent(beamBtns[i]);
            addChildComponent(duckBtns[i]);
        }

        duckSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        duckSlider.setRange(0.0, 1.0, 0.01); duckSlider.setValue(0.65);
        duckSlider.onValueChange = [this] { duckAmount.store(static_cast<float>(duckSlider.getValue())); };
        addAndMakeVisible(duckSlider);
    }

    void refreshPeers()
    {
        peers = hub.getOtherInstances(instanceId);
        for (int i = 0; i < 4; ++i)
        {
            const bool vis = i < static_cast<int>(peers.size());
            beamBtns[i].setVisible(vis);
            duckBtns[i].setVisible(vis);
            if (vis)
            {
                const bool activeDuck = (duckSourceId.load() == peers[static_cast<size_t>(i)].first);
                duckBtns[i].setColour(juce::TextButton::buttonColourId, activeDuck ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));
            }
        }
        repaint();
    }

    void resized() override
    {
        nameEdit.setBounds(16, 52, getWidth() - 32, 28);
        refreshBtn.setBounds(16, 88, getWidth() - 32, 32);
        for (int i = 0; i < 4; ++i)
        {
            beamBtns[i].setBounds(getWidth() - 156, 138 + i * 54, 82, 28);
            duckBtns[i].setBounds(getWidth() - 68,  138 + i * 54, 52, 28);
        }
        duckSlider.setBounds(16, getHeight() - 56, getWidth() - 32, 26);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("AIRDROP — INTER-PLUGIN LINK", 14, 12, getWidth() - 28, 22, juce::Justification::centred);

        if (peers.empty())
        {
            g.setColour(juce::Colours::white.withAlpha(0.6f)); g.setFont(juce::FontOptions(12.0f));
            g.drawFittedText("Load another TrapPhone on a second FL Studio mixer track, then tap Scan!", 20, 150, getWidth() - 40, 60, juce::Justification::centred, 3);
        }
        else
        {
            for (int i = 0; i < std::min(4, static_cast<int>(peers.size())); ++i)
            {
                auto card = juce::Rectangle<float>(14.0f, 130.0f + i * 54.0f, getWidth() - 28.0f, 44.0f);
                g.setColour(juce::Colour(0xff141824)); g.fillRoundedRectangle(card, 10.0f);
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
                g.drawText(peers[static_cast<size_t>(i)].second, 24, static_cast<int>(card.getY() + 12), getWidth() - 185, 20, juce::Justification::left);
            }
        }
        g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(status, 16, getHeight() - 84, getWidth() - 32, 20, juce::Justification::centred);
    }

private:
    OS15AirDropHub& hub;
    int instanceId;
    std::atomic<int>& duckSourceId;
    std::atomic<float>& duckAmount;
    std::function<juce::String()> exportXml;
    std::vector<std::pair<int, juce::String>> peers;
    juce::TextEditor nameEdit;
    juce::TextButton refreshBtn, beamBtns[4], duckBtns[4];
    juce::Slider duckSlider;
    juce::String status = "AirDrop Ducking Depth Slider below";
};

// ==============================================================================
// 6. iOS App Switcher & Split-Screen Launcher Overlay
// ==============================================================================
class OS15AppSwitcher : public juce::Component
{
public:
    OS15AppSwitcher(juce::AudioProcessorValueTreeState& state,
                    std::function<void()> splitScreenCb,
                    std::function<void()> onCloseCb)
        : apvts(state), onSplitScreen(std::move(splitScreenCb)), onClose(std::move(onCloseCb))
    {
        splitBtn.setButtonText("SPLIT-SCREEN (SubwaySurf + FX)");
        splitBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7c3aed));
        splitBtn.onClick = [this] { if (onSplitScreen) onSplitScreen(); };
        addAndMakeVisible(splitBtn);

        closeBtn.setButtonText("Close Switcher");
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(closeBtn);

        for (int i = 0; i < 6; ++i)
        {
            killBtns[i].setButtonText("Swipe Up / Kill");
            killBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626));
            killBtns[i].onClick = [this, i]
            {
                if (i < static_cast<int>(activeIds.size()))
                    if (auto* p = apvts.getParameter(activeIds[static_cast<size_t>(i)]))
                        p->setValueNotifyingHost(0.0f);
                refreshActive();
            };
            addChildComponent(killBtns[i]);
        }
    }

    void refreshActive()
    {
        activeNames.clear(); activeIds.clear();
        for (int s = 0; s < OS15FxChainOrder::NumSlots; ++s)
        {
            const juce::String pid(OS15FxChainOrder::getSlotParamId(s));
            if (apvts.getRawParameterValue(pid)->load() > 0.5f)
            {
                activeNames.push_back(OS15FxChainOrder::getSlotName(s));
                activeIds.push_back(pid);
            }
        }
        for (int i = 0; i < 6; ++i)
            killBtns[i].setVisible(i < static_cast<int>(activeNames.size()));
        repaint();
    }

    void resized() override
    {
        splitBtn.setBounds(16, 44, getWidth() - 32, 36);
        for (int i = 0; i < 6; ++i)
            killBtns[i].setBounds(getWidth() - 122, 100 + i * 48, 104, 28);
        closeBtn.setBounds(16, getHeight() - 44, getWidth() - 32, 32);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xf2070a12)); g.fillRoundedRectangle(b, 22.0f);
        g.setColour(juce::Colour(0xffa855f7).withAlpha(0.6f)); g.drawRoundedRectangle(b, 22.0f, 1.5f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("APP SWITCHER  (" + juce::String(activeNames.size()) + " RUNNING)", 14, 12, getWidth() - 28, 22, juce::Justification::centred);

        if (activeNames.empty())
        {
            g.setColour(juce::Colours::white.withAlpha(0.55f)); g.setFont(juce::FontOptions(12.5f));
            g.drawText("No active FX cards running.", 14, 150, getWidth() - 28, 24, juce::Justification::centred);
        }
        else
        {
            for (int i = 0; i < std::min(6, static_cast<int>(activeNames.size())); ++i)
            {
                auto card = juce::Rectangle<float>(16.0f, 92.0f + i * 48.0f, getWidth() - 32.0f, 42.0f);
                g.setColour(juce::Colour(0xff141824)); g.fillRoundedRectangle(card, 12.0f);
                g.setColour(juce::Colour(0xff22c55e)); g.fillEllipse(card.getX() + 10.0f, card.getCentreY() - 4.0f, 8.0f, 8.0f);
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                g.drawText(activeNames[static_cast<size_t>(i)], 40, static_cast<int>(card.getY() + 11), 160, 20, juce::Justification::left);
            }
        }
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    std::function<void()> onSplitScreen, onClose;
    std::vector<juce::String> activeNames, activeIds;
    juce::TextButton splitBtn, closeBtn, killBtns[6];
};
