#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "TrapQ4.h"
#include "VideoReelPlayer.h"
#include "InstaMixReels.h"
#include "ReplicaApps.h"
#include "ChromeDino.h"
#include "ExtraReplicas.h"
#include "SubwaySurfersApp.h"
#include "TrapIcons.h"
#include "OS14Core.h"
#include "OS14Apps.h"
#include "OS15Engine.h"
#include "OS15Apps.h"
#include "OS16Apps.h"
#include "OS17Apps.h"
#include "OS18LookAndFeel.h"
#include "OS18ProQ4.h"
#include "OS18DogApp.h"
#include "OS18InstaUpgrade.h"
#include "OS18GamesAndFx.h"
#include "OS18BrowserApp.h"

// ==============================================================================
// Audio Processor (PhoneVerb OS 18.0 — Titanium Pro, Porq-Q 4 Pro, PawHouse 40 Breeds, InstaMix Pro)
// ==============================================================================
class PhoneVerbAudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int ShaperPoints = 64;
    static constexpr int NumEqBands   = TrapQ4Component::NumBands;

    PhoneVerbAudioProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts(*this, nullptr, "PARAMS", createParameters())
    {
        scopeL.fill(0.0f); scopeR.fill(0.0f);
        preEqRing.fill(0.0f); postEqRing.fill(0.0f);
        loadShaperPreset(0);
        airDropId = airDropHub->registerInstance("TrapPhone");
    }

    ~PhoneVerbAudioProcessor() override
    {
        airDropHub->unregisterInstance(airDropId);
    }

    void loadShaperPreset(int mode)
    {
        for (int i = 0; i < ShaperPoints; ++i)
        {
            const float ph = static_cast<float>(i) / static_cast<float>(ShaperPoints - 1);
            float val = 1.0f;
            if (mode == 0) val = std::pow(ph, 0.55f);
            else if (mode == 1) val = (std::fmod(ph * 4.0f, 1.0f) < 0.5f) ? 1.0f : 0.05f;
            else if (mode == 2) val = (std::fmod(ph * 2.0f, 1.0f) < 0.65f) ? 1.0f : 0.0f;
            else if (mode == 3) val = ph * ph;
            else if (mode == 4) val = (std::fmod(ph * 8.0f, 1.0f) < 0.45f) ? 1.0f : 0.08f;
            shaperCurve[i].store(val, std::memory_order_relaxed);
        }
    }

    float sampleShaperCurve(float phase) const
    {
        phase = phase - std::floor(phase);
        const float pos = phase * (ShaperPoints - 1);
        const int i0 = juce::jlimit(0, ShaperPoints - 1, static_cast<int>(pos));
        const int i1 = std::min(ShaperPoints - 1, i0 + 1);
        const float f = pos - i0;
        return shaperCurve[i0].load(std::memory_order_relaxed) * (1.0f - f)
             + shaperCurve[i1].load(std::memory_order_relaxed) * f;
    }

    void switchAbSlot(int target)
    {
        target = juce::jlimit(0, 1, target);
        if (target == activeAbSlot) return;
        abSlotState[activeAbSlot] = apvts.copyState();
        if (!abSlotState[target].isValid())
            abSlotState[target] = apvts.copyState();
        activeAbSlot = target;
        apvts.replaceState(abSlotState[target].createCopy());
        os14State.pushBanner("A/B COMPARE", activeAbSlot == 0 ? "Switched to Chain A" : "Switched to Chain B", "Flip anytime mid-playback.");
    }

    void copyCurrentAbToOther()
    {
        const int other = 1 - activeAbSlot;
        abSlotState[other] = apvts.copyState();
        os14State.pushBanner("A/B COMPARE", activeAbSlot == 0 ? "Copied Chain A -> B" : "Copied Chain B -> A", "Ready to tweak and compare.");
    }

    void applyFocusModeMacro(int mode)
    {
        os14State.focusMode.store(mode);
        if (mode == 0) { os14State.pushBanner("FOCUS MODE", "All Apps Mode", "Showing your full installed Home Screen."); return; }
        if (mode == 1) { wallpaperIdx = 2; applyFaceIdAutoMix("Vocal / Lead"); os14State.pushBanner("VOCAL FOCUS", "Vocal Chain Spotlight", "TrapQ4 + R-Pork + EchoGram ready."); }
        else if (mode == 2) { wallpaperIdx = 1; applyFaceIdAutoMix("808 / Bass"); os14State.pushBanner("808 & DRUMS FOCUS", "Drum/808 Spotlight", "DeepFry + iMaster Punch + Stocks ready."); }
        else if (mode == 3) { wallpaperIdx = 0; applyFaceIdAutoMix("Full Mix"); os14State.pushBanner("MASTERING FOCUS", "Mastering Spotlight", "iMaster + TrapQ4 + Stocks + Wallet ready."); }
        else if (mode == 4) { wallpaperIdx = 4; os14State.pushBanner("BRAINROT FOCUS", "Brainrot Spotlight", "InstaMix, SubwaySurf & Arcade unlocked."); }
    }

    void resetAllSoundsAndFx()
    {
        for (auto* param : getParameters())
            if (param != nullptr) param->setValueNotifyingHost(param->getDefaultValue());
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        setP("eq_en0", 0.0f); setP("eq_g0", 0.0f);
        loadShaperPreset(0);
        fxOrder.resetDefault();
        os14State.resetAll();
        voiceMemosDsp.reset();
        airDropDuckSource.store(0);
        phoneSfx.ringtoneOn.store(false, std::memory_order_relaxed);
        videoReelPlayer.setMuted(true);
        videoReelPlayer.stopPlayback();
        pendingAudioReset.store(true, std::memory_order_release);
    }

    void applyAutoNotchInTrapQ4(float hz)
    {
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        setP("eq_on", 1.0f); setP("eq_en7", 1.0f); setP("eq_t7", 5.0f);
        setP("eq_f7", juce::jlimit(60.0f, 16000.0f, hz)); setP("eq_g7", -8.0f); setP("eq_q7", 6.5f);
        os14State.pushBanner("FIND MY RESONANCE", "Notched " + juce::String(static_cast<int>(hz)) + " Hz!", "Band 8 carved inside TrapQ4.");
    }

    juce::String applyFaceIdAutoMix(const juce::String& sourceType)
    {
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        applyFactoryPreset(0);
        if (sourceType == "Vocal / Lead")
        {
            setP("eq_on", 1.0f); setP("eq_en0", 1.0f); setP("eq_t0", 2.0f); setP("eq_f0", 110.0f);
            setP("rvox_on", 1.0f); setP("rvox_comp", -14.0f); setP("del_on", 1.0f); setP("del_mix", 0.18f);
            return "Dialed Vocal Chain: TrapQ4 110Hz Cut + R-Pork + Subtle EchoGram.";
        }
        if (sourceType == "808 / Bass")
        {
            setP("sat_on", 1.0f); setP("sat_drive", 0.55f); setP("oz_on", 1.0f); setP("oz_punch", 0.75f); setP("oz_width", 0.85f);
            return "Dialed 808 Chain: DeepFry Drive + iMaster Bass Punch & Tight Mono Sub.";
        }
        if (sourceType == "Drum Bus")
        {
            setP("ott_on", 1.0f); setP("ott_depth", 0.30f); setP("sat_on", 1.0f); setP("sat_drive", 0.35f);
            return "Dialed Drum Bus: OverPork 30% OTT + Tape DeepFry Glue.";
        }
        setP("insta_scroll", 45.0f); setP("oz_on", 1.0f); setP("oz_max", 4.5f); setP("oz_width", 1.2f);
        return "Dialed Full Mix Master: InstaMix 45% + iMaster Maximizer & Width.";
    }

    juce::String runHeyPorkiMacro(const juce::String& rawCmd)
    {
        const auto c = rawCmd.toLowerCase();
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        if (c.contains("clean") || c.contains("reset")) { resetAllSoundsAndFx(); return "All FX wiped clean!"; }
        if (c.contains("underwater") || c.contains("water")) { os14State.waterLevel.store(0.92f); return "Dunked in water (LPF active)!"; }
        if (c.contains("808") || c.contains("destroy") || c.contains("fire")) { setP("sat_on", 1.0f); setP("sat_drive", 0.85f); setP("ott_on", 1.0f); setP("oz_on", 1.0f); return "808 Destroyer chain engaged!"; }
        if (c.contains("radio")) { setP("phone_fx", 1.0f); os14State.cellBars.store(2); return "3G Radio intro active!"; }
        if (c.contains("wide") || c.contains("ice")) { setP("sm_on", 1.0f); setP("sm_mix", 0.55f); setP("oz_on", 1.0f); setP("oz_width", 1.8f); return "Wide stadium shimmer active!"; }
        if (c.contains("ghost")) { setP("del_on", 1.0f); setP("del_pp", 1.0f); setP("del_mix", 0.45f); return "Ping-pong ghost delay ON!"; }
        if (c.contains("chop")) { setP("gb_on", 1.0f); setP("gb_mix", 1.0f); return "GrossPork chop ON!"; }
        if (c.contains("car")) { os14State.speakerSim.store(1); return "CarPlay 2006 Civic Sub ON!"; }
        if (c.contains("rain")) { os14State.weatherMode.store(1); return "Weather: Lo-Fi Rain ON!"; }
        if (c.contains("amex") || c.contains("wallet")) { os14State.walletCard.store(1); return "Wallet: Black Amex Limiter ON!"; }
        if (c.contains("ebt")) { os14State.walletCard.store(4); return "Wallet: EBT Clip-To-Zero ON!"; }
        if (c.contains("jailbreak")) { os14State.jailbreakOn.store(true); return "Jailbreak 200% DSP + iOS 6 Skin ON!"; }
        return "Try: underwater, destroy 808, radio, wide, car, rain, amex, ebt, clean";
    }

    void randomizeChain()
    {
        auto& rng = juce::Random::getSystemRandom();
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        applyFactoryPreset(0);
        if (rng.nextBool()) { setP("sat_on", 1.0f); setP("sat_drive", 0.25f + rng.nextFloat() * 0.6f); }
        if (rng.nextBool()) { setP("ott_on", 1.0f); setP("ott_depth", 0.2f + rng.nextFloat() * 0.5f); }
        if (rng.nextBool()) { setP("sm_on", 1.0f); setP("sm_mix", 0.2f + rng.nextFloat() * 0.45f); }
        if (rng.nextBool()) { setP("rc_on", 1.0f); setP("rc_wobble", 0.2f + rng.nextFloat() * 0.5f); }
        if (rng.nextBool()) { setP("del_on", 1.0f); setP("del_mix", 0.2f + rng.nextFloat() * 0.3f); }
        os14State.pushBanner("SHAKE TO RANDOMIZE", "Fresh FX Chain!", "Tap iSettings -> Reboot to undo.");
    }

    void prepareToPlay(double sampleRate, int) override
    {
        currentSampleRate = sampleRate;
        reverb.setSampleRate(sampleRate); reverb.reset();
        phoneSfx.reset();
        oneShotEngine.prepare(sampleRate);
        videoReelPlayer.prepareAudio(sampleRate);
        ottDsp.prepare(sampleRate); rc20Dsp.prepare(sampleRate); grossDsp.prepare(sampleRate);
        os14Dsp.prepare(sampleRate);
        bootChime.prepare(sampleRate);
        voiceMemosDsp.prepare(sampleRate);
        audioAnalyzer.prepare(sampleRate);
        for (auto& b : eqBands) b.reset();

        phoneHP.reset(); phoneLP.reset();
        phoneHP.update(TrapBiquad::LowCut, sampleRate, 320.0, 0.8, 0.0);
        phoneLP.update(TrapBiquad::HighCut, sampleRate, 3200.0, 0.8, 0.0);
        instaLow.reset(); instaHigh.reset(); ozLow.reset(); ozHigh.reset();

        const int maxD = static_cast<int>(sampleRate * 2.5) + 32;
        delayBuf[0].assign(maxD, 0.0f); delayBuf[1].assign(maxD, 0.0f); delayWriteIdx = 0;
        smBuf[0].assign(maxD, 0.0f); smBuf[1].assign(maxD, 0.0f); smWriteIdx = 0; smLfoPhase = 0.0;

        const int maxH = static_cast<int>(sampleRate * 4.0) + 32;
        htBuf[0].assign(maxH, 0.0f); htBuf[1].assign(maxH, 0.0f);
        htWriteIdx = 0; htReadPos = 0.0; htLoopCounter = 0;

        rvoxEnv = 0.0f; rvoxGateEnv = 1.0f; airDropEnv = 0.0f;
        crushCounter = 0; crushHold[0] = crushHold[1] = 0.0f; shaperPhase = 0.0;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override
    {
        const auto& out = layouts.getMainOutputChannelSet();
        return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
               && out == layouts.getMainInputChannelSet();
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const int numCh = std::min(buffer.getNumChannels(), 2);
        const int numSamples = buffer.getNumSamples();

        if (pendingAudioReset.exchange(false, std::memory_order_acq_rel))
        {
            reverb.reset(); phoneSfx.ringtoneOn.store(false, std::memory_order_relaxed); phoneSfx.reset();
            oneShotEngine.prepare(currentSampleRate); ottDsp.prepare(currentSampleRate);
            rc20Dsp.prepare(currentSampleRate); grossDsp.prepare(currentSampleRate);
            os14Dsp.reset(); voiceMemosDsp.reset();
            for (auto& b : eqBands) b.reset();
            phoneHP.reset(); phoneLP.reset(); instaLow.reset(); instaHigh.reset(); ozLow.reset(); ozHigh.reset();
            std::fill(delayBuf[0].begin(), delayBuf[0].end(), 0.0f); std::fill(delayBuf[1].begin(), delayBuf[1].end(), 0.0f);
            std::fill(smBuf[0].begin(), smBuf[0].end(), 0.0f); std::fill(smBuf[1].begin(), smBuf[1].end(), 0.0f);
            std::fill(htBuf[0].begin(), htBuf[0].end(), 0.0f); std::fill(htBuf[1].begin(), htBuf[1].end(), 0.0f);
            delayWriteIdx = 0; smWriteIdx = 0; htWriteIdx = 0; htReadPos = 0.0; htLoopCounter = 0;
            rvoxEnv = 0.0f; rvoxGateEnv = 1.0f; crushCounter = 0; crushHold[0] = crushHold[1] = 0.0f;
            shaperPhase = 0.0; rvoxGRDb.store(0.0f);
        }

        const bool airplaneBypass = apvts.getRawParameterValue("bypass")->load() > 0.5f;
        const float masterGain = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("master_db")->load());

        if (airplaneBypass)
        {
            int eqW = eqFftWriteIdx.load(std::memory_order_relaxed);
            for (int i = 0; i < numSamples; ++i)
            {
                float bcL = 0.0f, bcR = 0.0f;
                bootChime.renderNextSample(bcL, bcR);
                const float l = ((numCh > 0) ? buffer.getSample(0, i) : 0.0f) + bcL;
                const float r = ((numCh > 1) ? buffer.getSample(1, i) : l) + bcR;
                if (bcL != 0.0f || bcR != 0.0f)
                {
                    if (numCh > 0) buffer.setSample(0, i, l);
                    if (numCh > 1) buffer.setSample(1, i, r);
                }
                const float m = 0.5f * (l + r);
                preEqRing[eqW] = m; postEqRing[eqW] = m;
                eqW = (eqW + 1) & (TrapFFT1024::N - 1);
            }
            eqFftWriteIdx.store(eqW, std::memory_order_release);
            pushVisualizers(buffer, numCh, numSamples);
            rvoxGRDb.store(0.0f);
            return;
        }

        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    if (*b > 20.0) bpm = *b;
        lastHostBpm.store(bpm, std::memory_order_relaxed);

        std::array<int, OS15FxChainOrder::NumSlots> blockOrder;
        for (int pos = 0; pos < OS15FxChainOrder::NumSlots; ++pos)
            blockOrder[static_cast<size_t>(pos)] = fxOrder.getSlotAt(pos);

        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;
        const float eqOutGain = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("eq_out")->load());
        if (eqOn)
        {
            for (int b = 0; b < NumEqBands; ++b)
            {
                const juce::String idx(b);
                eqBands[b].update(apvts.getRawParameterValue("eq_en" + idx)->load() > 0.5f,
                                  static_cast<int>(apvts.getRawParameterValue("eq_t" + idx)->load()),
                                  static_cast<int>(apvts.getRawParameterValue("eq_sl" + idx)->load()),
                                  static_cast<int>(apvts.getRawParameterValue("eq_pl" + idx)->load()),
                                  currentSampleRate,
                                  apvts.getRawParameterValue("eq_f" + idx)->load(),
                                  apvts.getRawParameterValue("eq_q" + idx)->load(),
                                  apvts.getRawParameterValue("eq_g" + idx)->load());
            }
        }

        const float instaAmt = juce::jlimit(0.0f, 1.0f, apvts.getRawParameterValue("insta_scroll")->load() / 100.0f);
        const int instaMode  = static_cast<int>(apvts.getRawParameterValue("insta_mode")->load());
        if (instaAmt > 0.001f)
        {
            static constexpr double lowF[4]  = { 115.0, 90.0, 145.0, 82.0 };
            static constexpr double highF[4] = { 7500.0, 5500.0, 9500.0, 6200.0 };
            instaLow.update(TrapBiquad::LowShelf, currentSampleRate, lowF[instaMode % 4], 0.7, instaAmt * 4.8);
            instaHigh.update(TrapBiquad::HighShelf, currentSampleRate, highF[instaMode % 4], 0.7, instaAmt * 4.2);
        }

        const bool ozOn = apvts.getRawParameterValue("oz_on")->load() > 0.5f;
        const float ozMaxDb = apvts.getRawParameterValue("oz_max")->load();
        const float ozWidth = apvts.getRawParameterValue("oz_width")->load();
        const float ozExcite = apvts.getRawParameterValue("oz_excite")->load();
        const float ozPunch = apvts.getRawParameterValue("oz_punch")->load();
        if (ozOn)
        {
            ozLow.update(TrapBiquad::LowShelf, currentSampleRate, 90.0, 0.8, ozPunch * 6.0);
            ozHigh.update(TrapBiquad::HighShelf, currentSampleRate, 6000.0, 0.7, ozExcite * 5.0);
        }

        const bool rvoxOn = apvts.getRawParameterValue("rvox_on")->load() > 0.5f;
        const float rvoxGateThresh = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gate")->load());
        const float rvoxCompDb = apvts.getRawParameterValue("rvox_comp")->load();
        const float rvoxCompThresh = juce::Decibels::decibelsToGain(rvoxCompDb);
        const float rvoxOutGain = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gain")->load());
        const float rvoxMakeup = juce::Decibels::decibelsToGain(-rvoxCompDb * 0.55f);

        const bool ottOn    = apvts.getRawParameterValue("ott_on")->load() > 0.5f;
        const float ottDep  = apvts.getRawParameterValue("ott_depth")->load();
        const float ottTime = apvts.getRawParameterValue("ott_time")->load();
        const float ottUp   = apvts.getRawParameterValue("ott_up")->load();
        const float ottDown = apvts.getRawParameterValue("ott_down")->load();
        const float ottIn   = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("ott_in")->load());
        const float ottOut  = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("ott_out")->load());

        const bool rcOn     = apvts.getRawParameterValue("rc_on")->load() > 0.5f;
        const float rcMag   = apvts.getRawParameterValue("rc_mag")->load();
        const float rcNoise = apvts.getRawParameterValue("rc_noise")->load();
        const float rcWob   = apvts.getRawParameterValue("rc_wobble")->load();
        const float rcDist  = apvts.getRawParameterValue("rc_dist")->load();
        const float rcSpace = apvts.getRawParameterValue("rc_space")->load();
        const float rcWear  = apvts.getRawParameterValue("rc_magwear")->load();

        const bool gbOn     = apvts.getRawParameterValue("gb_on")->load() > 0.5f;
        const float gbMix   = apvts.getRawParameterValue("gb_mix")->load();
        const float tagGain = apvts.getRawParameterValue("tag_gain")->load();

        const bool htOn = apvts.getRawParameterValue("ht_on")->load() > 0.5f;
        const float htMix = apvts.getRawParameterValue("ht_mix")->load();
        const int htLoopIdx = static_cast<int>(apvts.getRawParameterValue("ht_loop")->load());
        const double htBeats[3] = { 1.0, 2.0, 4.0 };
        const int htBufLen = static_cast<int>(htBuf[0].size());
        const int htLoopSamples = juce::jlimit(512, std::max(513, htBufLen - 64),
                                               static_cast<int>((60.0 / bpm) * htBeats[juce::jlimit(0, 2, htLoopIdx)] * currentSampleRate));

        const bool smOn = apvts.getRawParameterValue("sm_on")->load() > 0.5f;
        const int smMode = static_cast<int>(apvts.getRawParameterValue("sm_mode")->load());
        const float smMix = apvts.getRawParameterValue("sm_mix")->load();
        const float smDelayMs = apvts.getRawParameterValue("sm_delay")->load();
        const float smWarp = apvts.getRawParameterValue("sm_warp")->load();
        const float smFb = apvts.getRawParameterValue("sm_fb")->load();
        const int smBufLen = static_cast<int>(smBuf[0].size());
        const double smLfoRate = (smMode == 0) ? 0.35 : (smMode == 1 ? 0.65 : 1.15);

        const bool bitOn = apvts.getRawParameterValue("bit_on")->load() > 0.5f;
        const float bitDepth = apvts.getRawParameterValue("bit_depth")->load();
        const int downsample = std::max(1, static_cast<int>(apvts.getRawParameterValue("bit_rate")->load()));
        const float bitMix = apvts.getRawParameterValue("bit_mix")->load();
        const float levels = bitOn ? (std::pow(2.0f, bitDepth) - 1.0f) : 1.0f;

        const bool satOn = apvts.getRawParameterValue("sat_on")->load() > 0.5f;
        const float satDrive = apvts.getRawParameterValue("sat_drive")->load() * (os14State.jailbreakOn.load(std::memory_order_relaxed) ? 2.0f : 1.0f);
        const float satMix = apvts.getRawParameterValue("sat_mix")->load();
        const int satMode = static_cast<int>(apvts.getRawParameterValue("sat_mode")->load());

        const bool shpOn = apvts.getRawParameterValue("shp_on")->load() > 0.5f;
        const float shpMix = apvts.getRawParameterValue("shp_mix")->load();
        const int shpRateIdx = static_cast<int>(apvts.getRawParameterValue("shp_rate")->load());
        const double rateMults[4] = { 0.25, 0.5, 1.0, 2.0 };
        const double shaperInc = (bpm / 60.0) * rateMults[juce::jlimit(0, 3, shpRateIdx)] / currentSampleRate;

        const bool delOn = apvts.getRawParameterValue("del_on")->load() > 0.5f;
        const float delMs = apvts.getRawParameterValue("del_time")->load();
        const float delFb = apvts.getRawParameterValue("del_fb")->load();
        const float delMix = apvts.getRawParameterValue("del_mix")->load();
        const bool delPingPong = apvts.getRawParameterValue("del_pp")->load() > 0.5f;
        const int delBufLen = static_cast<int>(delayBuf[0].size());
        const int delSamples = juce::jlimit(1, std::max(1, delBufLen - 2), static_cast<int>(delMs * 0.001 * currentSampleRate));
        const bool phoneFxOn = apvts.getRawParameterValue("phone_fx")->load() > 0.5f;

        // Anti-lag early-out flags (skip idle engines per sample!)
        const bool os14Active = OS14DSP::isAnyActive(os14State);
        const bool vmActive = voiceMemosDsp.recording.load(std::memory_order_relaxed) || voiceMemosDsp.playing.load(std::memory_order_relaxed);
        const bool analyzerActive = analyzerNeeded.load(std::memory_order_relaxed);

        const int duckSrc = airDropDuckSource.load(std::memory_order_relaxed);
        const float duckDepth = airDropDuckAmount.load(std::memory_order_relaxed);
        const float peerEnv = (duckSrc > 0) ? airDropHub->readEnvelope(duckSrc) : 0.0f;
        const float duckGain = juce::jlimit(0.15f, 1.0f, 1.0f - peerEnv * duckDepth * 1.4f);
        const float totalOutGain = masterGain * duckGain;

        const float parallelMix = juce::jlimit(0.0f, 1.0f, os14State.parallelMix.load(std::memory_order_relaxed));
        const bool autoGainOn   = os14State.autoGainOn.load(std::memory_order_relaxed);

        float maxRvoxGR = 0.0f, blockPeak = 0.0f;
        float sumSq = 0.0f, subSumSq = 0.0f, midSumSq = 0.0f, sideSumSq = 0.0f;
        int clipCount = 0;
        int eqW = eqFftWriteIdx.load(std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
        {
            const float sfxSample = phoneSfx.nextSample(currentSampleRate);
            float shotL = 0.0f, shotR = 0.0f, vidL = 0.0f, vidR = 0.0f, bcL = 0.0f, bcR = 0.0f;
            oneShotEngine.renderNextSample(shotL, shotR, tagGain);
            videoReelPlayer.renderNextSample(vidL, vidR, 0.85f);
            bootChime.renderNextSample(bcL, bcR);

            float shpGain = 1.0f;
            if (shpOn)
            {
                shaperPhase += shaperInc;
                if (shaperPhase >= 1.0) shaperPhase -= 1.0;
                shpGain = 1.0f - shpMix + shpMix * sampleShaperCurve(static_cast<float>(shaperPhase));
            }

            bool updateCrush = false;
            if (bitOn && ++crushCounter >= downsample) { crushCounter = 0; updateCrush = true; }

            const float dryL = buffer.getSample(0, i) + sfxSample + shotL + vidL + bcL;
            const float dryR = (numCh > 1 ? buffer.getSample(1, i) : buffer.getSample(0, i)) + sfxSample + shotR + vidR + bcR;
            float s[2] = { dryL, dryR };

            if (autoGainOn)
                inRmsEnv = inRmsEnv * 0.9985f + 0.0015f * (0.5f * (dryL * dryL + dryR * dryR));

            if (analyzerActive) audioAnalyzer.pushMonoSample(0.5f * (s[0] + s[1]));
            if (vmActive) voiceMemosDsp.processSample(s[0], s[1]);

            for (int pos = 0; pos < OS15FxChainOrder::NumSlots; ++pos)
            {
                switch (blockOrder[static_cast<size_t>(pos)])
                {
                    case OS15FxChainOrder::SlotHalf:
                        if (htOn && htBufLen > 0)
                        {
                            htBuf[0][htWriteIdx] = s[0]; htBuf[1][htWriteIdx] = s[1];
                            const int r0 = static_cast<int>(htReadPos) % htBufLen, r1 = (r0 + 1) % htBufLen;
                            const float frac = static_cast<float>(htReadPos - std::floor(htReadPos));
                            float hL = htBuf[0][r0] * (1.0f - frac) + htBuf[0][r1] * frac;
                            float hR = htBuf[1][r0] * (1.0f - frac) + htBuf[1][r1] * frac;
                            float env = 1.0f; const int fade = 128;
                            if (htLoopCounter < fade) env = static_cast<float>(htLoopCounter) / fade;
                            else if (htLoopCounter > htLoopSamples - fade) env = static_cast<float>(htLoopSamples - htLoopCounter) / fade;
                            env = juce::jlimit(0.0f, 1.0f, env);
                            s[0] = s[0] * (1.0f - htMix) + (hL * env) * htMix;
                            s[1] = s[1] * (1.0f - htMix) + (hR * env) * htMix;
                            htWriteIdx = (htWriteIdx + 1) % htBufLen;
                            htReadPos += 0.5;
                            if (htReadPos >= htBufLen) htReadPos -= htBufLen;
                            if (++htLoopCounter >= htLoopSamples) { htLoopCounter = 0; htReadPos = static_cast<double>((htWriteIdx - htLoopSamples + htBufLen) % htBufLen); }
                        }
                        break;

                    case OS15FxChainOrder::SlotGross:
                        if (gbOn) grossDsp.processSample(s[0], s[1], true, gbMix, bpm);
                        break;

                    case OS15FxChainOrder::SlotEQ:
                        preEqRing[eqW] = 0.5f * (s[0] + s[1]);
                        if (eqOn)
                        {
                            for (int b = 0; b < NumEqBands; ++b) eqBands[b].processStereo(s[0], s[1]);
                            s[0] *= eqOutGain; s[1] *= eqOutGain;
                        }
                        postEqRing[eqW] = 0.5f * (s[0] + s[1]);
                        eqW = (eqW + 1) & (TrapFFT1024::N - 1);
                        break;

                    case OS15FxChainOrder::SlotRVox:
                        if (rvoxOn)
                        {
                            const float peak = std::max(std::abs(s[0]), std::abs(s[1]));
                            rvoxEnv = (peak > rvoxEnv) ? (rvoxEnv * 0.92f + peak * 0.08f) : (rvoxEnv * 0.9992f + peak * 0.0008f);
                            rvoxGateEnv = rvoxGateEnv * 0.995f + ((rvoxEnv < rvoxGateThresh) ? 0.02f : 1.0f) * 0.005f;
                            float compGain = 1.0f;
                            if (rvoxEnv > rvoxCompThresh && rvoxCompThresh > 0.0001f)
                            {
                                const float grDb = juce::Decibels::gainToDecibels(rvoxEnv / rvoxCompThresh) * 0.75f;
                                compGain = juce::Decibels::decibelsToGain(-grDb);
                                maxRvoxGR = std::max(maxRvoxGR, grDb);
                            }
                            const float total = rvoxGateEnv * compGain * rvoxMakeup * rvoxOutGain;
                            s[0] = std::tanh(s[0] * total); s[1] = std::tanh(s[1] * total);
                        }
                        break;

                    case OS15FxChainOrder::SlotOTT:
                        if (ottOn) ottDsp.processSample(s[0], s[1], ottDep, ottTime, ottUp, ottDown, ottIn, ottOut);
                        break;

                    case OS15FxChainOrder::SlotRC20:
                        if (rcOn) rc20Dsp.processSample(s[0], s[1], rcMag, rcNoise, rcWob, rcDist, rcSpace, rcWear);
                        break;

                    case OS15FxChainOrder::SlotBit:
                        if (bitOn)
                        {
                            for (int ch = 0; ch < 2; ++ch)
                            {
                                if (updateCrush) crushHold[ch] = std::round(s[ch] * levels) / std::max(1.0f, levels);
                                s[ch] = s[ch] * (1.0f - bitMix) + crushHold[ch] * bitMix;
                            }
                        }
                        break;

                    case OS15FxChainOrder::SlotSat:
                        if (satOn)
                        {
                            for (int ch = 0; ch < 2; ++ch)
                            {
                                const float dryS = s[ch]; float wetS = s[ch] * (1.0f + satDrive * 14.0f);
                                if (satMode == 0) wetS = std::tanh(wetS);
                                else if (satMode == 1) wetS = (wetS >= 0.0f) ? std::tanh(wetS * 1.2f) : (wetS / (1.0f + std::abs(wetS)));
                                else wetS = juce::jlimit(-0.85f, 0.85f, std::tanh(wetS * 2.5f) * 1.25f);
                                s[ch] = dryS * (1.0f - satMix) + wetS * satMix;
                            }
                        }
                        break;

                    case OS15FxChainOrder::SlotShaper:
                        if (shpOn) { s[0] *= shpGain; s[1] *= shpGain; }
                        break;

                    case OS15FxChainOrder::SlotDelay:
                        if (delOn && delBufLen > 0)
                        {
                            const int rIdx = (delayWriteIdx - delSamples + delBufLen) % delBufLen;
                            const float dL = delayBuf[0][rIdx], dR = delayBuf[1][rIdx];
                            delayBuf[0][delayWriteIdx] = s[0] + (delPingPong ? dR : dL) * delFb;
                            delayBuf[1][delayWriteIdx] = s[1] + (delPingPong ? dL : dR) * delFb;
                            s[0] = s[0] * (1.0f - delMix) + dL * delMix;
                            s[1] = s[1] * (1.0f - delMix) + dR * delMix;
                            delayWriteIdx = (delayWriteIdx + 1) % delBufLen;
                        }
                        break;

                    case OS15FxChainOrder::SlotSuper:
                        if (smOn && smBufLen > 0)
                        {
                            smLfoPhase += 2.0 * juce::MathConstants<double>::pi * smLfoRate / currentSampleRate;
                            if (smLfoPhase > 6.2831853) smLfoPhase -= 6.2831853;
                            const float lfo = static_cast<float>(std::sin(smLfoPhase)) * (16.0f + smMode * 10.0f) * (0.2f + smWarp);
                            const float base = smDelayMs * 0.001f * static_cast<float>(currentSampleRate);
                            const float spread = 1.0f + smMode * 0.25f;
                            const float mults[4] = { 1.0f, (1.37f + smWarp * 0.4f) * spread, (1.81f + smWarp * 0.7f) * spread, (2.29f + smWarp * 0.9f) * spread };
                            float sumL = 0.0f, sumR = 0.0f;
                            for (int t = 0; t < 4; ++t)
                            {
                                const int d = juce::jlimit(1, smBufLen - 2, static_cast<int>(base * mults[t] + ((t % 2 == 0) ? lfo : -lfo)));
                                const int rIdx = (smWriteIdx - d + smBufLen) % smBufLen;
                                sumL += smBuf[0][rIdx]; sumR += smBuf[1][rIdx];
                            }
                            sumL *= 0.25f; sumR *= 0.25f;
                            smBuf[0][smWriteIdx] = std::tanh(s[0] + sumR * smFb);
                            smBuf[1][smWriteIdx] = std::tanh(s[1] + sumL * smFb);
                            smWriteIdx = (smWriteIdx + 1) % smBufLen;
                            s[0] = s[0] * (1.0f - smMix) + sumL * smMix;
                            s[1] = s[1] * (1.0f - smMix) + sumR * smMix;
                        }
                        break;

                    case OS15FxChainOrder::SlotOzone:
                        if (ozOn)
                        {
                            for (int ch = 0; ch < 2; ++ch)
                            {
                                s[ch] = ozHigh.process(ch, ozLow.process(ch, s[ch]));
                                if (ozExcite > 0.01f) s[ch] += ozExcite * 0.22f * std::tanh(s[ch] * 3.5f);
                            }
                            const float mid = 0.5f * (s[0] + s[1]), side = 0.5f * (s[0] - s[1]) * ozWidth;
                            const float drive = juce::Decibels::decibelsToGain(ozMaxDb);
                            s[0] = std::tanh((mid + side) * drive) * 0.96f;
                            s[1] = std::tanh((mid - side) * drive) * 0.96f;
                        }
                        break;
                }
            }

            if (phoneFxOn)
                for (int ch = 0; ch < 2; ++ch)
                    s[ch] = std::tanh(phoneLP.process(ch, phoneHP.process(ch, s[ch])) * 1.8f) * 0.85f;

            if (instaAmt > 0.001f)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    float g = instaHigh.process(ch, instaLow.process(ch, s[ch]));
                    g = std::tanh(g * (1.0f + instaAmt * 1.45f)) / (1.0f + instaAmt * 0.35f);
                    s[ch] = s[ch] * (1.0f - instaAmt * 0.78f) + g * (instaAmt * 0.78f);
                }
                const float mid = 0.5f * (s[0] + s[1]), side = 0.5f * (s[0] - s[1]) * (1.0f + instaAmt * 0.38f);
                s[0] = mid + side; s[1] = mid - side;
            }

            if (os14Active) os14Dsp.processSample(s[0], s[1], os14State, bpm);

            // Auto-Gain RMS compensation & Global Parallel Mix (Dry/Wet)
            if (autoGainOn)
            {
                wetRmsEnv = wetRmsEnv * 0.9985f + 0.0015f * (0.5f * (s[0] * s[0] + s[1] * s[1]));
                const float ag = (wetRmsEnv > 1e-6f && inRmsEnv > 1e-6f)
                                     ? juce::jlimit(0.25f, 3.0f, std::sqrt(inRmsEnv / wetRmsEnv))
                                     : 1.0f;
                s[0] *= ag; s[1] *= ag;
            }
            if (parallelMix < 0.999f)
            {
                s[0] = dryL * (1.0f - parallelMix) + s[0] * parallelMix;
                s[1] = dryR * (1.0f - parallelMix) + s[1] * parallelMix;
            }

            s[0] *= totalOutGain;
            s[1] *= totalOutGain;
            const float absL = std::abs(s[0]), absR = std::abs(s[1]);
            blockPeak = std::max(blockPeak, std::max(absL, absR));
            if (absL > 0.98f || absR > 0.98f) ++clipCount;

            const float midS = 0.5f * (s[0] + s[1]);
            const float sideS = 0.5f * (s[0] - s[1]);
            subLpState += 0.018f * (midS - subLpState);
            sumSq     += 0.5f * (s[0] * s[0] + s[1] * s[1]);
            subSumSq  += subLpState * subLpState;
            midSumSq  += midS * midS;
            sideSumSq += sideS * sideS;

            buffer.setSample(0, i, s[0]);
            if (numCh > 1) buffer.setSample(1, i, s[1]);
        }

        // Publish live mix telemetry for Stocks Candlestick App & Home Spectrum Widget
        const float invN = 1.0f / static_cast<float>(std::max(1, numSamples));
        const float rms = std::sqrt(sumSq * invN);
        const float lufsEst = juce::jlimit(-48.0f, 0.0f, juce::Decibels::gainToDecibels(std::max(0.0001f, rms)) - 0.691f);
        const float subRms = std::sqrt(subSumSq * invN);
        const float midRms = std::sqrt(midSumSq * invN);
        const float sideRms = std::sqrt(sideSumSq * invN);
        os14State.liveLufs.store(os14State.liveLufs.load(std::memory_order_relaxed) * 0.85f + lufsEst * 0.15f, std::memory_order_relaxed);
        os14State.liveSubEnergy.store(juce::jlimit(0.0f, 1.0f, subRms * 2.2f), std::memory_order_relaxed);
        os14State.liveStereoWidth.store(juce::jlimit(0.0f, 1.0f, sideRms / std::max(0.0001f, midRms + sideRms) * 1.8f), std::memory_order_relaxed);
        os14State.liveClipRate.store(static_cast<float>(clipCount) * invN, std::memory_order_relaxed);

        airDropEnv = airDropEnv * 0.75f + blockPeak * 0.25f;
        airDropHub->publishEnvelope(airDropId, airDropEnv);

        eqFftWriteIdx.store(eqW, std::memory_order_release);
        rvoxGRDb.store(maxRvoxGR);

        const float revWet = apvts.getRawParameterValue("rev_wet")->load();
        if (revWet > 0.001f)
        {
            juce::Reverb::Parameters rp;
            rp.wetLevel = revWet;
            rp.dryLevel = apvts.getRawParameterValue("rev_dry")->load();
            rp.roomSize = apvts.getRawParameterValue("rev_size")->load();
            rp.damping  = apvts.getRawParameterValue("rev_damp")->load();
            rp.width    = apvts.getRawParameterValue("rev_width")->load();
            rp.freezeMode = 0.0f;
            reverb.setParameters(rp);
            if (numCh == 2) reverb.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), numSamples);
            else if (numCh == 1) reverb.processMono(buffer.getWritePointer(0), numSamples);
        }

        if (shpOn) uiShaperPhase.store(static_cast<float>(shaperPhase), std::memory_order_relaxed);
        pushVisualizers(buffer, numCh, numSamples);
    }

    void pushVisualizers(const juce::AudioBuffer<float>& buffer, int numCh, int numSamples)
    {
        float pL = 0.0f, pR = 0.0f;
        int wIdx = scopeWriteIdx.load(std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i)
        {
            const float l = (numCh > 0) ? buffer.getSample(0, i) : 0.0f;
            const float r = (numCh > 1) ? buffer.getSample(1, i) : l;
            pL = std::max(pL, std::abs(l)); pR = std::max(pR, std::abs(r));
            scopeL[wIdx] = l; scopeR[wIdx] = r;
            wIdx = (wIdx + 1) & (TrapFFT1024::N - 1);
        }
        scopeWriteIdx.store(wIdx, std::memory_order_release);
        peakL.store(pL, std::memory_order_relaxed); peakR.store(pR, std::memory_order_relaxed);
    }

    void copyLatestScope(float* destL, float* destR) const
    {
        const int idx = scopeWriteIdx.load(std::memory_order_acquire);
        for (int i = 0; i < TrapFFT1024::N; ++i) { const int p = (idx + i) & (TrapFFT1024::N - 1); destL[i] = scopeL[p]; destR[i] = scopeR[p]; }
    }

    void copyLatestScopeMono(float* dest, int numPts) const
    {
        const int idx = scopeWriteIdx.load(std::memory_order_acquire);
        const int stride = std::max(1, TrapFFT1024::N / std::max(1, numPts));
        for (int i = 0; i < numPts; ++i) { const int p = (idx + i * stride) & (TrapFFT1024::N - 1); dest[i] = 0.5f * (scopeL[p] + scopeR[p]); }
    }

    void copyPrePostEqFFT(float* destPre, float* destPost) const
    {
        const int idx = eqFftWriteIdx.load(std::memory_order_acquire);
        for (int i = 0; i < TrapFFT1024::N; ++i) { const int p = (idx + i) & (TrapFFT1024::N - 1); destPre[i] = preEqRing[p]; destPost[i] = postEqRing[p]; }
    }

    double getSampleRateSafe() const { return currentSampleRate > 0.0 ? currentSampleRate : 44100.0; }

    void applyFactoryPreset(int idx)
    {
        auto setP = [this](const juce::String& id, float val) { if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val)); };
        setP("bypass", 0.0f); setP("master_db", 0.0f); setP("insta_scroll", 0.0f);
        setP("rev_wet", 0.0f); setP("rev_dry", 0.85f); setP("phone_fx", 0.0f);
        setP("sat_on", 0.0f); setP("bit_on", 0.0f); setP("del_on", 0.0f); setP("shp_on", 0.0f);
        setP("rvox_on", 0.0f); setP("oz_on", 0.0f); setP("ht_on", 0.0f); setP("sm_on", 0.0f);
        setP("ott_on", 0.0f); setP("rc_on", 0.0f); setP("gb_on", 0.0f);
        if (idx == 1) { setP("rev_wet", 0.42f); setP("phone_fx", 1.0f); setP("del_on", 1.0f); }
        else if (idx == 2) { setP("insta_scroll", 100.0f); setP("ott_on", 1.0f); setP("oz_on", 1.0f); setP("oz_max", 6.0f); }
        else if (idx == 3) { setP("ht_on", 1.0f); setP("ht_mix", 0.85f); setP("sm_on", 1.0f); setP("sm_mix", 0.45f); }
        else if (idx == 4) { setP("rvox_on", 1.0f); setP("rvox_comp", -14.0f); setP("del_on", 1.0f); setP("del_mix", 0.2f); }
        else if (idx == 5) { setP("rc_on", 1.0f); setP("rc_mag", 0.85f); setP("rc_wobble", 0.55f); setP("bit_on", 1.0f); }
    }

    juce::String tryCheatCode(const juce::String& code)
    {
        auto setP = [this](const juce::String& id, float val) { if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val)); };
        if (code == "999") { instaProfile.followers = std::max(instaProfile.followers + 2500000, 2500000); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: INSTANT GOAT! (+2.5M)"; }
        if (code == "808") { applyFactoryPreset(0); setP("sat_on", 1.0f); setP("sat_mode", 2.0f); setP("sat_drive", 0.85f); setP("ott_on", 1.0f); setP("oz_on", 1.0f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: 808 GOD MODE!"; }
        if (code == "420") { applyFactoryPreset(0); setP("ht_on", 1.0f); setP("rc_on", 1.0f); setP("sm_on", 1.0f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: CLOUD 9!"; }
        if (code == "911") { applyFactoryPreset(0); setP("bit_on", 1.0f); setP("phone_fx", 1.0f); setP("rev_wet", 0.6f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: EMERGENCY LINE!"; }
        if (code == "777") { applyFactoryPreset(0); setP("insta_scroll", 100.0f); setP("ott_on", 1.0f); setP("oz_on", 1.0f); setP("rvox_on", 1.0f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: JACKPOT MIX!"; }
        if (code == "000") { resetAllSoundsAndFx(); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: CLEAN SLATE!"; }
        return {};
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "PhoneVerb"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override
    {
        auto state = apvts.copyState();
        state.setProperty("callerName", callerName, nullptr);
        state.setProperty("callerImagePath", callerImagePath, nullptr);
        state.setProperty("wallpaperIdx", wallpaperIdx, nullptr);
        state.setProperty("wallpaperPath", wallpaperPath, nullptr);
        state.setProperty("projectNotes", os14State.projectNotes, nullptr);
        state.setProperty("jailbreakOn", os14State.jailbreakOn.load(), nullptr);
        state.setProperty("walletCard", os14State.walletCard.load(), nullptr);
        state.setProperty("installedAppsBits", juce::String(static_cast<juce::int64>(installedAppsMask)), nullptr);
        state.setProperty("titaniumFinish", titaniumFinish, nullptr);
        state.setProperty("bootSoundOn", bootChime.enabled.load(), nullptr);
        for (int i = 0; i < OneShotAudioEngine::NumPads; ++i)
            state.setProperty("tagPadPath" + juce::String(i), oneShotEngine.getPadFilePath(i), nullptr);
        std::unique_ptr<juce::XmlElement> xml(state.createXml());
        instaProfile.writeToXml(*xml);
        dogState.writeToXml(*xml);
        copyXmlToBinary(*xml, destData);
    }

    void setStateInformation(const void* data, int sizeInBytes) override
    {
        std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
        if (xml && xml->hasTagName(apvts.state.getType()))
        {
            instaProfile.readFromXml(*xml);
            dogState.readFromXml(*xml);
            auto tree = juce::ValueTree::fromXml(*xml);
            callerName = tree.getProperty("callerName", "John Pork").toString();
            callerImagePath = tree.getProperty("callerImagePath", "").toString();
            wallpaperIdx = static_cast<int>(tree.getProperty("wallpaperIdx", 0));
            wallpaperPath = tree.getProperty("wallpaperPath", "").toString();
            os14State.projectNotes = tree.getProperty("projectNotes", os14State.projectNotes).toString();
            os14State.jailbreakOn.store(static_cast<bool>(tree.getProperty("jailbreakOn", false)));
            os14State.walletCard.store(static_cast<int>(tree.getProperty("walletCard", 0)));
            const auto bitsStr = tree.getProperty("installedAppsBits", "").toString();
            if (bitsStr.isNotEmpty()) installedAppsMask = static_cast<uint64_t>(bitsStr.getLargeIntValue());
            titaniumFinish = static_cast<int>(tree.getProperty("titaniumFinish", 0));
            bootChime.enabled.store(static_cast<bool>(tree.getProperty("bootSoundOn", true)));
            for (int i = 0; i < OneShotAudioEngine::NumPads; ++i)
            {
                const auto p = tree.getProperty("tagPadPath" + juce::String(i), "").toString();
                if (p.isNotEmpty()) oneShotEngine.loadFileIntoPad(i, juce::File(p));
            }
            apvts.replaceState(tree);
            stateReloadedFlag.store(true, std::memory_order_release);
        }
    }

    juce::AudioProcessorValueTreeState apvts;
    PhoneSfxSynth phoneSfx; OneShotAudioEngine oneShotEngine; VideoReelPlayer videoReelPlayer;
    InstaMixProfileState instaProfile; OTTDSP ottDsp; RC20DSP rc20Dsp; GrossBeatDSP grossDsp;
    OS14State os14State; OS14DSP os14Dsp;
    OS18BootChimeSynth bootChime;
    OS18DogState dogState;
    int titaniumFinish = 0;
    int getActiveAbSlot() const { return activeAbSlot; }
    OS15FxChainOrder fxOrder; OS15VoiceMemosDSP voiceMemosDsp; OS15AudioAnalyzer audioAnalyzer;
    juce::SharedResourcePointer<OS15AirDropHub> airDropHub;
    int airDropId = 0;
    std::atomic<int> airDropDuckSource { 0 };
    std::atomic<float> airDropDuckAmount { 0.65f };
    std::atomic<double> lastHostBpm { 140.0 };
    std::atomic<bool> analyzerNeeded { false };

    // Installed Apps Bitmask (0 = not yet initialized -> Editor sets Stock defaults)
    uint64_t installedAppsMask = 0;

    juce::String callerName = "John Pork", callerImagePath, wallpaperPath;
    int wallpaperIdx = 0;
    std::atomic<bool> stateReloadedFlag { false }, pendingAudioReset { false };
    std::atomic<float> rvoxGRDb { 0.0f }, uiShaperPhase { 0.0f }, peakL { 0.0f }, peakR { 0.0f };
    std::array<std::atomic<float>, ShaperPoints> shaperCurve;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
    {
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
        p.push_back(std::make_unique<juce::AudioParameterBool>("bypass", "Airplane Mode", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("master_db", "Master", -24.0f, 12.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("insta_scroll", "InstaMix Scroll", 0.0f, 100.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("insta_mode", "Soundgoodizer Mode", juce::StringArray{ "A", "B", "C", "D" }, 0));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_wet", "Wet", 0.0f, 1.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_dry", "Dry", 0.0f, 1.0f, 0.85f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_size", "Size", 0.0f, 1.0f, 0.65f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_damp", "Damp", 0.0f, 1.0f, 0.4f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rev_width", "Width", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("phone_fx", "Phone FX", false));
        p.push_back(std::make_unique<juce::AudioParameterBool>("rvox_on", "R-Pork On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_gate", "Gate", -60.0f, 0.0f, -60.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_comp", "Comp", -30.0f, 0.0f, -8.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rvox_gain", "Gain", -24.0f, 12.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("oz_on", "iMaster On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_max", "Maximizer", 0.0f, 18.0f, 3.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_width", "Imager", 0.0f, 2.0f, 1.15f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_excite", "Exciter", 0.0f, 1.0f, 0.25f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("oz_punch", "Bass Punch", 0.0f, 1.0f, 0.2f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("ht_on", "HalfBaked On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ht_mix", "Half Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("ht_loop", "Loop", juce::StringArray{ "1/4 Note", "1/2 Note", "1 Bar" }, 1));
        p.push_back(std::make_unique<juce::AudioParameterBool>("sm_on", "SuperPork On", false));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("sm_mode", "SuperPork Mode", juce::StringArray{ "Gemini", "Hydra", "Andromeda" }, 0));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_mix", "Mix", 0.0f, 1.0f, 0.45f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_delay", "Delay (ms)", 20.0f, 500.0f, 180.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_warp", "Warp", 0.0f, 1.0f, 0.6f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sm_fb", "Feedback", 0.0f, 0.92f, 0.72f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("ott_on", "OverPork On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ott_depth", "OTT Depth", 0.0f, 1.0f, 0.35f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ott_time", "OTT Time", 0.25f, 2.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ott_up", "OTT Upwd", 0.0f, 2.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ott_down", "OTT Dnwd", 0.0f, 2.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ott_in", "OTT In", -12.0f, 12.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("ott_out", "OTT Out", -12.0f, 12.0f, 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("rc_on", "Retro-20 On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rc_mag", "RC Magnitude", 0.0f, 1.0f, 0.75f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rc_noise", "RC Noise", 0.0f, 1.0f, 0.25f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rc_wobble", "RC Wobble", 0.0f, 1.0f, 0.30f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rc_dist", "RC Distort", 0.0f, 1.0f, 0.25f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rc_space", "RC Space", 0.0f, 1.0f, 0.20f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("rc_magwear", "RC Magnetic", 0.0f, 1.0f, 0.25f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("gb_on", "GrossPork On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("gb_mix", "GrossPork Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("tag_gain", "TagPad Vol", 0.0f, 1.5f, 0.85f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("sat_on", "Sat On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_drive", "Drive", 0.0f, 1.0f, 0.35f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("sat_mix", "Sat Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("sat_mode", "Sat Mode", juce::StringArray{ "Tape", "Tube", "Fuzz" }, 0));
        p.push_back(std::make_unique<juce::AudioParameterBool>("bit_on", "Bit On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_depth", "Bits", 2.0f, 16.0f, 8.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_rate", "Downsample", 1.0f, 32.0f, 4.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("bit_mix", "Bit Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("del_on", "Delay On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("del_time", "Time (ms)", 30.0f, 1000.0f, 280.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("del_fb", "Feedback", 0.0f, 0.9f, 0.4f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("del_mix", "Delay Mix", 0.0f, 1.0f, 0.35f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("del_pp", "Ping-Pong", true));
        p.push_back(std::make_unique<juce::AudioParameterBool>("shp_on", "Shaper On", false));
        p.push_back(std::make_unique<juce::AudioParameterChoice>("shp_rate", "Rate", juce::StringArray{ "1 Bar", "1/2 Note", "1/4 Note", "1/8 Note" }, 2));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("shp_mix", "Shaper Mix", 0.0f, 1.0f, 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>("eq_on", "EQ On", true));
        p.push_back(std::make_unique<juce::AudioParameterFloat>("eq_out", "EQ Output", -24.0f, 24.0f, 0.0f));
        static constexpr float defFreqs[8] = { 160.0f, 60.0f, 350.0f, 800.0f, 1800.0f, 3800.0f, 7500.0f, 12000.0f };
        for (int b = 0; b < NumEqBands; ++b)
        {
            const juce::String idx(b);
            juce::NormalisableRange<float> fRange(20.0f, 20000.0f, 0.1f); fRange.setSkewForCentre(1000.0f);
            p.push_back(std::make_unique<juce::AudioParameterBool>("eq_en" + idx, "EQ Enable " + juce::String(b + 1), b == 0));
            p.push_back(std::make_unique<juce::AudioParameterFloat>("eq_f" + idx, "EQ Freq " + juce::String(b + 1), fRange, defFreqs[b]));
            p.push_back(std::make_unique<juce::AudioParameterFloat>("eq_g" + idx, "EQ Gain " + juce::String(b + 1), -30.0f, 30.0f, b == 0 ? 4.5f : 0.0f));
            p.push_back(std::make_unique<juce::AudioParameterFloat>("eq_q" + idx, "EQ Q " + juce::String(b + 1), 0.1f, 18.0f, 1.0f));
            p.push_back(std::make_unique<juce::AudioParameterChoice>("eq_t" + idx, "EQ Shape " + juce::String(b + 1),
                juce::StringArray{ "Bell", "Low Shelf", "Low Cut", "High Shelf", "High Cut", "Notch", "Band Pass" }, 0));
            p.push_back(std::make_unique<juce::AudioParameterChoice>("eq_sl" + idx, "EQ Slope " + juce::String(b + 1),
                juce::StringArray{ "12 dB/oct", "24 dB/oct" }, 0));
            p.push_back(std::make_unique<juce::AudioParameterChoice>("eq_pl" + idx, "EQ Stereo " + juce::String(b + 1),
                juce::StringArray{ "Stereo", "Left", "Right", "Mid", "Side" }, 0));
        }
        return { p.begin(), p.end() };
    }

    double currentSampleRate = 44100.0;
    juce::Reverb reverb;
    std::array<TrapEqBandDSP, NumEqBands> eqBands;
    TrapBiquad phoneHP, phoneLP, instaLow, instaHigh, ozLow, ozHigh;
    std::vector<float> delayBuf[2], smBuf[2], htBuf[2];
    int delayWriteIdx = 0, smWriteIdx = 0, htWriteIdx = 0, htLoopCounter = 0, crushCounter = 0;
    double htReadPos = 0.0, smLfoPhase = 0.0, shaperPhase = 0.0;
    float rvoxEnv = 0.0f, rvoxGateEnv = 1.0f, airDropEnv = 0.0f, inRmsEnv = 0.0f, wetRmsEnv = 0.0f, subLpState = 0.0f, crushHold[2] = { 0.0f, 0.0f };
    juce::ValueTree abSlotState[2];
    int activeAbSlot = 0;
    std::array<float, TrapFFT1024::N> scopeL, scopeR, preEqRing, postEqRing;
    std::atomic<int> scopeWriteIdx { 0 }, eqFftWriteIdx { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessor)
};

// ==============================================================================
// Main PhoneVerb OS 18.0 Editor (Titanium Pro, Cinema Boot, Porq-Q 4, PawHouse, InstaMix Pro)
// ==============================================================================
class PhoneVerbAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    enum Screen
    {
        Booting, Home, SplitBrainrot, CallIncoming, CallAnswered, CallDeclined, CallKeypad,
        AppInsta, AppEQ, AppGoogol, AppRVox, AppOzone, AppHalf, AppSuper,
        AppOTT, AppRC20, AppGross, AppTagPad, AppSubway,
        AppSat, AppBit, AppDel, AppShp, AppCandy, AppPresets, AppSettings,
        AppFlappy, AppSnake,
        AppCarPlay, AppMaps, AppWeather, AppCamera, AppIMessage, AppStore,
        AppStandBy, AppCalc, AppClock, AppNotes, AppScreenTime,
        AppVoiceMemos, AppFindMy, AppPorkzam, AppFaceID, AppAirDrop, AppWallet, AppStocks, AppDogs
    };

    explicit PhoneVerbAudioProcessorEditor(PhoneVerbAudioProcessor& p)
        : AudioProcessorEditor(&p), proc(p),
          appPhone("PorkCall", TrapIconButton::Phone), appInsta("InstaMix", TrapIconButton::Insta),
          appEq("TrapQ4", TrapIconButton::EQ), appGoogol("Googol", TrapIconButton::Googol),
          appSubway("SubwaySurf", TrapIconButton::Subway), appRVox("R-Pork", TrapIconButton::RVox),
          appOzone("iMaster", TrapIconButton::Ozone), appHalf("HalfBaked", TrapIconButton::Half),
          appSuper("SuperPork", TrapIconButton::Super), appOtt("OverPork", TrapIconButton::OTT),
          appRc20("Retro-20", TrapIconButton::RC20), appGross("GrossPork", TrapIconButton::GrossBeat),
          appShp("BeatBender", TrapIconButton::Shaper), appSat("DeepFry", TrapIconButton::Sat),
          appBit("PotatoFi", TrapIconButton::Bit), appDel("EchoGram", TrapIconButton::Delay),
          appCandy("CandyCam", TrapIconButton::Candy), appTagPad("TagPad", TrapIconButton::TagPad),
          appPresets("CloudVault", TrapIconButton::Presets), appSettings("iSettings", TrapIconButton::Settings),
          appFlappy("FlappyPork", TrapIconButton::Flappy), appSnake("PorkSnake", TrapIconButton::Snake),
          appCarPlay("CarPlay", TrapIconButton::CarPlay), appMaps("Maps", TrapIconButton::Maps),
          appWeather("Weather", TrapIconButton::Weather), appCamera("Camera", TrapIconButton::Camera),
          appIMessage("iMessage", TrapIconButton::IMessage), appStore("AppStore", TrapIconButton::AppStore),
          appStandBy("StandBy", TrapIconButton::StandBy), appCalc("Calc", TrapIconButton::Calculator),
          appClock("Clock", TrapIconButton::Clock), appNotes("Notes", TrapIconButton::Notes),
          appScreenTime("ScreenTime", TrapIconButton::ScreenTime),
          appVoiceMemos("VoiceMemo", TrapIconButton::VoiceMemos), appFindMy("FindMy", TrapIconButton::FindMy),
          appPorkzam("Porkzam", TrapIconButton::Porkzam), appFaceID("AudioID", TrapIconButton::FaceID),
          appAirDrop("AirDrop", TrapIconButton::AirDrop), appWallet("Wallet", TrapIconButton::Wallet),
          appStocks("Stocks", TrapIconButton::Stocks), appDogs("PawHouse", TrapIconButton::PawHouse),
          instaReels(p.apvts, p.instaProfile, p.videoReelPlayer,
                     [this] { return std::max(proc.peakL.load(), proc.peakR.load()); },
                     [this](float* dst, int n) { proc.copyLatestScopeMono(dst, n); },
                     [this](const juce::File& f) { return proc.oneShotEngine.auditionFile(f); },
                     [this] { return proc.oneShotEngine.getAuditionProgress(); }),
          trapQ4(p.apvts, [this](float* pre, float* post) { proc.copyPrePostEqFFT(pre, post); },
                 [this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); },
                 [this] { return proc.getSampleRateSafe(); }, [this] { setScreen(Home); }),
          googolApp([this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyFlap); },
                    [this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyScore); },
                    [this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyCrash); },
                    [this](bool wantWide)
                    {
                        (void)wantWide;
                        setScreen(AppGoogol);
                    }),
          subwayApp(p.videoReelPlayer, [this] { return std::max(proc.peakL.load(), proc.peakR.load()); }),
          rvoxApp(p.apvts, [this] { return proc.rvoxGRDb.load(); }, [this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); }),
          ozoneApp(p.apvts, [this](float* l, float* r) { proc.copyLatestScope(l, r); }),
          halfApp(p.apvts), superApp(p.apvts), ottApp(p.apvts, p.ottDsp), rc20App(p.apvts),
          grossApp(p.apvts, p.grossDsp), tagPadApp(p.apvts, p.oneShotEngine),
          shaperGraph(p.shaperCurve, p.uiShaperPhase),
          candyCam([this](float* l, float* r) { proc.copyLatestScope(l, r); },
                   [this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); },
                   [this] { return proc.getSampleRateSafe(); }),
          flappyGame([this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyFlap); },
                     [this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyScore); },
                     [this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyCrash); }),
          snakeGame([this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyScore); },
                    [this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyCrash); }),
          carPlayApp(p.os14State), mapsApp(p.os14State), weatherApp(p.os14State), cameraApp(p.os14State),
          iMessageApp([this](const juce::String& cmd) { return proc.runHeyPorkiMacro(cmd); }),
          standByApp([this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); }),
          clockApp(p.os14State), notesApp(p.os14State), screenTimeApp(p.os14State),
          voiceMemosApp(p.voiceMemosDsp, [this] { return proc.lastHostBpm.load(); }),
          findMyApp([this] { return proc.audioAnalyzer.analyzeNow(proc.lastHostBpm.load()); },
                    [this](float hz) { proc.applyAutoNotchInTrapQ4(hz); }),
          porkzamApp([this] { return proc.audioAnalyzer.analyzeNow(proc.lastHostBpm.load()); }),
          faceIdApp([this] { return proc.audioAnalyzer.analyzeNow(proc.lastHostBpm.load()); },
                    [this](const juce::String& src) { return proc.applyFaceIdAutoMix(src); }),
          airDropApp(*p.airDropHub, p.airDropId, p.airDropDuckSource, p.airDropDuckAmount,
                     [this] { if (auto xml = proc.apvts.copyState().createXml()) return xml->toString(); return juce::String(); }),
          walletApp(p.os14State), stocksApp(p.os14State),
          pawHouseApp(p.dogState, p.os14State, [this] { return std::max(proc.peakL.load(), proc.peakR.load()); }),
          homeDogOverlay(p.dogState, [this] { return std::max(proc.peakL.load(), proc.peakR.load()); }),
          instaHub(p.apvts, p.instaProfile, instaReels, [this] { return std::max(proc.peakL.load(), proc.peakR.load()); }),
          homeWidgetStack(p.apvts, p.os14State,
                          [this] { return instaReels.getFollowers(); },
                          [this] { return instaReels.getFameTierName(); },
                          [this](float* dst, int n) { proc.copyLatestScopeMono(dst, n); },
                          [this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); },
                          [this] { setScreen(AppInsta); },
                          [this] { showHeyPorki = true; updateVisibility(); }),
          appStoreApp(buildStoreCatalog(),
                      [this](int scrId) { return isAppInstalled(static_cast<Screen>(scrId)); },
                      [this](int scrId, bool inst) { setAppInstalled(static_cast<Screen>(scrId), inst); },
                      [this](int scrId) { setScreen(static_cast<Screen>(scrId)); },
                      [this](int presetIdx) { proc.applyFactoryPreset(presetIdx); proc.os14State.pushBanner("APP STORE", "Chain Loaded!", "Preset applied to your FX."); },
                      [this] { installAllApps(); },
                      [this] { resetStockApps(); }),
          spotlightSearch(buildSpotlightEntries(),
                          [this](int scrId) { return isAppInstalled(static_cast<Screen>(scrId)); },
                          [this](int scrId)
                          {
                              const auto s = static_cast<Screen>(scrId);
                              if (!isAppInstalled(s)) setAppInstalled(s, true);
                              showSpotlight = false;
                              setScreen(s);
                          },
                          [this] { showSpotlight = false; updateVisibility(); }),
          quickFxDrawer(p.apvts, [this] { showQuickFx = false; updateVisibility(); },
                        [this](int slot) { proc.switchAbSlot(slot); homeWidgetStack.syncFromState(); repaint(); },
                        [this] { proc.copyCurrentAbToOther(); repaint(); }),
          controlCenter(p.os14State, [this] { showControlCenter = false; updateVisibility(); },
                        [this](int fm) { proc.applyFocusModeMacro(fm); wallpaperBox.setSelectedId(proc.wallpaperIdx + 1, juce::dontSendNotification); homePage = 0; homeScrollX = 0.0f; layoutHomeIcons(); repaint(); }),
          heyPorkiBar([this](const juce::String& cmd) { return proc.runHeyPorkiMacro(cmd); },
                      [this] { showHeyPorki = false; updateVisibility(); }),
          appSwitcher(p.apvts,
                      [this] { showSwitcher = false; setScreen(SplitBrainrot); },
                      [this] { showSwitcher = false; updateVisibility(); }),
          answerBtn("Answer", juce::Colour(0xff22c55e), true),
          declineBtn("Decline", juce::Colour(0xffef4444), false),
          hangUpBtn("Hang Up", juce::Colour(0xffef4444), false),
          keypadCallBtn("Call", juce::Colour(0xff22c55e), true)
    {
        setLookAndFeel(&studioLnf);
        setSize(406, 780);

        if (proc.installedAppsMask == 0) resetStockApps();

        if (proc.callerImagePath.isNotEmpty()) callerImage = juce::ImageFileFormat::loadFrom(juce::File(proc.callerImagePath));
        if (proc.wallpaperPath.isNotEmpty()) customWallpaper = juce::ImageFileFormat::loadFrom(juce::File(proc.wallpaperPath));

        sidePowerBtn.setButtonText(""); sidePowerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff71717a));
        sidePowerBtn.onClick = [this] { if (screen == Booting) return; isLocked = !isLocked; if (auto* bp = proc.apvts.getParameter("bypass")) bp->setValueNotifyingHost(isLocked ? 1.0f : 0.0f); updateVisibility(); };
        addAndMakeVisible(sidePowerBtn);

        sideSilentBtn.setButtonText(""); sideSilentBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffa1a1aa));
        sideSilentBtn.onClick = [this] { const int n = (proc.os14State.silentMode.load() + 1) % 3; proc.os14State.silentMode.store(n); const char* names[3] = { "Normal Stereo", "Silent: DIM (-12dB)", "Silent: MONO CHECK" }; proc.os14State.pushBanner("SIDE SWITCH", names[n], "Tap again to cycle"); repaint(); };
        addAndMakeVisible(sideSilentBtn);

        sideVolUpBtn.setButtonText(""); sideVolUpBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff71717a));
        sideVolUpBtn.onClick = [this] { const float d = std::min(12.0f, proc.os14State.sideDriveDb.load() + 2.0f); proc.os14State.sideDriveDb.store(d); proc.os14State.pushBanner("VOLUME DRIVE", "Input Drive: +" + juce::String(d, 0) + " dB", "Analog drive pushed."); repaint(); };
        addAndMakeVisible(sideVolUpBtn);

        sideVolDownBtn.setButtonText(""); sideVolDownBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff71717a));
        sideVolDownBtn.onClick = [this] { const float d = std::max(-6.0f, proc.os14State.sideDriveDb.load() - 2.0f); proc.os14State.sideDriveDb.store(d); proc.os14State.pushBanner("VOLUME DRIVE", "Input Drive: " + juce::String(d, 0) + " dB", "Analog drive lowered."); repaint(); };
        addAndMakeVisible(sideVolDownBtn);

        jiggleToggleBtn.setButtonText("Jiggle FX");
        jiggleToggleBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        jiggleToggleBtn.onClick = [this]
        {
            jiggleMode = !jiggleMode; jiggleSelectedSlot = -1;
            jiggleToggleBtn.setButtonText(jiggleMode ? "Done" : "Jiggle FX");
            jiggleToggleBtn.setColour(juce::TextButton::buttonColourId, jiggleMode ? juce::Colour(0xff16a34a) : juce::Colour(0xff2563eb));
            if (jiggleMode) { homePage = 0; proc.os14State.pushBanner("JIGGLE MODE", "Reorder Real FX Chain!", "Tap 2 FX icons to swap DSP order, or '-' to bypass."); }
            layoutHomeIcons(); repaint();
        };
        addChildComponent(jiggleToggleBtn);

        searchBtn.setButtonText("Search");
        searchBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        searchBtn.onClick = [this] { showSpotlight = !showSpotlight; showQuickFx = false; showControlCenter = false; showHeyPorki = false; showSwitcher = false; updateVisibility(); if (showSpotlight) spotlightSearch.focusSearch(); };
        addChildComponent(searchBtn);

        switcherBtn.setButtonText("Switcher");
        switcherBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7c3aed));
        switcherBtn.onClick = [this] { showSwitcher = !showSwitcher; showQuickFx = false; showControlCenter = false; showHeyPorki = false; showSpotlight = false; appSwitcher.refreshActive(); updateVisibility(); };
        addChildComponent(switcherBtn);

        auto bindApp = [this](TrapIconButton& btn, Screen target, const juce::String& toggleParam = {}, int fxSlot = -1)
        {
            btn.onClick = [this, target] { setScreen(target); };
            if (toggleParam.isNotEmpty())
            {
                btn.onRightClickToggle = [this, toggleParam]
                {
                    if (auto* param = proc.apvts.getParameter(toggleParam))
                        param->setValueNotifyingHost(proc.apvts.getRawParameterValue(toggleParam)->load() > 0.5f ? 0.0f : 1.0f);
                };
            }
            if (fxSlot >= 0)
            {
                btn.onJiggleSelect = [this, fxSlot] { handleJiggleTap(fxSlot); };
                fxSlotIcons[static_cast<size_t>(fxSlot)] = &btn;
                fxSlotScreens[static_cast<size_t>(fxSlot)] = target;
            }
            addChildComponent(btn);
        };

        bindApp(appPhone, CallIncoming); bindApp(appInsta, AppInsta); bindApp(appStore, AppStore); bindApp(appSettings, AppSettings);
        bindApp(appEq, AppEQ, "eq_on", OS15FxChainOrder::SlotEQ); bindApp(appWallet, AppWallet);
        bindApp(appRVox, AppRVox, "rvox_on", OS15FxChainOrder::SlotRVox); bindApp(appOzone, AppOzone, "oz_on", OS15FxChainOrder::SlotOzone);
        bindApp(appHalf, AppHalf, "ht_on", OS15FxChainOrder::SlotHalf); bindApp(appSuper, AppSuper, "sm_on", OS15FxChainOrder::SlotSuper);
        bindApp(appOtt, AppOTT, "ott_on", OS15FxChainOrder::SlotOTT); bindApp(appRc20, AppRC20, "rc_on", OS15FxChainOrder::SlotRC20);
        bindApp(appGross, AppGross, "gb_on", OS15FxChainOrder::SlotGross); bindApp(appShp, AppShp, "shp_on", OS15FxChainOrder::SlotShaper);
        bindApp(appSat, AppSat, "sat_on", OS15FxChainOrder::SlotSat); bindApp(appBit, AppBit, "bit_on", OS15FxChainOrder::SlotBit);
        bindApp(appDel, AppDel, "del_on", OS15FxChainOrder::SlotDelay);
        bindApp(appGoogol, AppGoogol); bindApp(appCandy, AppCandy); bindApp(appTagPad, AppTagPad); bindApp(appPresets, AppPresets);
        bindApp(appFlappy, AppFlappy); bindApp(appSnake, AppSnake); bindApp(appSubway, AppSubway);
        bindApp(appCarPlay, AppCarPlay); bindApp(appMaps, AppMaps); bindApp(appWeather, AppWeather); bindApp(appCamera, AppCamera);
        bindApp(appIMessage, AppIMessage); bindApp(appStandBy, AppStandBy);
        bindApp(appCalc, AppCalc); bindApp(appClock, AppClock); bindApp(appNotes, AppNotes); bindApp(appScreenTime, AppScreenTime);
        bindApp(appVoiceMemos, AppVoiceMemos); bindApp(appFindMy, AppFindMy); bindApp(appPorkzam, AppPorkzam);
        bindApp(appFaceID, AppFaceID); bindApp(appAirDrop, AppAirDrop); bindApp(appStocks, AppStocks); bindApp(appDogs, AppDogs);

        homeBarBtn.setButtonText(""); homeBarBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.85f));
        homeBarBtn.onClick = [this]
        {
            if (screen == Home && !showSwitcher) { showSwitcher = true; appSwitcher.refreshActive(); updateVisibility(); return; }
            proc.phoneSfx.ringtoneOn.store(false); showControlCenter = false; showQuickFx = false; showHeyPorki = false; showSwitcher = false; showSpotlight = false; setScreen(Home);
        };
        addChildComponent(homeBarBtn);

        for (auto* c : std::initializer_list<juce::Component*>{
            &instaHub, &trapQ4, &googolApp, &subwayApp, &rvoxApp, &ozoneApp, &halfApp, &superApp,
            &ottApp, &rc20App, &grossApp, &tagPadApp, &candyCam, &flappyGame, &snakeGame,
            &carPlayApp, &mapsApp, &weatherApp, &cameraApp, &iMessageApp, &appStoreApp, &standByApp,
            &calcApp, &clockApp, &notesApp, &screenTimeApp,
            &voiceMemosApp, &findMyApp, &porkzamApp, &faceIdApp, &airDropApp, &walletApp, &stocksApp, &pawHouseApp })
            addChildComponent(*c);

        // Call & Legacy Controls
        callerNameEditor.setText(proc.callerName); callerNameEditor.setJustification(juce::Justification::centred);
        callerNameEditor.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        callerNameEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        callerNameEditor.onTextChange = [this] { proc.callerName = callerNameEditor.getText(); };
        addChildComponent(callerNameEditor);

        choosePhotoBtn.setButtonText("Photo"); choosePhotoBtn.onClick = [this] { openPhotoChooser(false); }; addChildComponent(choosePhotoBtn);
        ringBtn.setButtonText("Ring: OFF"); ringBtn.onClick = [this] { bool n = !proc.phoneSfx.ringtoneOn.load(); proc.phoneSfx.ringtoneOn.store(n); ringBtn.setButtonText(n ? "Ring: ON" : "Ring: OFF"); }; addChildComponent(ringBtn);
        voicemailBtn.setButtonText("Voicemail"); voicemailBtn.onClick = [this] { proc.phoneSfx.trigger(PhoneSfxSynth::Voicemail); }; addChildComponent(voicemailBtn);
        keypadOpenBtn.setButtonText("Keypad"); keypadOpenBtn.onClick = [this] { cheatStatus.clear(); setScreen(CallKeypad); }; addChildComponent(keypadOpenBtn);

        const char* digits[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#" };
        const char* subs[12]   = { "", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", "" };
        for (int i = 0; i < 12; ++i)
        {
            dtmfKeys[i].setup(digits[i], subs[i]);
            dtmfKeys[i].onClick = [this, i, d = juce::String(digits[i])] { proc.phoneSfx.triggerDtmf(i); cheatStatus.clear(); if (dialedNumber.length() < 14) dialedNumber += d; repaint(); };
            addChildComponent(dtmfKeys[i]);
        }
        keypadClearBtn.setButtonText("Clear"); keypadClearBtn.onClick = [this] { dialedNumber.clear(); cheatStatus.clear(); repaint(); }; addChildComponent(keypadClearBtn);
        keypadBackBtn.setButtonText("Back"); keypadBackBtn.onClick = [this] { setScreen(CallIncoming); }; addChildComponent(keypadBackBtn);
        keypadCallBtn.onClick = [this] { auto msg = proc.tryCheatCode(dialedNumber); if (msg.isNotEmpty()) { cheatStatus = msg; dialedNumber.clear(); instaReels.syncFromPersistentState(); repaint(); } else { proc.phoneSfx.trigger(PhoneSfxSynth::Answer); setScreen(CallAnswered); } }; addChildComponent(keypadCallBtn);
        answerBtn.onClick = [this] { proc.phoneSfx.ringtoneOn.store(false); proc.phoneSfx.trigger(PhoneSfxSynth::Answer); setScreen(CallAnswered); }; addChildComponent(answerBtn);
        declineBtn.onClick = [this] { proc.phoneSfx.ringtoneOn.store(false); proc.phoneSfx.trigger(PhoneSfxSynth::Decline); setScreen(CallDeclined); }; addChildComponent(declineBtn);
        hangUpBtn.onClick = [this] { proc.phoneSfx.trigger(PhoneSfxSynth::HangUp); setScreen(CallIncoming); }; addChildComponent(hangUpBtn);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accent)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag); s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            s.setColour(juce::Slider::rotarySliderFillColourId, accent); addChildComponent(s);
            l.setText(name, juce::dontSendNotification); l.setJustificationType(juce::Justification::centred);
            l.setFont(juce::FontOptions(11.5f, juce::Font::bold)); l.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1)); addChildComponent(l);
        };

        setupKnob(wetSlider, wetLabel, "WET", juce::Colour(0xff22c55e)); setupKnob(drySlider, dryLabel, "DRY", juce::Colour(0xffef4444));
        setupKnob(sizeSlider, sizeLabel, "SIZE", juce::Colour(0xff38bdf8)); setupKnob(dampSlider, dampLabel, "DAMP", juce::Colour(0xff38bdf8));
        setupKnob(widthSlider, widthLabel, "WIDTH", juce::Colour(0xff38bdf8)); phoneFxToggle.setButtonText("Phone Line FX"); addChildComponent(phoneFxToggle);
        satOnToggle.setButtonText("Enable DeepFry"); addChildComponent(satOnToggle); satModeBox.addItemList({ "Tape", "Tube", "Fuzz" }, 1); addChildComponent(satModeBox);
        setupKnob(satDriveSlider, satDriveLabel, "DRIVE", juce::Colour(0xfff97316)); setupKnob(satMixSlider, satMixLabel, "MIX", juce::Colour(0xfff97316));
        bitOnToggle.setButtonText("Enable PotatoFi"); addChildComponent(bitOnToggle);
        setupKnob(bitDepthSlider, bitDepthLabel, "BITS", juce::Colour(0xffa855f7)); setupKnob(bitRateSlider, bitRateLabel, "DOWNSAMPLE", juce::Colour(0xffa855f7)); setupKnob(bitMixSlider, bitMixLabel, "MIX", juce::Colour(0xffa855f7));
        delOnToggle.setButtonText("Enable EchoGram"); addChildComponent(delOnToggle); delPpToggle.setButtonText("Ping-Pong"); addChildComponent(delPpToggle);
        setupKnob(delTimeSlider, delTimeLabel, "TIME (ms)", juce::Colour(0xff818cf8)); setupKnob(delFbSlider, delFbLabel, "FEEDBACK", juce::Colour(0xff818cf8)); setupKnob(delMixSlider, delMixLabel, "MIX", juce::Colour(0xff818cf8));
        shpOnToggle.setButtonText("Enable BeatBender"); addChildComponent(shpOnToggle); addChildComponent(shaperGraph);
        shpPresetBox.addItemList({ "Sidechain Pump", "Trance Gate", "1/8 Chop", "Reverse Swell", "Stutter", "Flat" }, 1);
        shpPresetBox.setSelectedId(1, juce::dontSendNotification); shpPresetBox.onChange = [this] { proc.loadShaperPreset(shpPresetBox.getSelectedId() - 1); shaperGraph.repaint(); };
        addChildComponent(shpPresetBox); shpRateBox.addItemList({ "1 Bar", "1/2 Note", "1/4 Note", "1/8 Note" }, 1); addChildComponent(shpRateBox);
        setupKnob(shpMixSlider, shpMixLabel, "MIX", juce::Colour(0xfff472b6));
        candyModeBox.addItemList({ "Oscilloscope", "Vectorscope", "Neon Spectrum", "Peak Meter" }, 1);
        candyModeBox.setSelectedId(1, juce::dontSendNotification); candyModeBox.onChange = [this] { candyCam.mode = candyModeBox.getSelectedId() - 1; candyCam.repaint(); };
        addChildComponent(candyModeBox);

        const juce::String pNames[6] = { "Init (Clean)", "John Pork Calling", "Max Doomscroll + OTT", "HalfTime Space Cloud", "R-Pork Vocal Chain", "Retro-20 Tape Crush" };
        for (int i = 0; i < 6; ++i)
        {
            factoryPresetBtns[i].setButtonText(pNames[i]); factoryPresetBtns[i].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
            factoryPresetBtns[i].onClick = [this, i] { proc.applyFactoryPreset(i); presetStatusLbl.setText("Loaded: " + factoryPresetBtns[i].getButtonText(), juce::dontSendNotification); };
            addChildComponent(factoryPresetBtns[i]);
        }
        savePresetBtn.setButtonText("Save .pvpreset"); savePresetBtn.onClick = [this] { savePresetToFile(); }; addChildComponent(savePresetBtn);
        loadPresetBtn.setButtonText("Load .pvpreset"); loadPresetBtn.onClick = [this] { loadPresetFromFile(); }; addChildComponent(loadPresetBtn);
        presetStatusLbl.setJustificationType(juce::Justification::centred); addChildComponent(presetStatusLbl);

        bypassToggle.setButtonText("Airplane Mode (Bypass)"); addChildComponent(bypassToggle);
        setupKnob(masterSlider, masterLabel, "MASTER (dB)", juce::Colour(0xff38bdf8));
        wallpaperBox.addItemList({ "Midnight", "Sunset", "Cyberpunk", "Emerald", "Vaporwave", "Custom Image" }, 1);
        wallpaperBox.setSelectedId(proc.wallpaperIdx + 1, juce::dontSendNotification);
        wallpaperBox.onChange = [this] { proc.wallpaperIdx = wallpaperBox.getSelectedId() - 1; repaint(); };
        addChildComponent(wallpaperBox);
        loadWallpaperBtn.setButtonText("Choose Custom Wallpaper"); loadWallpaperBtn.onClick = [this] { openPhotoChooser(true); }; addChildComponent(loadWallpaperBtn);
        titaniumBox.addItemList({ "Natural Titanium", "Black Titanium", "Desert Titanium", "Blue Titanium" }, 1);
        titaniumBox.setSelectedId(proc.titaniumFinish + 1, juce::dontSendNotification);
        titaniumBox.onChange = [this] { proc.titaniumFinish = titaniumBox.getSelectedId() - 1; repaint(); };
        addChildComponent(titaniumBox);

        bootSoundBtn.setButtonText(proc.bootChime.enabled.load() ? "Boot Chime: ON" : "Boot Chime: OFF");
        bootSoundBtn.onClick = [this]
        {
            const bool n = !proc.bootChime.enabled.load();
            proc.bootChime.enabled.store(n);
            bootSoundBtn.setButtonText(n ? "Boot Chime: ON" : "Boot Chime: OFF");
            if (n) proc.bootChime.trigger();
        };
        addChildComponent(bootSoundBtn);

        jailbreakBtn.setButtonText("Jailbreak Mode (200% DSP + iOS 6)"); jailbreakBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7c3aed));
        jailbreakBtn.onClick = [this] { const bool n = !proc.os14State.jailbreakOn.load(); proc.os14State.jailbreakOn.store(n); proc.os14State.pushBanner("CYDIA JAILBREAK", n ? "JAILBREAK ENABLED!" : "Stock OS 18", n ? "200% DSP & iOS 6 Gloss Active" : "Standard limits restored."); layoutHomeIcons(); repaint(); }; addChildComponent(jailbreakBtn);
        shakeBtn.setButtonText("Shake to Randomize FX"); shakeBtn.onClick = [this] { proc.randomizeChain(); repaint(); }; addChildComponent(shakeBtn);
        screenshotBtn.setButtonText("Screenshot -> Preset PNG"); screenshotBtn.onClick = [this] { takeScreenshotPreset(); repaint(); }; addChildComponent(screenshotBtn);
        rebootPhoneBtn.setButtonText("Reboot Phone (Reset All FX)"); rebootPhoneBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626)); rebootPhoneBtn.onClick = [this] { triggerReboot(); }; addChildComponent(rebootPhoneBtn);

        addChildComponent(quickFxDrawer); addChildComponent(controlCenter); addChildComponent(heyPorkiBar);
        addChildComponent(homeDogOverlay); addChildComponent(homeWidgetStack); addChildComponent(appSwitcher); addChildComponent(spotlightSearch);

        bypassAtt = std::make_unique<ButtonAtt>(proc.apvts, "bypass", bypassToggle); masterAtt = std::make_unique<SliderAtt>(proc.apvts, "master_db", masterSlider);
        wetAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_wet", wetSlider); dryAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_dry", drySlider);
        sizeAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_size", sizeSlider); dampAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_damp", dampSlider);
        widthAtt = std::make_unique<SliderAtt>(proc.apvts, "rev_width", widthSlider); phoneFxAtt = std::make_unique<ButtonAtt>(proc.apvts, "phone_fx", phoneFxToggle);
        satOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "sat_on", satOnToggle); satDriveAtt = std::make_unique<SliderAtt>(proc.apvts, "sat_drive", satDriveSlider);
        satMixAtt = std::make_unique<SliderAtt>(proc.apvts, "sat_mix", satMixSlider); satModeAtt = std::make_unique<ComboAtt>(proc.apvts, "sat_mode", satModeBox);
        bitOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "bit_on", bitOnToggle); bitDepthAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_depth", bitDepthSlider);
        bitRateAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_rate", bitRateSlider); bitMixAtt = std::make_unique<SliderAtt>(proc.apvts, "bit_mix", bitMixSlider);
        delOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "del_on", delOnToggle); delPpAtt = std::make_unique<ButtonAtt>(proc.apvts, "del_pp", delPpToggle);
        delTimeAtt = std::make_unique<SliderAtt>(proc.apvts, "del_time", delTimeSlider); delFbAtt = std::make_unique<SliderAtt>(proc.apvts, "del_fb", delFbSlider);
        delMixAtt = std::make_unique<SliderAtt>(proc.apvts, "del_mix", delMixSlider);
        shpOnAtt = std::make_unique<ButtonAtt>(proc.apvts, "shp_on", shpOnToggle); shpRateAtt = std::make_unique<ComboAtt>(proc.apvts, "shp_rate", shpRateBox);
        shpMixAtt = std::make_unique<SliderAtt>(proc.apvts, "shp_mix", shpMixSlider);

        isRebooting = false; bootProgress = 0.0f;
        proc.bootChime.trigger();
        setScreen(Booting);
        // 30 Hz UI timer (50% fewer FL Studio GUI ticks!)
        startTimerHz(30);
    }

    ~PhoneVerbAudioProcessorEditor() override
    {
        proc.analyzerNeeded.store(false, std::memory_order_relaxed);
        instaHub.setAppActive(false); subwayApp.setAppActive(false); googolApp.setAppActive(false);
        setLookAndFeel(nullptr);
    }

    bool isLandscape() const
    {
        if (isLocked || screen == Booting || proc.os14State.rotationLock.load()) return false;
        return screen == AppEQ || screen == AppCarPlay || screen == AppCandy || screen == AppStandBy
            || (screen == AppGoogol && googolApp.isLandscapeRequested());
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (screen == Booting || isLocked) return;
        if (!isLandscape() && juce::Rectangle<float>(getWidth() * 0.5f - 76.0f, 14.0f, 152.0f, 34.0f).contains(e.position))
        { showQuickFx = !showQuickFx; showControlCenter = false; showHeyPorki = false; showSwitcher = false; showSpotlight = false; quickFxDrawer.refreshColors(); updateVisibility(); return; }
        if (!isLandscape() && juce::Rectangle<float>(getWidth() - 110.0f, 14.0f, 96.0f, 38.0f).contains(e.position))
        { showControlCenter = !showControlCenter; showQuickFx = false; showHeyPorki = false; showSwitcher = false; showSpotlight = false; controlCenter.syncLabels(); updateVisibility(); return; }
        if (e.mods.isRightButtonDown() && e.position.y > getHeight() - 48.0f)
        { showHeyPorki = !showHeyPorki; showControlCenter = false; showQuickFx = false; showSwitcher = false; showSpotlight = false; updateVisibility(); return; }
        if (screen == Home)
        {
            homeSwipeStartX = e.position.x; homeSwipeStartScroll = homeScrollX; homeSwipeActive = true;
            if (homeWidgetStack.getBounds().toFloat().contains(e.position))
            { homeSwipeActive = false; return; }
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (homeSwipeActive && screen == Home && !isLocked && totalHomePages > 1)
        {
            const float minX = -380.0f * static_cast<float>(totalHomePages - 1) - 40.0f;
            homeScrollX = juce::jlimit(minX, 40.0f, homeSwipeStartScroll + (e.position.x - homeSwipeStartX));
            layoutHomeIcons(); repaint();
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (homeSwipeActive && screen == Home && !isLocked)
        {
            homeSwipeActive = false;
            const float dx = e.position.x - homeSwipeStartX;
            if (dx < -45.0f) homePage = std::min(totalHomePages - 1, homePage + 1);
            else if (dx > 45.0f) homePage = std::max(0, homePage - 1);
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff050507));

        if (rotAnimProgress < 1.0f && rotSnapshot.isValid())
        {
            const float ease = 1.0f - std::pow(1.0f - rotAnimProgress, 3.0f);
            g.saveState();
            g.addTransform(juce::AffineTransform::rotation(rotStartAngle * (1.0f - ease), getWidth() * 0.5f, getHeight() * 0.5f));
            g.drawImage(rotSnapshot, getLocalBounds().toFloat(), juce::RectanglePlacement::centred);
            g.restoreState();
            return;
        }

        if (isLandscape())
        {
            auto phone = juce::Rectangle<float>(8.0f, 10.0f, getWidth() - 16.0f, getHeight() - 20.0f);
            OS18Hardware::drawTitaniumChassis(g, phone, proc.titaniumFinish, true);
            g.setColour(juce::Colour(0xff020306));
            g.fillRoundedRectangle(phone.getX() + 10.0f, phone.getCentreY() - 52.0f, 18.0f, 104.0f, 9.0f);
            g.setColour(juce::Colour(0xff1e3a8a)); g.fillEllipse(phone.getX() + 14.5f, phone.getCentreY() - 34.0f, 9.0f, 9.0f);
            g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.55f)); g.fillEllipse(phone.getX() + 16.5f, phone.getCentreY() - 32.0f, 3.0f, 3.0f);
            OS14Overlays::drawDurability(g, phone, proc.os14State);
            return;
        }

        auto phone = juce::Rectangle<float>(10.0f, 8.0f, getWidth() - 20.0f, getHeight() - 16.0f);
        OS18Hardware::drawTitaniumChassis(g, phone, proc.titaniumFinish, false);
        auto screenRect = phone.reduced(8.5f);

        if (screen == Booting) { OS18Hardware::drawCinemaBootScreen(g, screenRect, bootProgress, isRebooting); return; }

        if (isLocked)
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b1224), screenRect.getTopLeft(), juce::Colour(0xff030408), screenRect.getBottomRight(), false));
            g.fillRoundedRectangle(screenRect, 40.0f);
            OS18Hardware::drawDynamicIsland(g, screenRect, 0, proc.getActiveAbSlot(), 0.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(68.0f, juce::Font::bold));
            g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), screenRect.withTrimmedTop(96.0f).removeFromTop(78.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            g.drawText("AIRPLANE MODE  •  CLICK SIDE POWER TO WAKE", screenRect.withTrimmedTop(182.0f).removeFromTop(22.0f).toNearestInt(), juce::Justification::centred);
            return;
        }

        if (screen == Home)
        {
            if (proc.wallpaperIdx == 5 && customWallpaper.isValid())
            {
                juce::Path clip; clip.addRoundedRectangle(screenRect, 40.0f);
                g.saveState(); g.reduceClipRegion(clip);
                g.drawImage(customWallpaper, screenRect, juce::RectanglePlacement::fillDestination);
                g.restoreState();
            }
            else
            {
                const juce::Colour c1s[5] = { juce::Colour(0xff1e1b4b), juce::Colour(0xff7c2d12), juce::Colour(0xff3b0764), juce::Colour(0xff064e3b), juce::Colour(0xff831843) };
                const juce::Colour c2s[5] = { juce::Colour(0xff0a0f1f), juce::Colour(0xffbe185d), juce::Colour(0xff0e7490), juce::Colour(0xff0a1220), juce::Colour(0xff312e81) };
                int idx = juce::jlimit(0, 4, proc.wallpaperIdx);
                juce::ColourGradient bg(proc.os14State.jailbreakOn.load() ? juce::Colour(0xff334155) : c1s[idx], screenRect.getTopLeft(),
                                        c2s[idx], screenRect.getBottomRight(), false);
                bg.addColour(0.45, c1s[idx].brighter(0.18f).interpolatedWith(c2s[idx], 0.35f));
                g.setGradientFill(bg);
                g.fillRoundedRectangle(screenRect, 40.0f);

                juce::Path clip; clip.addRoundedRectangle(screenRect, 40.0f);
                g.saveState(); g.reduceClipRegion(clip);
                g.setGradientFill(juce::ColourGradient(juce::Colour(0x3338bdf8), screenRect.getX() + 70.0f, screenRect.getY() + 210.0f,
                                                       juce::Colours::transparentBlack, screenRect.getX() + 250.0f, screenRect.getY() + 360.0f, true));
                g.fillRect(screenRect);
                g.setGradientFill(juce::ColourGradient(juce::Colour(0x28f472b6), screenRect.getRight() - 60.0f, screenRect.getBottom() - 220.0f,
                                                       juce::Colours::transparentBlack, screenRect.getX() + 80.0f, screenRect.getBottom() - 40.0f, true));
                g.fillRect(screenRect);
                g.restoreState();
            }
        }
        else
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff111622), screenRect.getTopLeft(), juce::Colour(0xff07090f), screenRect.getBottomRight(), false));
            g.fillRoundedRectangle(screenRect, 40.0f);
        }

        const float livePk = std::max(proc.peakL.load(), proc.peakR.load());
        OS18Hardware::drawDynamicIsland(g, screenRect, quickFxDrawer.countActiveFx(), proc.getActiveAbSlot(), livePk);
        OS18Hardware::drawStatusBar(g, screenRect, proc.os14State.cellBars.load(), proc.os14State.batteryPct.load(), proc.os14State.isCharging.load());

        if (screen == Home)
        {
            const float dotY = 610.0f, dcx = getWidth() * 0.5f;
            const float startX = dcx - (totalHomePages - 1) * 7.0f - 3.5f;
            for (int p = 0; p < totalHomePages; ++p)
            {
                g.setColour(juce::Colours::white.withAlpha(homePage == p ? 0.95f : 0.30f));
                g.fillEllipse(startX + p * 14.0f, dotY, 7.0f, 7.0f);
            }
            // Liquid Glass Frosted Home Dock
            OS14Glass::fillGlassPanel(g, juce::Rectangle<float>(24.0f, getHeight() - 144.0f, getWidth() - 48.0f, 96.0f),
                                      28.0f, juce::Colour(0xff1e293b), 0.34f);
        }
        else if (screen == SplitBrainrot) drawHeader(g, "SPLIT-SCREEN (SUBWAY + OVERPORK)");
        else if (screen == AppSettings)   drawHeader(g, "iSettings (OS 18 Titanium)");
        else if (screen == AppSat)        OS18FxFaceplates::drawHardwareChassis(g, { 26.0f, 56.0f, getWidth() - 52.0f, getHeight() - 104.0f }, "DEEPFRY ANALOG", "CLASS-A TUBE / TAPE / FUZZ PREAMP", juce::Colour(0xfff97316), livePk, true);
        else if (screen == AppBit)        OS18FxFaceplates::drawHardwareChassis(g, { 26.0f, 56.0f, getWidth() - 52.0f, getHeight() - 104.0f }, "POTATOFI 1200", "VINTAGE 8-BIT DAC & SAMPLE CRUSHER", juce::Colour(0xffa855f7), livePk, false);
        else if (screen == AppDel)        OS18FxFaceplates::drawHardwareChassis(g, { 26.0f, 56.0f, getWidth() - 52.0f, getHeight() - 104.0f }, "ECHOGRAM RE-201", "STEREO PING-PONG TAPE DELAY", juce::Colour(0xff818cf8), livePk, false);
        else if (screen == AppShp)        OS18FxFaceplates::drawHardwareChassis(g, { 26.0f, 56.0f, getWidth() - 52.0f, getHeight() - 104.0f }, "BEATBENDER PRO", "TEMPO-SYNCED ENVELOPE SHAPER", juce::Colour(0xfff472b6), livePk, false);
        else if (screen == AppPresets)    drawHeader(g, "CloudVault Studio Presets");
        else if (screen == AppFlappy)     drawHeader(g, "FlappyPork Pro");
        else if (screen == AppSnake)      drawHeader(g, "PorkSnake Neon");

        OS14Overlays::drawDurability(g, phone, proc.os14State);
        OS14Overlays::drawBanner(g, phone, proc.os14State);
    }

    void resized() override
    {
        if (isLandscape())
        {
            sidePowerBtn.setBounds(200, 3, 86, 8);
            sideSilentBtn.setBounds(0, 0, 0, 0); sideVolUpBtn.setBounds(0, 0, 0, 0); sideVolDownBtn.setBounds(0, 0, 0, 0);
            homeBarBtn.setBounds(getWidth() / 2 - 75, getHeight() - 22, 150, 5);
            const auto landBounds = juce::Rectangle<int>(38, 22, getWidth() - 62, getHeight() - 50);
            trapQ4.setBounds(landBounds); carPlayApp.setBounds(landBounds);
            candyCam.setBounds(landBounds); standByApp.setBounds(landBounds); googolApp.setBounds(landBounds);
            return;
        }

        sidePowerBtn.setBounds(getWidth() - 10, 200, 9, 86);
        sideSilentBtn.setBounds(4, 130, 8, 34); sideVolUpBtn.setBounds(4, 185, 8, 56); sideVolDownBtn.setBounds(4, 255, 8, 56);
        homeBarBtn.setBounds(getWidth() / 2 - 65, getHeight() - 28, 130, 6);

        homeWidgetStack.setBounds(30, 56, getWidth() - 60, 82);
        homeDogOverlay.setBounds(24, getHeight() - 232, getWidth() - 48, 84);
        const int bw = 108;
        jiggleToggleBtn.setBounds(34, 144, bw, 24);
        searchBtn.setBounds(34 + bw + 7, 144, bw, 24);
        switcherBtn.setBounds(34 + (bw + 7) * 2, 144, bw, 24);
        layoutHomeIcons();

        const auto appBounds = juce::Rectangle<int>(26, 56, getWidth() - 52, getHeight() - 104);
        const auto replicaBounds = appBounds.withTrimmedTop(24).withTrimmedBottom(20);

        if (screen == SplitBrainrot)
        {
            subwayApp.setBounds(26, 92, getWidth() - 52, 305);
            ottApp.setBounds(26, 405, getWidth() - 52, getHeight() - 455);
        }
        else
        {
            for (auto* c : std::initializer_list<juce::Component*>{
                &instaHub, &googolApp, &subwayApp, &carPlayApp, &mapsApp, &weatherApp, &cameraApp,
                &iMessageApp, &appStoreApp, &standByApp, &calcApp, &clockApp, &notesApp, &screenTimeApp,
                &voiceMemosApp, &findMyApp, &porkzamApp, &faceIdApp, &airDropApp, &walletApp, &stocksApp, &pawHouseApp })
                c->setBounds(appBounds);
            for (auto* c : std::initializer_list<juce::Component*>{ &rvoxApp, &ozoneApp, &halfApp, &superApp, &ottApp, &rc20App, &grossApp, &tagPadApp })
                c->setBounds(replicaBounds);
        }

        quickFxDrawer.setBounds(26, 48, getWidth() - 52, 266);
        controlCenter.setBounds(26, 48, getWidth() - 52, 456);
        heyPorkiBar.setBounds(26, getHeight() - 156, getWidth() - 52, 108);
        appSwitcher.setBounds(26, 56, getWidth() - 52, 460);
        spotlightSearch.setBounds(26, 56, getWidth() - 52, 326);

        callerNameEditor.setBounds(44, 325, getWidth() - 88, 36);
        choosePhotoBtn.setBounds(42, 380, 74, 32); ringBtn.setBounds(122, 380, 82, 32);
        voicemailBtn.setBounds(210, 380, 78, 32); keypadOpenBtn.setBounds(294, 380, 70, 32);
        answerBtn.setBounds(72, 540, 92, 88); declineBtn.setBounds(242, 540, 92, 88);
        for (int i = 0; i < 12; ++i) dtmfKeys[i].setBounds(66 + (i % 3) * 96, 185 + (i / 3) * 86, 82, 82);
        keypadBackBtn.setBounds(58, 565, 76, 36); keypadCallBtn.setBounds(getWidth() / 2 - 46, 540, 92, 88); keypadClearBtn.setBounds(getWidth() - 134, 565, 76, 36);

        wetLabel.setBounds(143, 210, 120, 20); wetSlider.setBounds(128, 230, 150, 150);
        sizeLabel.setBounds(40, 405, 100, 20); sizeSlider.setBounds(40, 425, 100, 100); dampLabel.setBounds(153, 405, 100, 20); dampSlider.setBounds(153, 425, 100, 100); widthLabel.setBounds(266, 405, 100, 20); widthSlider.setBounds(266, 425, 100, 100);
        dryLabel.setBounds(143, 220, 120, 20); drySlider.setBounds(128, 240, 150, 150); phoneFxToggle.setBounds(115, 435, 190, 32); hangUpBtn.setBounds(getWidth() / 2 - 46, 550, 92, 88);
        satOnToggle.setBounds(120, 110, 180, 28); satModeBox.setBounds(128, 155, 150, 32);
        satDriveLabel.setBounds(50, 235, 130, 20); satDriveSlider.setBounds(50, 260, 130, 130); satMixLabel.setBounds(226, 235, 130, 20); satMixSlider.setBounds(226, 260, 130, 130);
        bitOnToggle.setBounds(120, 110, 180, 28);
        bitDepthLabel.setBounds(50, 190, 130, 20); bitDepthSlider.setBounds(50, 215, 130, 130); bitRateLabel.setBounds(226, 190, 130, 20); bitRateSlider.setBounds(226, 215, 130, 130); bitMixLabel.setBounds(138, 380, 130, 20); bitMixSlider.setBounds(138, 405, 130, 130);
        delOnToggle.setBounds(115, 110, 190, 28); delPpToggle.setBounds(138, 145, 150, 28);
        delTimeLabel.setBounds(50, 205, 130, 20); delTimeSlider.setBounds(50, 230, 130, 130); delFbLabel.setBounds(226, 205, 130, 20); delFbSlider.setBounds(226, 230, 130, 130); delMixLabel.setBounds(138, 395, 130, 20); delMixSlider.setBounds(138, 420, 130, 130);
        shpOnToggle.setBounds(110, 108, 200, 28); shaperGraph.setBounds(36, 146, getWidth() - 72, 210);
        shpPresetBox.setBounds(38, 372, 175, 32); shpRateBox.setBounds(230, 372, 134, 32); shpMixLabel.setBounds(138, 430, 130, 20); shpMixSlider.setBounds(138, 452, 130, 130);
        candyModeBox.setBounds(93, 112, 220, 32); candyCam.setBounds(36, 160, getWidth() - 72, 450);
        for (int i = 0; i < 6; ++i) factoryPresetBtns[i].setBounds(48, 120 + i * 54, getWidth() - 96, 42);
        savePresetBtn.setBounds(48, 470, 146, 44); loadPresetBtn.setBounds(212, 470, 146, 44); presetStatusLbl.setBounds(30, 535, getWidth() - 60, 26);

        bypassToggle.setBounds(78, 104, 250, 28); masterLabel.setBounds(138, 142, 130, 18); masterSlider.setBounds(138, 162, 130, 120);
        wallpaperBox.setBounds(78, 286, 250, 30); loadWallpaperBtn.setBounds(78, 322, 250, 30);
        titaniumBox.setBounds(78, 358, 250, 30);  bootSoundBtn.setBounds(78, 394, 250, 30);
        jailbreakBtn.setBounds(78, 430, 250, 32); shakeBtn.setBounds(78, 468, 250, 30);
        screenshotBtn.setBounds(78, 504, 250, 30); rebootPhoneBtn.setBounds(78, 542, 250, 38);
        flappyGame.setBounds(30, 105, getWidth() - 60, getHeight() - 165); snakeGame.setBounds(30, 105, getWidth() - 60, getHeight() - 165);
    }

private:
    static bool isStockApp(Screen s)
    {
        return s == CallIncoming || s == AppInsta || s == AppStore || s == AppSettings
            || s == AppEQ || s == AppGoogol || s == AppWallet || s == AppStocks || s == AppDogs || s == AppOTT || s == AppSat;
    }

    bool isAppInstalled(Screen s) const
    {
        if (isStockApp(s)) return true;
        const int bit = static_cast<int>(s);
        if (bit < 0 || bit >= 63) return true;
        return (proc.installedAppsMask & (uint64_t(1) << bit)) != 0;
    }

    void setAppInstalled(Screen s, bool inst)
    {
        const int bit = static_cast<int>(s);
        if (bit < 0 || bit >= 63) return;
        if (inst) proc.installedAppsMask |= (uint64_t(1) << bit);
        else if (!isStockApp(s)) proc.installedAppsMask &= ~(uint64_t(1) << bit);
        layoutHomeIcons();
        repaint();
    }

    void resetStockApps()
    {
        proc.installedAppsMask = 0;
        for (int s = 0; s <= static_cast<int>(AppDogs); ++s)
            if (isStockApp(static_cast<Screen>(s)))
                proc.installedAppsMask |= (uint64_t(1) << s);
        homePage = 0; homeScrollX = 0.0f;
        layoutHomeIcons();
        repaint();
    }

    void installAllApps()
    {
        for (int s = 0; s <= static_cast<int>(AppDogs); ++s)
            proc.installedAppsMask |= (uint64_t(1) << s);
        layoutHomeIcons();
        repaint();
    }

    static std::vector<OS16AppStoreApp::AppListing> buildStoreCatalog()
    {
        return {
            // 0 = Studio FX
            { AppEQ,         "TrapQ4",      "Pro-Q 4 8-Band Dynamic EQ",         0, true  },
            { AppOTT,        "OverPork",    "Xfer OTT 3-Band Compressor",        0, true  },
            { AppSat,        "DeepFry",     "Tape / Tube / Fuzz Saturator",      0, true  },
            { AppRVox,       "R-Pork",      "Waves R-Vox Vocal Compressor",      0, false },
            { AppOzone,      "iMaster",     "Ozone Maximizer & Stereo Imager",   0, false },
            { AppHalf,       "HalfBaked",   "Cableguys HalfTime Slowdown",       0, false },
            { AppSuper,      "SuperPork",   "Valhalla Supermassive Reverb",      0, false },
            { AppRC20,       "Retro-20",    "RC-20 VHS Tape & Wobble",           0, false },
            { AppGross,      "GrossPork",   "FL Studio Gross Beat Gate/Time",    0, false },
            { AppShp,        "BeatBender",  "Drawable ShaperBox LFO",            0, false },
            { AppBit,        "PotatoFi",    "Lo-Fi 8-Bit Bitcrusher",            0, false },
            { AppDel,        "EchoGram",    "Ping-Pong Tempo Delay",             0, false },
            // 1 = Living OS
            { AppWallet,     "Wallet",      "Tap-To-Pay Master Bus Cards",       1, true  },
            { AppStocks,     "Stocks",      "Live LUFS & 808 Candlestick Chart", 1, true  },
            { AppDogs,       "PawHouse",    "40 Dog Breeds Walking on Home",     3, true  },
            { AppCarPlay,    "CarPlay",     "2006 Civic & Club Speaker Sims",    1, false },
            { AppMaps,       "Maps",        "3D Spatial & Doppler Panner",       1, false },
            { AppWeather,    "Weather",     "Rain / Blizzard / Heatwave FX",     1, false },
            { AppCamera,     "Camera",      "Live Concert Phone Mic FX",         1, false },
            { AppIMessage,   "iMessage",    "Emoji-To-FX Studio Group Chat",     1, false },
            { AppStandBy,    "StandBy",     "Widescreen Peak & Clock Monitor",   1, false },
            // 2 = AI & Pro Tools
            { AppVoiceMemos, "VoiceMemo",   "2/4/8-Bar Looper & Resampler",      2, false },
            { AppFindMy,     "FindMy",      "Resonance Hunter -> TrapQ4 Notch",  2, false },
            { AppPorkzam,    "Porkzam",     "Instant Key, Scale & BPM Detector", 2, false },
            { AppFaceID,     "AudioID",     "Auto-Mix Vocal / 808 / Drums",      2, false },
            { AppAirDrop,    "AirDrop",     "Cross-Track Preset Beam & Duck",    2, false },
            // 3 = Arcade & Utilities
            { AppTagPad,     "TagPad",      "MPC 3x3 Producer Tag Sampler",      3, false },
            { AppCandy,      "CandyCam",    "Wave Candy Oscilloscope & FFT",     3, false },
            { AppPresets,    "CloudVault",  "Save & Load .pvpreset Files",       3, false },
            { AppCalc,       "Calc",        "BPM-to-ms & 808 Hz Tuner",          3, false },
            { AppClock,      "Clock",       "10-Min Beat Timer + Drop Alarm",    3, false },
            { AppNotes,      "Notes",       "Project Mix Notes (Auto-Saved)",    3, false },
            { AppScreenTime, "ScreenTime",  "Mixing vs. Brainrot Analytics",     3, false },
            { AppSubway,     "SubwaySurf",  "1-Hour Brainrot Runner",            3, false },
            { AppFlappy,     "FlappyPork",  "Classic Flappy Arcade",             3, false },
            { AppSnake,      "PorkSnake",   "Classic Neon Snake Arcade",         3, false },
            { AppGoogol,     "Googol",      "Live Google, YouTube & Video Web",  1, true  }
        };
    }

    static std::vector<OS16SpotlightSearch::Entry> buildSpotlightEntries()
    {
        std::vector<OS16SpotlightSearch::Entry> out = {
            { CallIncoming, "PorkCall",  "phone reverb call cheat keypad" },
            { AppInsta,     "InstaMix",  "instagram reels soundgoodizer" },
            { AppStore,     "AppStore",  "download install get presets" },
            { AppSettings,  "iSettings", "settings reboot jailbreak wallpaper" }
        };
        for (const auto& a : buildStoreCatalog())
            out.push_back({ a.id, a.name, a.desc });
        return out;
    }

    void handleJiggleTap(int slotId)
    {
        int pos = -1;
        for (int i = 0; i < OS15FxChainOrder::NumSlots; ++i)
            if (proc.fxOrder.getSlotAt(i) == slotId) { pos = i; break; }
        if (pos < 0) return;
        if (jiggleSelectedSlot < 0) jiggleSelectedSlot = pos;
        else if (jiggleSelectedSlot == pos) jiggleSelectedSlot = -1;
        else { proc.fxOrder.swapPositions(jiggleSelectedSlot, pos); jiggleSelectedSlot = -1; proc.os14State.pushBanner("DSP CHAIN UPDATED", "Swapped FX Order!", "Audio routing updated live in FL Studio."); }
        layoutHomeIcons(); repaint();
    }

    void triggerReboot()
    {
        proc.resetAllSoundsAndFx(); instaReels.resetUiAfterReboot(); googolApp.stopAndReset();
        ringBtn.setButtonText("Ring: OFF"); dialedNumber.clear(); cheatStatus.clear();
        jiggleMode = false; jiggleSelectedSlot = -1;
        homePage = 0; homeScrollX = 0.0f; isLocked = false; isRebooting = true; bootProgress = 0.0f;
        proc.bootChime.trigger();
        setScreen(Booting);
    }

    void takeScreenshotPreset()
    {
        auto snap = createComponentSnapshot(getLocalBounds());
        auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("TrapPhone").getChildFile("Screenshots");
        dir.createDirectory();
        auto stamp = juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
        juce::PNGImageFormat png;
        if (auto out = dir.getChildFile("TrapPhone_" + stamp + ".png").createOutputStream()) png.writeImageToStream(snap, *out);
        if (auto xml = proc.apvts.copyState().createXml()) xml->writeTo(dir.getChildFile("TrapPhone_" + stamp + ".pvpreset"));
        proc.os14State.pushBanner("SCREENSHOT SAVED", "PNG + Preset Exported!", "Saved to Documents\\TrapPhone\\Screenshots");
    }

    void layoutHomeIcons()
    {
        const int w = 78, h = 92, sx = 34, dx = 86;
        const bool jb = proc.os14State.jailbreakOn.load();

        // Hide all paged icons first
        for (auto* b : std::initializer_list<TrapIconButton*>{
            &appEq, &appRVox, &appOzone, &appHalf, &appSuper, &appOtt, &appRc20, &appGross, &appTagPad, &appShp,
            &appSat, &appBit, &appDel, &appCandy, &appPresets, &appSubway, &appFlappy, &appSnake, &appGoogol,
            &appCarPlay, &appMaps, &appWeather, &appCamera, &appIMessage, &appStandBy, &appCalc,
            &appClock, &appNotes, &appScreenTime, &appVoiceMemos, &appFindMy, &appPorkzam, &appFaceID, &appAirDrop, &appWallet, &appStocks, &appDogs })
            b->setVisible(false);

        const int fm = proc.os14State.focusMode.load();
        auto matchesFocus = [fm](Screen s) -> bool
        {
            if (fm == 0) return true;
            if (fm == 1) return s == AppEQ || s == AppRVox || s == AppDel || s == AppSuper || s == AppVoiceMemos || s == AppFaceID || s == AppWallet || s == AppStocks;
            if (fm == 2) return s == AppSat || s == AppOTT || s == AppEQ || s == AppOzone || s == AppCarPlay || s == AppCalc || s == AppStocks || s == AppWallet;
            if (fm == 3) return s == AppOzone || s == AppEQ || s == AppStocks || s == AppCarPlay || s == AppStandBy || s == AppWallet || s == AppCandy;
            if (fm == 4) return s == AppDogs || s == AppSubway || s == AppFlappy || s == AppSnake || s == AppGoogol || s == AppScreenTime || s == AppIMessage || s == AppTagPad;
            return true;
        };

        // Build packed list of currently installed (or Focus-Mode spotlighted) Home Screen apps
        std::vector<std::pair<TrapIconButton*, int>> installedGrid;
        for (int pos = 0; pos < OS15FxChainOrder::NumSlots; ++pos)
        {
            const int slotId = proc.fxOrder.getSlotAt(pos);
            const auto scr = fxSlotScreens[static_cast<size_t>(slotId)];
            if ((fm > 0 && matchesFocus(scr)) || (fm == 0 && isAppInstalled(scr)))
                if (auto* btn = fxSlotIcons[static_cast<size_t>(slotId)])
                    installedGrid.emplace_back(btn, pos + 1);
        }

        const std::pair<Screen, TrapIconButton*> extraApps[] = {
            { AppWallet, &appWallet }, { AppStocks, &appStocks }, { AppDogs, &appDogs }, { AppCarPlay, &appCarPlay }, { AppMaps, &appMaps }, { AppWeather, &appWeather },
            { AppCamera, &appCamera }, { AppVoiceMemos, &appVoiceMemos }, { AppFindMy, &appFindMy }, { AppPorkzam, &appPorkzam },
            { AppFaceID, &appFaceID }, { AppAirDrop, &appAirDrop }, { AppIMessage, &appIMessage }, { AppStandBy, &appStandBy },
            { AppCalc, &appCalc }, { AppClock, &appClock }, { AppNotes, &appNotes }, { AppScreenTime, &appScreenTime },
            { AppTagPad, &appTagPad }, { AppCandy, &appCandy }, { AppPresets, &appPresets }, { AppSubway, &appSubway },
            { AppFlappy, &appFlappy }, { AppSnake, &appSnake }, { AppGoogol, &appGoogol }
        };
        for (const auto& ea : extraApps)
            if ((fm > 0 && matchesFocus(ea.first)) || (fm == 0 && isAppInstalled(ea.first)))
                installedGrid.emplace_back(ea.second, -1);

        totalHomePages = std::max(1, (static_cast<int>(installedGrid.size()) + 11) / 12);
        homePage = juce::jlimit(0, totalHomePages - 1, homePage);

        const int p0 = static_cast<int>(std::round(homeScrollX));
        for (int i = 0; i < static_cast<int>(installedGrid.size()); ++i)
        {
            auto* c = installedGrid[static_cast<size_t>(i)].first;
            const int chainPos = installedGrid[static_cast<size_t>(i)].second;
            const int page = i / 12, inPage = i % 12;
            const int x = sx + (inPage % 4) * dx + p0 + page * 380;
            const int y = 178 + (inPage / 4) * 108;

            c->retroSkin = jb; c->jiggleMode = jiggleMode; c->chainIndex = chainPos;
            c->jigglePicked = (jiggleMode && chainPos > 0 && (chainPos - 1) == jiggleSelectedSlot);
            c->setBounds(x, y, w, h);

            const float dist = std::abs(static_cast<float>(x + w / 2) - getWidth() * 0.5f);
            const float alpha = juce::jlimit(0.0f, 1.0f, 1.55f - (dist / 170.0f));
            c->setAlpha(alpha);
            c->setVisible(!isLocked && screen == Home && alpha > 0.04f);
        }

        // Pinned 4-App Stock Dock: PorkCall, InstaMix, AppStore, iSettings
        const int dockY = getHeight() - 138;
        appPhone.retroSkin = jb; appInsta.retroSkin = jb; appStore.retroSkin = jb; appSettings.retroSkin = jb;
        appPhone.setBounds(sx, dockY, w, h);
        appInsta.setBounds(sx + dx, dockY, w, h);
        appStore.setBounds(sx + dx * 2, dockY, w, h);
        appSettings.setBounds(sx + dx * 3, dockY, w, h);
    }

    void drawHeader(juce::Graphics& g, const juce::String& title)
    {
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(17.5f, juce::Font::bold));
        g.drawText(title, 28, 60, getWidth() - 56, 26, juce::Justification::centred);
    }

    void timerCallback() override
    {
        ++tickCounter;
        bool needHomeRepaint = false;

        if (proc.os14State.bannerTimer > 0.0f)
        {
            proc.os14State.bannerTimer = std::max(0.0f, proc.os14State.bannerTimer - 1.0f / 30.0f);
            needHomeRepaint = true;
        }

        if ((tickCounter % 15) == 0)
        {
            auto incomingXml = proc.airDropHub->popIncomingPreset(proc.airDropId);
            if (incomingXml.isNotEmpty())
            {
                if (auto xml = juce::XmlDocument::parse(incomingXml))
                    if (xml->hasTagName(proc.apvts.state.getType()))
                    {
                        proc.apvts.replaceState(juce::ValueTree::fromXml(*xml));
                        proc.os14State.pushBanner("AIRDROP RECEIVED!", "Preset Beamed In!", "Loaded chain from another FL track.");
                        needHomeRepaint = true;
                    }
            }
        }

        if (proc.stateReloadedFlag.exchange(false, std::memory_order_acq_rel))
        {
            instaReels.syncFromPersistentState(); notesApp.syncFromState(); pawHouseApp.syncFromState();
            titaniumBox.setSelectedId(proc.titaniumFinish + 1, juce::dontSendNotification);
            bootSoundBtn.setButtonText(proc.bootChime.enabled.load() ? "Boot Chime: ON" : "Boot Chime: OFF");
            callerNameEditor.setText(proc.callerName, false);
            wallpaperBox.setSelectedId(proc.wallpaperIdx + 1, juce::dontSendNotification);
            if (proc.installedAppsMask == 0) resetStockApps();
            layoutHomeIcons();
            repaint();
        }

        if (rotAnimProgress < 1.0f)
        {
            rotAnimProgress = std::min(1.0f, rotAnimProgress + 0.16f);
            if (rotAnimProgress >= 1.0f) { rotSnapshot = juce::Image(); setSize(isLandscape() ? 940 : 406, isLandscape() ? 540 : 780); updateVisibility(); }
            repaint(); return;
        }

        if (screen == Booting)
        {
            bootProgress += isRebooting ? 0.024f : 0.032f;
            if (bootProgress >= 1.0f) { bootProgress = 1.0f; isRebooting = false; setScreen(Home); return; }
            repaint(); return;
        }

        // Background durability & analytics (15 Hz)
        if ((tickCounter & 1) == 0)
        {
            const float pk = std::max(proc.peakL.load(), proc.peakR.load());
            if (pk > 1.35f && proc.os14State.crackLevel.load() < 3 && (tickCounter % 120 == 0))
            {
                proc.os14State.crackLevel.store(proc.os14State.crackLevel.load() + 1);
                proc.os14State.pushBanner("MIX ENGINEER", "Bro your master is redlining!", "Screen cracked from clipping!");
                needHomeRepaint = true;
            }
            if (proc.os14State.inBagOfRice.load())
            {
                const float w = std::max(0.0f, proc.os14State.waterLevel.load() - 0.02f);
                proc.os14State.waterLevel.store(w);
                if (w <= 0.001f) proc.os14State.inBagOfRice.store(false);
                needHomeRepaint = true;
            }
            const int prevBat = static_cast<int>(proc.os14State.batteryPct.load());
            if (proc.os14State.isCharging.load()) proc.os14State.batteryPct.store(std::min(100.0f, proc.os14State.batteryPct.load() + 0.35f));
            else if (pk > 0.05f) proc.os14State.batteryPct.store(std::max(1.0f, proc.os14State.batteryPct.load() - 0.02f));
            if (static_cast<int>(proc.os14State.batteryPct.load()) != prevBat) needHomeRepaint = true;

            if (screen == AppInsta || screen == AppSubway || screen == AppFlappy || screen == AppSnake || screen == AppGoogol || screen == SplitBrainrot)
                proc.os14State.brainrotTicks.fetch_add(1);
            else if (screen != Home && screen != Booting)
                proc.os14State.mixingTicks.fetch_add(1);
        }

        if (isLocked) { if ((tickCounter % 30) == 0) repaint(); return; }

        if (screen == Home)
        {
            if (!homeSwipeActive)
            {
                const float targetX = homePage * -380.0f;
                if (std::abs(targetX - homeScrollX) > 0.5f)
                {
                    homeScrollX += (targetX - homeScrollX) * 0.32f;
                    if (std::abs(targetX - homeScrollX) <= 0.6f) homeScrollX = targetX;
                    layoutHomeIcons();
                    needHomeRepaint = true;
                }
            }
            if (jiggleMode)
            {
                jigglePhase += 0.45f;
                for (int i = 0; i < OS15FxChainOrder::NumSlots; ++i)
                    if (auto* b = fxSlotIcons[static_cast<size_t>(i)]; b != nullptr && b->isVisible())
                    { b->jigglePhase = jigglePhase + i * 0.7f; b->repaint(); }
            }
            // Check active FX dots only every 6 ticks (5 Hz) & only repaint changed icons!
            if ((tickCounter % 6) == 0)
            {
                auto syncDot = [&needHomeRepaint](TrapIconButton& b, bool on)
                {
                    if (b.isActiveDot != on) { b.isActiveDot = on; b.repaint(); needHomeRepaint = true; }
                };
                syncDot(appPhone, proc.apvts.getRawParameterValue("rev_wet")->load() > 0.01f);
                syncDot(appInsta, proc.apvts.getRawParameterValue("insta_scroll")->load() > 0.5f);
                for (int s = 0; s < OS15FxChainOrder::NumSlots; ++s)
                    if (auto* b = fxSlotIcons[static_cast<size_t>(s)])
                        syncDot(*b, proc.apvts.getRawParameterValue(OS15FxChainOrder::getSlotParamId(s))->load() > 0.5f);
                syncDot(appCarPlay, proc.os14State.speakerSim.load() > 0);
                syncDot(appMaps, proc.os14State.mapsOn.load());
                syncDot(appWeather, proc.os14State.weatherMode.load() > 0);
                syncDot(appCamera, proc.os14State.camOn.load());
                syncDot(appVoiceMemos, proc.voiceMemosDsp.playing.load() || proc.voiceMemosDsp.recording.load());
                syncDot(appAirDrop, proc.airDropDuckSource.load() > 0);
                syncDot(appWallet, proc.os14State.walletCard.load() > 0);
                syncDot(appStocks, proc.os14State.liveClipRate.load() > 0.01f);
                syncDot(appDogs, proc.dogState.anyRoamingOnHome());
            }
            if (homeWidgetStack.getWidgetPage() == 1) homeWidgetStack.tickSpectrum();
            homeDogOverlay.tick();
            if (needHomeRepaint) repaint();
            return;
        }

        // Only tick & repaint apps that actually animate! (Zero idle lag on static apps)
        if      (screen == AppEQ)         trapQ4.tick();
        else if (screen == SplitBrainrot) { subwayApp.tick(); ottApp.tick(); }
        else if (screen == AppInsta)      instaHub.tick();
        else if (screen == AppSubway)     subwayApp.tick();
        else if (screen == AppGoogol)     googolApp.tick();
        else if (screen == AppRVox)       rvoxApp.tick();
        else if (screen == AppOzone)      ozoneApp.tick();
        else if (screen == AppHalf)       halfApp.tick();
        else if (screen == AppOTT)        ottApp.tick();
        else if (screen == AppRC20)       rc20App.tick();
        else if (screen == AppGross)      grossApp.tick();
        else if (screen == AppTagPad)     tagPadApp.tick();
        else if (screen == AppShp)        shaperGraph.repaint();
        else if (screen == AppCandy)      candyCam.tick();
        else if (screen == AppFlappy)     flappyGame.tick();
        else if (screen == AppSnake)      snakeGame.tick();
        else if (screen == AppCarPlay)    carPlayApp.tick();
        else if (screen == AppStandBy)    standByApp.tick();
        else if (screen == AppClock)      clockApp.tick();
        else if (screen == AppScreenTime) screenTimeApp.tick();
        else if (screen == AppVoiceMemos) voiceMemosApp.tick();
        else if (screen == AppFindMy)     findMyApp.tick();
        else if (screen == AppPorkzam)    porkzamApp.tick();
        else if (screen == AppFaceID)     faceIdApp.tick();
        else if (screen == AppWallet)     walletApp.tick();
        else if (screen == AppStocks)     stocksApp.tick();
        else if (screen == AppDogs)       pawHouseApp.tick();
        else if (screen == AppWeather)    weatherApp.tick();
        else if (screen == AppStore)      appStoreApp.tick();
        else if (needHomeRepaint)         repaint();
    }

    void setScreen(Screen s)
    {
        const bool wasLand = (getWidth() > getHeight());
        screen = s;
        proc.analyzerNeeded.store(s == AppFindMy || s == AppPorkzam || s == AppFaceID, std::memory_order_relaxed);
        if (s == AppAirDrop) airDropApp.refreshPeers();
        if (s == AppStore) appStoreApp.syncVisibleRows();
        const bool nowLand = isLandscape();
        if (wasLand != nowLand && s != Booting)
        {
            rotSnapshot = createComponentSnapshot(getLocalBounds());
            rotStartAngle = nowLand ? -juce::MathConstants<float>::halfPi : juce::MathConstants<float>::halfPi;
            rotAnimProgress = 0.0f;
            return;
        }
        setSize(nowLand ? 940 : 406, nowLand ? 540 : 780);
        updateVisibility();
        if (s == AppGoogol) googolApp.grabKeyboardFocus();
        if (s == AppSnake) snakeGame.grabKeyboardFocus();
        if (s == AppFlappy) flappyGame.grabKeyboardFocus();
    }

    void updateVisibility()
    {
        const bool u = !isLocked && (screen != Booting);
        homeBarBtn.setVisible(u);
        auto show = [u](bool cond) { return u && cond; };

        const bool isHome = show(screen == Home);
        homeWidgetStack.setVisible(isHome); homeDogOverlay.setVisible(isHome && proc.dogState.anyRoamingOnHome());
        jiggleToggleBtn.setVisible(isHome); searchBtn.setVisible(isHome); switcherBtn.setVisible(isHome);
        appPhone.setVisible(isHome); appInsta.setVisible(isHome); appStore.setVisible(isHome); appSettings.setVisible(isHome);
        if (isHome) layoutHomeIcons();
        else
        {
            for (auto* b : std::initializer_list<juce::Component*>{
                &appEq, &appRVox, &appOzone, &appHalf, &appSuper, &appOtt, &appRc20, &appGross, &appTagPad, &appShp,
                &appSat, &appBit, &appDel, &appCandy, &appPresets, &appSubway, &appFlappy, &appSnake, &appGoogol,
                &appCarPlay, &appMaps, &appWeather, &appCamera, &appIMessage, &appStandBy, &appCalc,
                &appClock, &appNotes, &appScreenTime, &appVoiceMemos, &appFindMy, &appPorkzam, &appFaceID, &appAirDrop, &appWallet, &appStocks, &appDogs })
                b->setVisible(false);
        }

        const bool isSplit = show(screen == SplitBrainrot);
        instaHub.setVisible(show(screen == AppInsta)); instaHub.setAppActive(show(screen == AppInsta));
        subwayApp.setVisible(show(screen == AppSubway) || isSplit); subwayApp.setAppActive(show(screen == AppSubway) || isSplit);
        trapQ4.setVisible(show(screen == AppEQ)); googolApp.setVisible(show(screen == AppGoogol)); googolApp.setAppActive(show(screen == AppGoogol));
        rvoxApp.setVisible(show(screen == AppRVox)); ozoneApp.setVisible(show(screen == AppOzone));
        halfApp.setVisible(show(screen == AppHalf)); superApp.setVisible(show(screen == AppSuper));
        ottApp.setVisible(show(screen == AppOTT) || isSplit); rc20App.setVisible(show(screen == AppRC20));
        grossApp.setVisible(show(screen == AppGross)); tagPadApp.setVisible(show(screen == AppTagPad));
        carPlayApp.setVisible(show(screen == AppCarPlay)); mapsApp.setVisible(show(screen == AppMaps));
        weatherApp.setVisible(show(screen == AppWeather)); cameraApp.setVisible(show(screen == AppCamera));
        iMessageApp.setVisible(show(screen == AppIMessage)); appStoreApp.setVisible(show(screen == AppStore));
        standByApp.setVisible(show(screen == AppStandBy)); calcApp.setVisible(show(screen == AppCalc));
        clockApp.setVisible(show(screen == AppClock)); notesApp.setVisible(show(screen == AppNotes));
        screenTimeApp.setVisible(show(screen == AppScreenTime));
        voiceMemosApp.setVisible(show(screen == AppVoiceMemos)); findMyApp.setVisible(show(screen == AppFindMy));
        porkzamApp.setVisible(show(screen == AppPorkzam)); faceIdApp.setVisible(show(screen == AppFaceID));
        airDropApp.setVisible(show(screen == AppAirDrop)); walletApp.setVisible(show(screen == AppWallet)); stocksApp.setVisible(show(screen == AppStocks)); pawHouseApp.setVisible(show(screen == AppDogs));

        const bool isInc = show(screen == CallIncoming), isAns = show(screen == CallAnswered), isDec = show(screen == CallDeclined), isKey = show(screen == CallKeypad);
        callerNameEditor.setVisible(isInc); choosePhotoBtn.setVisible(isInc); ringBtn.setVisible(isInc);
        voicemailBtn.setVisible(isInc); keypadOpenBtn.setVisible(isInc); answerBtn.setVisible(isInc); declineBtn.setVisible(isInc);
        for (auto& k : dtmfKeys) k.setVisible(isKey); keypadClearBtn.setVisible(isKey); keypadBackBtn.setVisible(isKey); keypadCallBtn.setVisible(isKey);
        wetSlider.setVisible(isAns); wetLabel.setVisible(isAns); sizeSlider.setVisible(isAns); sizeLabel.setVisible(isAns); dampSlider.setVisible(isAns); dampLabel.setVisible(isAns); widthSlider.setVisible(isAns); widthLabel.setVisible(isAns);
        drySlider.setVisible(isDec); dryLabel.setVisible(isDec); phoneFxToggle.setVisible(isDec); hangUpBtn.setVisible(isAns || isDec);

        const bool isSat = show(screen == AppSat), isBit = show(screen == AppBit), isDel = show(screen == AppDel), isShp = show(screen == AppShp);
        const bool isCandy = show(screen == AppCandy), isPre = show(screen == AppPresets), isSet = show(screen == AppSettings);
        satOnToggle.setVisible(isSat); satModeBox.setVisible(isSat); satDriveSlider.setVisible(isSat); satDriveLabel.setVisible(isSat); satMixSlider.setVisible(isSat); satMixLabel.setVisible(isSat);
        bitOnToggle.setVisible(isBit); bitDepthSlider.setVisible(isBit); bitDepthLabel.setVisible(isBit); bitRateSlider.setVisible(isBit); bitRateLabel.setVisible(isBit); bitMixSlider.setVisible(isBit); bitMixLabel.setVisible(isBit);
        delOnToggle.setVisible(isDel); delPpToggle.setVisible(isDel); delTimeSlider.setVisible(isDel); delTimeLabel.setVisible(isDel); delFbSlider.setVisible(isDel); delFbLabel.setVisible(isDel); delMixSlider.setVisible(isDel); delMixLabel.setVisible(isDel);
        shpOnToggle.setVisible(isShp); shaperGraph.setVisible(isShp); shpPresetBox.setVisible(isShp); shpRateBox.setVisible(isShp); shpMixSlider.setVisible(isShp); shpMixLabel.setVisible(isShp);
        candyCam.setVisible(isCandy); candyModeBox.setVisible(isCandy && !isLandscape());
        for (auto& b : factoryPresetBtns) b.setVisible(isPre); savePresetBtn.setVisible(isPre); loadPresetBtn.setVisible(isPre); presetStatusLbl.setVisible(isPre);
        bypassToggle.setVisible(isSet); masterSlider.setVisible(isSet); masterLabel.setVisible(isSet); wallpaperBox.setVisible(isSet); loadWallpaperBtn.setVisible(isSet);
        titaniumBox.setVisible(isSet); bootSoundBtn.setVisible(isSet); jailbreakBtn.setVisible(isSet); shakeBtn.setVisible(isSet); screenshotBtn.setVisible(isSet); rebootPhoneBtn.setVisible(isSet);
        flappyGame.setVisible(show(screen == AppFlappy)); snakeGame.setVisible(show(screen == AppSnake));

        quickFxDrawer.setVisible(u && showQuickFx); controlCenter.setVisible(u && showControlCenter);
        heyPorkiBar.setVisible(u && showHeyPorki); appSwitcher.setVisible(u && showSwitcher);
        spotlightSearch.setVisible(u && showSpotlight);
        if (showQuickFx) quickFxDrawer.toFront(true);
        if (showControlCenter) controlCenter.toFront(true);
        if (showHeyPorki) heyPorkiBar.toFront(true);
        if (showSwitcher) appSwitcher.toFront(true);
        if (isHome && homeDogOverlay.isVisible()) homeDogOverlay.toFront(false);
        if (showSpotlight) spotlightSearch.toFront(true);

        resized(); repaint();
    }

    void openPhotoChooser(bool isWallpaper)
    {
        fileChooser = std::make_unique<juce::FileChooser>(isWallpaper ? "Choose Wallpaper" : "Choose Caller Photo", juce::File(), "*.png;*.jpg;*.jpeg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, isWallpaper](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) { if (isWallpaper) { proc.wallpaperPath = f.getFullPathName(); customWallpaper = juce::ImageFileFormat::loadFrom(f); proc.wallpaperIdx = 5; wallpaperBox.setSelectedId(6, juce::dontSendNotification); } else { proc.callerImagePath = f.getFullPathName(); callerImage = juce::ImageFileFormat::loadFrom(f); } repaint(); } });
    }

    void savePresetToFile()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Save Preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.pvpreset");
        fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f != juce::File()) if (auto xml = proc.apvts.copyState().createXml()) { xml->writeTo(f.withFileExtension(".pvpreset")); presetStatusLbl.setText("Saved!", juce::dontSendNotification); } });
    }

    void loadPresetFromFile()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Load Preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.pvpreset");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) if (auto xml = juce::XmlDocument::parse(f)) if (xml->hasTagName(proc.apvts.state.getType())) { proc.apvts.replaceState(juce::ValueTree::fromXml(*xml)); presetStatusLbl.setText("Loaded!", juce::dontSendNotification); } });
    }

    OS18StudioLookAndFeel studioLnf;
    PhoneVerbAudioProcessor& proc;
    Screen screen = Booting;
    bool isLocked = false, homeSwipeActive = false, isRebooting = false, jiggleMode = false;
    bool showQuickFx = false, showControlCenter = false, showHeyPorki = false, showSwitcher = false, showSpotlight = false;
    int homePage = 0, totalHomePages = 1, tickCounter = 0, jiggleSelectedSlot = -1;
    float homeScrollX = 0.0f, homeSwipeStartX = 0.0f, homeSwipeStartScroll = 0.0f, bootProgress = 0.0f, jigglePhase = 0.0f;
    float rotAnimProgress = 1.0f, rotStartAngle = 0.0f;
    juce::Image rotSnapshot, callerImage, customWallpaper;
    juce::String dialedNumber, cheatStatus;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::TextButton sidePowerBtn, sideSilentBtn, sideVolUpBtn, sideVolDownBtn, homeBarBtn, jiggleToggleBtn, searchBtn, switcherBtn;
    TrapIconButton appPhone, appInsta, appEq, appGoogol, appSubway;
    TrapIconButton appRVox, appOzone, appHalf, appSuper, appOtt, appRc20, appGross, appShp;
    TrapIconButton appSat, appBit, appDel, appCandy, appTagPad, appPresets, appSettings, appFlappy, appSnake;
    TrapIconButton appCarPlay, appMaps, appWeather, appCamera, appIMessage, appStore, appStandBy, appCalc, appClock, appNotes, appScreenTime;
    TrapIconButton appVoiceMemos, appFindMy, appPorkzam, appFaceID, appAirDrop, appWallet, appStocks, appDogs;
    std::array<TrapIconButton*, OS15FxChainOrder::NumSlots> fxSlotIcons {};
    std::array<Screen, OS15FxChainOrder::NumSlots> fxSlotScreens {};

    InstaMixReelsComponent instaReels; PorqQ4ProComponent trapQ4; OS18BrowserApp googolApp; SubwaySurfersApp subwayApp;
    RVoxReplicaApp rvoxApp; OzoneReplicaApp ozoneApp; HalfTimeReplicaApp halfApp; SupermassiveReplicaApp superApp;
    OTTReplicaApp ottApp; RC20ReplicaApp rc20App; GrossBeatReplicaApp grossApp; TagPadApp tagPadApp;
    ShaperGraphComponent shaperGraph; CandyCamComponent candyCam; OS18FlappyPro flappyGame; OS18SnakePro snakeGame;
    CarPlayApp carPlayApp; MapsApp mapsApp; WeatherApp weatherApp; CameraApp cameraApp;
    IMessageApp iMessageApp; StandByApp standByApp;
    CalculatorApp calcApp; ClockApp clockApp; NotesApp notesApp; ScreenTimeApp screenTimeApp;
    VoiceMemosApp voiceMemosApp; FindMyApp findMyApp; PorkzamApp porkzamApp; FaceIdAutoMixApp faceIdApp; AirDropApp airDropApp;
    WalletApp walletApp; StocksApp stocksApp; PawHouseApp pawHouseApp; OS18HomeDogOverlay homeDogOverlay;
    OS18InstaHubComponent instaHub; OS17HomeWidgetStack homeWidgetStack;
    OS16AppStoreApp appStoreApp; OS16SpotlightSearch spotlightSearch;
    OS14QuickFxDrawer quickFxDrawer; OS14ControlCenter controlCenter; OS14HeyPorkiBar heyPorkiBar; OS15AppSwitcher appSwitcher;

    juce::TextEditor callerNameEditor;
    juce::TextButton choosePhotoBtn, ringBtn, voicemailBtn, keypadOpenBtn, keypadClearBtn, keypadBackBtn;
    CallCircleButton answerBtn, declineBtn, hangUpBtn, keypadCallBtn;
    std::array<DtmfKeyButton, 12> dtmfKeys;

    juce::Slider wetSlider, drySlider, sizeSlider, dampSlider, widthSlider; juce::Label wetLabel, dryLabel, sizeLabel, dampLabel, widthLabel; juce::ToggleButton phoneFxToggle;
    juce::ToggleButton satOnToggle; juce::ComboBox satModeBox; juce::Slider satDriveSlider, satMixSlider; juce::Label satDriveLabel, satMixLabel;
    juce::ToggleButton bitOnToggle; juce::Slider bitDepthSlider, bitRateSlider, bitMixSlider; juce::Label bitDepthLabel, bitRateLabel, bitMixLabel;
    juce::ToggleButton delOnToggle, delPpToggle; juce::Slider delTimeSlider, delFbSlider, delMixSlider; juce::Label delTimeLabel, delFbLabel, delMixLabel;
    juce::ToggleButton shpOnToggle; juce::ComboBox shpPresetBox, shpRateBox; juce::Slider shpMixSlider; juce::Label shpMixLabel;
    juce::ComboBox candyModeBox;
    std::array<juce::TextButton, 6> factoryPresetBtns; juce::TextButton savePresetBtn, loadPresetBtn; juce::Label presetStatusLbl;
    juce::ToggleButton bypassToggle; juce::Slider masterSlider; juce::Label masterLabel; juce::ComboBox wallpaperBox;
    juce::ComboBox titaniumBox;
    juce::TextButton loadWallpaperBtn, bootSoundBtn, jailbreakBtn, shakeBtn, screenshotBtn, rebootPhoneBtn;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<ButtonAtt> bypassAtt, phoneFxAtt, satOnAtt, bitOnAtt, delOnAtt, delPpAtt, shpOnAtt;
    std::unique_ptr<SliderAtt> masterAtt, wetAtt, dryAtt, sizeAtt, dampAtt, widthAtt, satDriveAtt, satMixAtt, bitDepthAtt, bitRateAtt, bitMixAtt, delTimeAtt, delFbAtt, delMixAtt, shpMixAtt;
    std::unique_ptr<ComboAtt> satModeAtt, shpRateAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessorEditor)
};

juce::AudioProcessorEditor* PhoneVerbAudioProcessor::createEditor() { return new PhoneVerbAudioProcessorEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PhoneVerbAudioProcessor(); }
