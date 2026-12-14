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

// ==============================================================================
// Audio Processor (PhoneVerb OS 13.0 — Boot OS, Reboot Reset, Celeb InstaMix)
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

    void resetAllSoundsAndFx()
    {
        // Reset every APVTS parameter back to clean default
        for (auto* param : getParameters())
            if (param != nullptr)
                param->setValueNotifyingHost(param->getDefaultValue());

        // Ensure EQ band 1 starts completely flat and off after reboot
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id))
                p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        setP("eq_en0", 0.0f);
        setP("eq_g0", 0.0f);

        loadShaperPreset(0);
        phoneSfx.ringtoneOn.store(false, std::memory_order_relaxed);
        videoReelPlayer.setMuted(true);
        videoReelPlayer.stopPlayback();
        pendingAudioReset.store(true, std::memory_order_release);
    }

    void prepareToPlay(double sampleRate, int) override
    {
        currentSampleRate = sampleRate;
        reverb.setSampleRate(sampleRate); reverb.reset();
        phoneSfx.reset();
        oneShotEngine.prepare(sampleRate);
        videoReelPlayer.prepareAudio(sampleRate);
        ottDsp.prepare(sampleRate);
        rc20Dsp.prepare(sampleRate);
        grossDsp.prepare(sampleRate);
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

        rvoxEnv = 0.0f; rvoxGateEnv = 1.0f;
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

        // Thread-safe DSP & buffer wipe triggered by iSettings Reboot Phone
        if (pendingAudioReset.exchange(false, std::memory_order_acq_rel))
        {
            reverb.reset();
            phoneSfx.ringtoneOn.store(false, std::memory_order_relaxed);
            phoneSfx.reset();
            oneShotEngine.prepare(currentSampleRate);
            ottDsp.prepare(currentSampleRate);
            rc20Dsp.prepare(currentSampleRate);
            grossDsp.prepare(currentSampleRate);
            for (auto& b : eqBands) b.reset();
            phoneHP.reset(); phoneLP.reset(); instaLow.reset(); instaHigh.reset(); ozLow.reset(); ozHigh.reset();
            std::fill(delayBuf[0].begin(), delayBuf[0].end(), 0.0f);
            std::fill(delayBuf[1].begin(), delayBuf[1].end(), 0.0f);
            std::fill(smBuf[0].begin(), smBuf[0].end(), 0.0f);
            std::fill(smBuf[1].begin(), smBuf[1].end(), 0.0f);
            std::fill(htBuf[0].begin(), htBuf[0].end(), 0.0f);
            std::fill(htBuf[1].begin(), htBuf[1].end(), 0.0f);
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
                const float l = (numCh > 0) ? buffer.getSample(0, i) : 0.0f;
                const float r = (numCh > 1) ? buffer.getSample(1, i) : l;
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

        // 1. Trap·Q⁴ 8-Band EQ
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

        // 2. InstaMix Soundgoodizer (0..100 + A/B/C/D)
        const float instaAmt = juce::jlimit(0.0f, 1.0f, apvts.getRawParameterValue("insta_scroll")->load() / 100.0f);
        const int instaMode  = static_cast<int>(apvts.getRawParameterValue("insta_mode")->load());
        if (instaAmt > 0.001f)
        {
            static constexpr double lowF[4]  = { 115.0, 90.0, 145.0, 82.0 };
            static constexpr double highF[4] = { 7500.0, 5500.0, 9500.0, 6200.0 };
            instaLow.update(TrapBiquad::LowShelf, currentSampleRate, lowF[instaMode % 4], 0.7, instaAmt * 4.8);
            instaHigh.update(TrapBiquad::HighShelf, currentSampleRate, highF[instaMode % 4], 0.7, instaAmt * 4.2);
        }

        // 3. iMaster (Ozone)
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

        // 4. R-Pork (Waves R-Vox)
        const bool rvoxOn = apvts.getRawParameterValue("rvox_on")->load() > 0.5f;
        const float rvoxGateThresh = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gate")->load());
        const float rvoxCompDb = apvts.getRawParameterValue("rvox_comp")->load();
        const float rvoxCompThresh = juce::Decibels::decibelsToGain(rvoxCompDb);
        const float rvoxOutGain = juce::Decibels::decibelsToGain(apvts.getRawParameterValue("rvox_gain")->load());
        const float rvoxMakeup = juce::Decibels::decibelsToGain(-rvoxCompDb * 0.55f);

        // 5. OverPork (OTT), Retro-20 (RC-20), GrossPork (Gross Beat), TagPad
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

        // 6. HalfBaked, SuperPork, PotatoFi, DeepFry, EchoGram, BeatBender, PhoneFX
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
        const float levels = std::pow(2.0f, bitDepth) - 1.0f;

        const bool satOn = apvts.getRawParameterValue("sat_on")->load() > 0.5f;
        const float satDrive = apvts.getRawParameterValue("sat_drive")->load();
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

        float maxRvoxGR = 0.0f;
        int eqW = eqFftWriteIdx.load(std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
        {
            const float sfxSample = phoneSfx.nextSample(currentSampleRate);
            float shotL = 0.0f, shotR = 0.0f, vidL = 0.0f, vidR = 0.0f;
            oneShotEngine.renderNextSample(shotL, shotR, tagGain);
            videoReelPlayer.renderNextSample(vidL, vidR, 0.85f);

            shaperPhase += shaperInc;
            if (shaperPhase >= 1.0) shaperPhase -= 1.0;
            const float shpGain = shpOn ? (1.0f - shpMix + shpMix * sampleShaperCurve(static_cast<float>(shaperPhase))) : 1.0f;

            const bool updateCrush = (++crushCounter >= downsample);
            if (updateCrush) crushCounter = 0;

            float s[2] = {
                buffer.getSample(0, i) + sfxSample + shotL + vidL,
                (numCh > 1 ? buffer.getSample(1, i) : buffer.getSample(0, i)) + sfxSample + shotR + vidR
            };

            if (htBufLen > 0)
            {
                htBuf[0][htWriteIdx] = s[0]; htBuf[1][htWriteIdx] = s[1];
                if (htOn)
                {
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
                }
                htWriteIdx = (htWriteIdx + 1) % htBufLen;
                htReadPos += 0.5;
                if (htReadPos >= htBufLen) htReadPos -= htBufLen;
                if (++htLoopCounter >= htLoopSamples) { htLoopCounter = 0; htReadPos = static_cast<double>((htWriteIdx - htLoopSamples + htBufLen) % htBufLen); }
            }

            grossDsp.processSample(s[0], s[1], gbOn, gbMix, bpm);

            preEqRing[eqW] = 0.5f * (s[0] + s[1]);
            if (eqOn)
            {
                for (int b = 0; b < NumEqBands; ++b) eqBands[b].processStereo(s[0], s[1]);
                s[0] *= eqOutGain; s[1] *= eqOutGain;
            }
            postEqRing[eqW] = 0.5f * (s[0] + s[1]);
            eqW = (eqW + 1) & (TrapFFT1024::N - 1);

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

            if (ottOn) ottDsp.processSample(s[0], s[1], ottDep, ottTime, ottUp, ottDown, ottIn, ottOut);
            if (rcOn)  rc20Dsp.processSample(s[0], s[1], rcMag, rcNoise, rcWob, rcDist, rcSpace, rcWear);

            for (int ch = 0; ch < 2; ++ch)
            {
                if (bitOn)
                {
                    if (updateCrush) crushHold[ch] = std::round(s[ch] * levels) / std::max(1.0f, levels);
                    s[ch] = s[ch] * (1.0f - bitMix) + crushHold[ch] * bitMix;
                }
                if (satOn)
                {
                    const float dryS = s[ch]; float wetS = s[ch] * (1.0f + satDrive * 14.0f);
                    if (satMode == 0) wetS = std::tanh(wetS);
                    else if (satMode == 1) wetS = (wetS >= 0.0f) ? std::tanh(wetS * 1.2f) : (wetS / (1.0f + std::abs(wetS)));
                    else wetS = juce::jlimit(-0.85f, 0.85f, std::tanh(wetS * 2.5f) * 1.25f);
                    s[ch] = dryS * (1.0f - satMix) + wetS * satMix;
                }
                if (phoneFxOn) s[ch] = std::tanh(phoneLP.process(ch, phoneHP.process(ch, s[ch])) * 1.8f) * 0.85f;
                s[ch] *= shpGain;
            }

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

            buffer.setSample(0, i, s[0] * masterGain);
            if (numCh > 1) buffer.setSample(1, i, s[1] * masterGain);
        }

        eqFftWriteIdx.store(eqW, std::memory_order_release);
        rvoxGRDb.store(maxRvoxGR);

        juce::Reverb::Parameters rp;
        rp.wetLevel = apvts.getRawParameterValue("rev_wet")->load();
        rp.dryLevel = apvts.getRawParameterValue("rev_dry")->load();
        rp.roomSize = apvts.getRawParameterValue("rev_size")->load();
        rp.damping  = apvts.getRawParameterValue("rev_damp")->load();
        rp.width    = apvts.getRawParameterValue("rev_width")->load();
        rp.freezeMode = 0.0f;
        reverb.setParameters(rp);
        if (numCh == 2) reverb.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), numSamples);
        else if (numCh == 1) reverb.processMono(buffer.getWritePointer(0), numSamples);

        uiShaperPhase.store(static_cast<float>(shaperPhase));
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
        for (int i = 0; i < TrapFFT1024::N; ++i)
        {
            const int p = (idx + i) & (TrapFFT1024::N - 1);
            destL[i] = scopeL[p]; destR[i] = scopeR[p];
        }
    }

    void copyLatestScopeMono(float* dest, int numPts) const
    {
        const int idx = scopeWriteIdx.load(std::memory_order_acquire);
        const int stride = std::max(1, TrapFFT1024::N / std::max(1, numPts));
        for (int i = 0; i < numPts; ++i)
        {
            const int p = (idx + i * stride) & (TrapFFT1024::N - 1);
            dest[i] = 0.5f * (scopeL[p] + scopeR[p]);
        }
    }

    void copyPrePostEqFFT(float* destPre, float* destPost) const
    {
        const int idx = eqFftWriteIdx.load(std::memory_order_acquire);
        for (int i = 0; i < TrapFFT1024::N; ++i)
        {
            const int p = (idx + i) & (TrapFFT1024::N - 1);
            destPre[i] = preEqRing[p]; destPost[i] = postEqRing[p];
        }
    }

    double getSampleRateSafe() const { return currentSampleRate > 0.0 ? currentSampleRate : 44100.0; }

    void applyFactoryPreset(int idx)
    {
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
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
        auto setP = [this](const juce::String& id, float val)
        {
            if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        if (code == "999")
        {
            instaProfile.followers = std::max(instaProfile.followers + 2500000, 2500000);
            auto& rng = juce::Random::getSystemRandom();
            static const char* goats[10] = {
                "metroboomin", "travisscott", "kendricklamar", "playboicarti", "ye",
                "timbaland", "mikedean", "pharrell", "kaicenat", "tylerthecreator"
            };
            static const char* hype[6]  = {
                "Sign to my label tonight!!", "Bro just went viral overnight!!",
                "This sound is taking over the whole industry", "Need this pack on my desk rn",
                "W PRODUCER W STREAM 10/10!!", "Certified platinum sound design"
            };
            for (auto& post : instaProfile.posts)
            {
                const int viralViews = 250000 + rng.nextInt(650000);
                post.views += viralViews;
                post.likes += viralViews / 5;
                if (post.comments.size() < 12)
                    post.comments.push_back({ goats[rng.nextInt(10)], hype[rng.nextInt(6)], true });
            }
            phoneSfx.trigger(PhoneSfxSynth::CheatUnlock);
            return "CHEAT: INSTANT GOAT! (+2.5M)";
        }
        if (code == "808") { applyFactoryPreset(0); setP("sat_on", 1.0f); setP("sat_mode", 2.0f); setP("sat_drive", 0.85f); setP("ott_on", 1.0f); setP("oz_on", 1.0f); setP("oz_punch", 0.95f); setP("oz_max", 8.0f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: 808 GOD MODE!"; }
        if (code == "420") { applyFactoryPreset(0); setP("ht_on", 1.0f); setP("ht_mix", 0.8f); setP("rc_on", 1.0f); setP("rc_wobble", 0.45f); setP("sm_on", 1.0f); setP("sm_mix", 0.55f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: CLOUD 9!"; }
        if (code == "911") { applyFactoryPreset(0); setP("bit_on", 1.0f); setP("bit_depth", 5.0f); setP("bit_rate", 10.0f); setP("phone_fx", 1.0f); setP("rev_wet", 0.6f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: EMERGENCY LINE!"; }
        if (code == "777") { applyFactoryPreset(0); setP("insta_scroll", 100.0f); setP("ott_on", 1.0f); setP("ott_depth", 0.45f); setP("oz_on", 1.0f); setP("oz_max", 7.0f); setP("rvox_on", 1.0f); phoneSfx.trigger(PhoneSfxSynth::CheatUnlock); return "CHEAT: JACKPOT MIX!"; }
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
        for (int i = 0; i < OneShotAudioEngine::NumPads; ++i)
            state.setProperty("tagPadPath" + juce::String(i), oneShotEngine.getPadFilePath(i), nullptr);

        std::unique_ptr<juce::XmlElement> xml(state.createXml());
        instaProfile.writeToXml(*xml);
        copyXmlToBinary(*xml, destData);
    }

    void setStateInformation(const void* data, int sizeInBytes) override
    {
        std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
        if (xml && xml->hasTagName(apvts.state.getType()))
        {
            instaProfile.readFromXml(*xml);
            auto tree = juce::ValueTree::fromXml(*xml);
            callerName = tree.getProperty("callerName", "John Pork").toString();
            callerImagePath = tree.getProperty("callerImagePath", "").toString();
            wallpaperIdx = static_cast<int>(tree.getProperty("wallpaperIdx", 0));
            wallpaperPath = tree.getProperty("wallpaperPath", "").toString();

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
    PhoneSfxSynth phoneSfx;
    OneShotAudioEngine oneShotEngine;
    VideoReelPlayer videoReelPlayer;
    InstaMixProfileState instaProfile;
    OTTDSP ottDsp;
    RC20DSP rc20Dsp;
    GrossBeatDSP grossDsp;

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
            juce::NormalisableRange<float> fRange(20.0f, 20000.0f, 0.1f);
            fRange.setSkewForCentre(1000.0f);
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
    float rvoxEnv = 0.0f, rvoxGateEnv = 1.0f, crushHold[2] = { 0.0f, 0.0f };

    std::array<float, TrapFFT1024::N> scopeL, scopeR, preEqRing, postEqRing;
    std::atomic<int> scopeWriteIdx { 0 }, eqFftWriteIdx { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhoneVerbAudioProcessor)
};

// ==============================================================================
// Main PhoneVerb OS 13.0 Editor (Boot Screen, Reboot Button, 22 Original Icons)
// ==============================================================================
class PhoneVerbAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    enum Screen
    {
        Booting, Home, CallIncoming, CallAnswered, CallDeclined, CallKeypad,
        AppInsta, AppEQ, AppGoogol, AppRVox, AppOzone, AppHalf, AppSuper,
        AppOTT, AppRC20, AppGross, AppTagPad, AppSubway,
        AppSat, AppBit, AppDel, AppShp, AppCandy, AppPresets, AppSettings,
        AppFlappy, AppSnake
    };

    explicit PhoneVerbAudioProcessorEditor(PhoneVerbAudioProcessor& p)
        : AudioProcessorEditor(&p), proc(p),
          appPhone("PorkCall", TrapIconButton::Phone),
          appInsta("InstaMix", TrapIconButton::Insta),
          appEq("Trap·Q4", TrapIconButton::EQ),
          appGoogol("Googol", TrapIconButton::Googol),
          appSubway("SubwaySurf", TrapIconButton::Subway),
          appRVox("R-Pork", TrapIconButton::RVox),
          appOzone("iMaster", TrapIconButton::Ozone),
          appHalf("HalfBaked", TrapIconButton::Half),
          appSuper("SuperPork", TrapIconButton::Super),
          appOtt("OverPork", TrapIconButton::OTT),
          appRc20("Retro-20", TrapIconButton::RC20),
          appGross("GrossPork", TrapIconButton::GrossBeat),
          appShp("BeatBender", TrapIconButton::Shaper),
          appSat("DeepFry", TrapIconButton::Sat),
          appBit("PotatoFi", TrapIconButton::Bit),
          appDel("EchoGram", TrapIconButton::Delay),
          appCandy("CandyCam", TrapIconButton::Candy),
          appTagPad("TagPad", TrapIconButton::TagPad),
          appPresets("CloudVault", TrapIconButton::Presets),
          appSettings("iSettings", TrapIconButton::Settings),
          appFlappy("FlappyPork", TrapIconButton::Flappy),
          appSnake("PorkSnake", TrapIconButton::Snake),
          instaReels(p.apvts, p.instaProfile, p.videoReelPlayer,
                     [this] { return std::max(proc.peakL.load(), proc.peakR.load()); },
                     [this](float* dst, int n) { proc.copyLatestScopeMono(dst, n); },
                     [this](const juce::File& f) { return proc.oneShotEngine.auditionFile(f); },
                     [this] { return proc.oneShotEngine.getAuditionProgress(); }),
          trapQ4(p.apvts,
                 [this](float* pre, float* post) { proc.copyPrePostEqFFT(pre, post); },
                 [this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); },
                 [this] { return proc.getSampleRateSafe(); },
                 [this] { setScreen(Home); }),
          googolApp([this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyFlap); },
                    [this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyScore); },
                    [this] { proc.phoneSfx.trigger(PhoneSfxSynth::FlappyCrash); }),
          subwayApp(p.videoReelPlayer, [this] { return std::max(proc.peakL.load(), proc.peakR.load()); }),
          rvoxApp(p.apvts,
                  [this] { return proc.rvoxGRDb.load(); },
                  [this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); }),
          ozoneApp(p.apvts, [this](float* l, float* r) { proc.copyLatestScope(l, r); }),
          halfApp(p.apvts),
          superApp(p.apvts),
          ottApp(p.apvts, p.ottDsp),
          rc20App(p.apvts),
          grossApp(p.apvts, p.grossDsp),
          tagPadApp(p.apvts, p.oneShotEngine),
          shaperGraph(p.shaperCurve, p.uiShaperPhase),
          candyCam([this](float* l, float* r) { proc.copyLatestScope(l, r); },
                   [this] { return std::make_pair(proc.peakL.load(), proc.peakR.load()); },
                   [this] { return proc.getSampleRateSafe(); }),
          flappyGame(p.phoneSfx),
          snakeGame(p.phoneSfx),
          answerBtn("Answer", juce::Colour(0xff22c55e), true),
          declineBtn("Decline", juce::Colour(0xffef4444), false),
          hangUpBtn("Hang Up", juce::Colour(0xffef4444), false),
          keypadCallBtn("Call", juce::Colour(0xff22c55e), true)
    {
        setLookAndFeel(&studioLnf);
        setSize(406, 780);

        if (proc.callerImagePath.isNotEmpty()) callerImage = juce::ImageFileFormat::loadFrom(juce::File(proc.callerImagePath));
        if (proc.wallpaperPath.isNotEmpty()) customWallpaper = juce::ImageFileFormat::loadFrom(juce::File(proc.wallpaperPath));

        sidePowerBtn.setButtonText(""); sidePowerBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff71717a));
        sidePowerBtn.onClick = [this]
        {
            if (screen == Booting) return;
            isLocked = !isLocked;
            if (auto* bp = proc.apvts.getParameter("bypass")) bp->setValueNotifyingHost(isLocked ? 1.0f : 0.0f);
            appTransition = 0.0f; updateTargetSize(); updateVisibility();
        };
        addAndMakeVisible(sidePowerBtn);

        auto bindApp = [this](juce::Button& btn, Screen target) { btn.onClick = [this, target] { setScreen(target); }; addChildComponent(btn); };
        bindApp(appPhone, CallIncoming); bindApp(appInsta, AppInsta); bindApp(appEq, AppEQ); bindApp(appGoogol, AppGoogol);
        bindApp(appRVox, AppRVox); bindApp(appOzone, AppOzone); bindApp(appHalf, AppHalf); bindApp(appSuper, AppSuper);
        bindApp(appOtt, AppOTT); bindApp(appRc20, AppRC20); bindApp(appGross, AppGross); bindApp(appTagPad, AppTagPad);
        bindApp(appShp, AppShp); bindApp(appSat, AppSat); bindApp(appBit, AppBit); bindApp(appDel, AppDel);
        bindApp(appCandy, AppCandy); bindApp(appPresets, AppPresets); bindApp(appSettings, AppSettings);
        bindApp(appFlappy, AppFlappy); bindApp(appSnake, AppSnake); bindApp(appSubway, AppSubway);

        homeBarBtn.setButtonText(""); homeBarBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.85f));
        homeBarBtn.onClick = [this] { proc.phoneSfx.ringtoneOn.store(false); setScreen(Home); };
        addChildComponent(homeBarBtn);

        addChildComponent(instaReels); addChildComponent(trapQ4); addChildComponent(googolApp); addChildComponent(subwayApp);
        addChildComponent(rvoxApp); addChildComponent(ozoneApp); addChildComponent(halfApp); addChildComponent(superApp);
        addChildComponent(ottApp); addChildComponent(rc20App); addChildComponent(grossApp); addChildComponent(tagPadApp);
        addChildComponent(candyCam); addChildComponent(flappyGame); addChildComponent(snakeGame);

        callerNameEditor.setText(proc.callerName); callerNameEditor.setJustification(juce::Justification::centred);
        callerNameEditor.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        callerNameEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        callerNameEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        callerNameEditor.onTextChange = [this] { proc.callerName = callerNameEditor.getText(); };
        addChildComponent(callerNameEditor);

        choosePhotoBtn.setButtonText("Photo"); choosePhotoBtn.onClick = [this] { openPhotoChooser(false); }; addChildComponent(choosePhotoBtn);
        ringBtn.setButtonText("Ring: OFF");
        ringBtn.onClick = [this] { bool n = !proc.phoneSfx.ringtoneOn.load(); proc.phoneSfx.ringtoneOn.store(n); ringBtn.setButtonText(n ? "Ring: ON" : "Ring: OFF"); };
        addChildComponent(ringBtn);
        voicemailBtn.setButtonText("Voicemail"); voicemailBtn.onClick = [this] { proc.phoneSfx.trigger(PhoneSfxSynth::Voicemail); }; addChildComponent(voicemailBtn);
        keypadOpenBtn.setButtonText("Keypad"); keypadOpenBtn.onClick = [this] { cheatStatus.clear(); setScreen(CallKeypad); }; addChildComponent(keypadOpenBtn);

        const char* digits[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#" };
        const char* subs[12]   = { "", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", "" };
        for (int i = 0; i < 12; ++i)
        {
            dtmfKeys[i].setup(digits[i], subs[i]);
            dtmfKeys[i].onClick = [this, i, d = juce::String(digits[i])]
            {
                proc.phoneSfx.triggerDtmf(i); cheatStatus.clear();
                if (dialedNumber.length() < 14) dialedNumber += d;
                repaint();
            };
            addChildComponent(dtmfKeys[i]);
        }
        keypadClearBtn.setButtonText("Clear"); keypadClearBtn.onClick = [this] { dialedNumber.clear(); cheatStatus.clear(); repaint(); }; addChildComponent(keypadClearBtn);
        keypadBackBtn.setButtonText("Back"); keypadBackBtn.onClick = [this] { setScreen(CallIncoming); }; addChildComponent(keypadBackBtn);
        keypadCallBtn.onClick = [this]
        {
            auto msg = proc.tryCheatCode(dialedNumber);
            if (msg.isNotEmpty()) { cheatStatus = msg; dialedNumber.clear(); instaReels.syncFromPersistentState(); repaint(); }
            else
            {
                proc.phoneSfx.trigger(PhoneSfxSynth::Answer);
                if (proc.apvts.getRawParameterValue("rev_wet")->load() <= 0.001f)
                    if (auto* pw = proc.apvts.getParameter("rev_wet")) pw->setValueNotifyingHost(0.35f);
                setScreen(CallAnswered);
            }
        };
        addChildComponent(keypadCallBtn);

        answerBtn.onClick = [this]
        {
            proc.phoneSfx.ringtoneOn.store(false); ringBtn.setButtonText("Ring: OFF");
            proc.phoneSfx.trigger(PhoneSfxSynth::Answer);
            if (proc.apvts.getRawParameterValue("rev_wet")->load() <= 0.001f)
                if (auto* pw = proc.apvts.getParameter("rev_wet")) pw->setValueNotifyingHost(0.35f);
            setScreen(CallAnswered);
        };
        addChildComponent(answerBtn);
        declineBtn.onClick = [this] { proc.phoneSfx.ringtoneOn.store(false); ringBtn.setButtonText("Ring: OFF"); proc.phoneSfx.trigger(PhoneSfxSynth::Decline); setScreen(CallDeclined); };
        addChildComponent(declineBtn);
        hangUpBtn.onClick = [this] { proc.phoneSfx.trigger(PhoneSfxSynth::HangUp); setScreen(CallIncoming); };
        addChildComponent(hangUpBtn);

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

        satOnToggle.setButtonText("Enable DeepFry"); addChildComponent(satOnToggle);
        satModeBox.addItemList({ "Tape", "Tube", "Fuzz" }, 1); addChildComponent(satModeBox);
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

        rebootPhoneBtn.setButtonText("Reboot Phone (Reset All FX)");
        rebootPhoneBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626));
        rebootPhoneBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        rebootPhoneBtn.onClick = [this] { triggerReboot(); };
        addChildComponent(rebootPhoneBtn);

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

        // Start directly on the OS boot animation -> Home Screen
        isRebooting = false;
        bootProgress = 0.0f;
        setScreen(Booting);
        startTimerHz(60);
    }

    ~PhoneVerbAudioProcessorEditor() override
    {
        instaReels.setAppActive(false);
        subwayApp.setAppActive(false);
        setLookAndFeel(nullptr);
    }

    bool isLandscape() const { return !isLocked && screen == AppEQ; }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (screen == Home && !isLocked)
        {
            homeSwipeStartX = e.position.x; homeSwipeStartScroll = homeScrollX; homeSwipeActive = true;
            if (homePage == 0 && juce::Rectangle<float>(30.0f, 70.0f, getWidth() - 60.0f, 88.0f).contains(e.position))
            { homeSwipeActive = false; setScreen(AppInsta); return; }
            if (juce::Rectangle<float>(getWidth() * 0.5f - 40.0f, 594.0f, 80.0f, 30.0f).contains(e.position))
            { homeSwipeActive = false; homePage = 1 - homePage; return; }
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (homeSwipeActive && screen == Home && !isLocked)
        {
            homeScrollX = juce::jlimit(-420.0f, 40.0f, homeSwipeStartScroll + (e.position.x - homeSwipeStartX));
            layoutHomeIcons(); repaint();
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (homeSwipeActive && screen == Home && !isLocked)
        {
            homeSwipeActive = false;
            const float dx = e.position.x - homeSwipeStartX;
            if (dx < -45.0f) homePage = 1; else if (dx > 45.0f) homePage = 0;
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff050507));

        if (isLandscape())
        {
            auto phone = juce::Rectangle<float>(10.0f, 12.0f, getWidth() - 20.0f, getHeight() - 24.0f);
            g.setColour(juce::Colour(0xff0b0a0f)); g.fillRoundedRectangle(phone, 36.0f);
            g.setColour(juce::Colour(0xff71717a)); g.drawRoundedRectangle(phone, 36.0f, 3.8f);
            g.setColour(juce::Colours::black); g.drawRoundedRectangle(phone.reduced(3.2f), 33.0f, 2.4f);
            g.setColour(juce::Colours::black);
            g.fillRoundedRectangle(phone.getX() + 8.0f, phone.getCentreY() - 48.0f, 18.0f, 96.0f, 9.0f);
            return;
        }

        g.setColour(juce::Colour(0xff71717a));
        g.fillRoundedRectangle(6.0f, 130.0f, 5.0f, 34.0f, 2.0f);
        g.fillRoundedRectangle(6.0f, 185.0f, 5.0f, 58.0f, 2.0f);
        g.fillRoundedRectangle(6.0f, 255.0f, 5.0f, 58.0f, 2.0f);

        auto phone = juce::Rectangle<float>(12.0f, 10.0f, getWidth() - 24.0f, getHeight() - 20.0f);

        if (screen == Booting)
        {
            drawBootScreen(g, phone);
            return;
        }

        if (isLocked)
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b0f1a), phone.getTopLeft(), juce::Colour(0xff030407), phone.getBottomRight(), false));
            g.fillRoundedRectangle(phone, 44.0f);
            g.setColour(juce::Colour(0xff71717a)); g.drawRoundedRectangle(phone, 44.0f, 3.8f);
            g.setColour(juce::Colours::black); g.drawRoundedRectangle(phone.reduced(3.2f), 41.0f, 2.5f);

            g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            g.drawText(juce::Time::getCurrentTime().formatted("%A, %B %d"), phone.withTrimmedTop(64.0f).removeFromTop(24.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colours::white.withAlpha(0.95f)); g.setFont(juce::FontOptions(66.0f, juce::Font::bold));
            g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), phone.withTrimmedTop(86.0f).removeFromTop(76.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawText("AIRPLANE MODE  |  ALL FX BYPASSED", phone.withTrimmedTop(168.0f).removeFromTop(22.0f).toNearestInt(), juce::Justification::centred);

            auto drawNotif = [&](float y, const juce::String& app, const juce::String& ago, const juce::String& title, const juce::String& body, juce::Colour dotCol)
            {
                auto card = juce::Rectangle<float>(32.0f, y, getWidth() - 64.0f, 74.0f);
                g.setColour(juce::Colours::white.withAlpha(0.10f)); g.fillRoundedRectangle(card, 18.0f);
                g.setColour(juce::Colours::white.withAlpha(0.14f)); g.drawRoundedRectangle(card, 18.0f, 1.0f);
                g.setColour(dotCol); g.fillRoundedRectangle(card.getX() + 12.0f, card.getY() + 12.0f, 16.0f, 16.0f, 5.0f);
                g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
                g.drawText(app, static_cast<int>(card.getX() + 34), static_cast<int>(card.getY() + 11), 160, 16, juce::Justification::left);
                g.drawText(ago, static_cast<int>(card.getRight() - 74), static_cast<int>(card.getY() + 11), 62, 16, juce::Justification::right);
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                g.drawText(title, static_cast<int>(card.getX() + 14), static_cast<int>(card.getY() + 32), static_cast<int>(card.getWidth() - 28), 18, juce::Justification::left);
                g.setColour(juce::Colours::white.withAlpha(0.78f)); g.setFont(juce::FontOptions(11.5f));
                g.drawText(body, static_cast<int>(card.getX() + 14), static_cast<int>(card.getY() + 50), static_cast<int>(card.getWidth() - 28), 16, juce::Justification::left);
            };
            drawNotif(225.0f, "PORKCALL", "3m ago", "Missed Call: " + proc.callerName, "Secret codes: 808, 420, 911, 777, 999 (Fame!)", juce::Colour(0xff22c55e));
            drawNotif(312.0f, "INSTAMIX", "now", juce::String(instaReels.getFollowers()) + " Followers (" + instaReels.getFameTierName() + ")", "Go Live on your profile for producer tips!", juce::Colour(0xffdd2a7b));
            drawNotif(399.0f, "FL STUDIO", "1m ago", "CPU Load at 99% (42 Underruns)", "Too many Soundgoodizers & OTTs on Master", juce::Colour(0xfff97316));

            g.setColour(juce::Colours::white.withAlpha(0.45f)); g.setFont(juce::FontOptions(12.0f));
            g.drawText("Click Side Power Button -> to Wake", phone.withTrimmedTop(660.0f).removeFromTop(26.0f).toNearestInt(), juce::Justification::centred);
            return;
        }

        if (screen == Home)
        {
            if (proc.wallpaperIdx == 5 && customWallpaper.isValid())
            {
                juce::Path clip; clip.addRoundedRectangle(phone, 44.0f);
                g.saveState(); g.reduceClipRegion(clip);
                g.drawImage(customWallpaper, phone, juce::RectanglePlacement::fillDestination);
                g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillRect(phone); g.restoreState();
            }
            else
            {
                const juce::Colour c1s[5] = { juce::Colour(0xff1e1b4b), juce::Colour(0xff7c2d12), juce::Colour(0xff3b0764), juce::Colour(0xff064e3b), juce::Colour(0xff831843) };
                const juce::Colour c2s[5] = { juce::Colour(0xff0f172a), juce::Colour(0xffbe185d), juce::Colour(0xff0e7490), juce::Colour(0xff0f172a), juce::Colour(0xff312e81) };
                int idx = juce::jlimit(0, 4, proc.wallpaperIdx);
                g.setGradientFill(juce::ColourGradient(c1s[idx], phone.getTopLeft(), c2s[idx], phone.getBottomRight(), false));
                g.fillRoundedRectangle(phone, 44.0f);
            }
        }
        else
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff141824), phone.getTopLeft(), juce::Colour(0xff090b11), phone.getBottomRight(), false));
            g.fillRoundedRectangle(phone, 44.0f);
            if (screen == AppSat || screen == AppBit || screen == AppDel || screen == AppShp || screen == AppCandy || screen == AppPresets || screen == AppSettings || screen == CallAnswered || screen == CallDeclined)
            {
                auto card = juce::Rectangle<float>(26.0f, 96.0f, getWidth() - 52.0f, getHeight() - 156.0f);
                g.setColour(juce::Colours::white.withAlpha(0.035f)); g.fillRoundedRectangle(card, 22.0f);
                g.setColour(juce::Colours::white.withAlpha(0.08f)); g.drawRoundedRectangle(card, 22.0f, 1.0f);
            }
        }

        g.setColour(juce::Colour(0xff71717a)); g.drawRoundedRectangle(phone, 44.0f, 3.8f);
        g.setColour(juce::Colours::black); g.drawRoundedRectangle(phone.reduced(3.2f), 41.0f, 2.5f);

        const bool bypassed = proc.apvts.getRawParameterValue("bypass")->load() > 0.5f;
        const bool hasAudio = std::max(proc.peakL.load(), proc.peakR.load()) > 0.01f;
        auto island = juce::Rectangle<float>(phone.getCentreX() - 58.0f, phone.getY() + 14.0f, 116.0f, 24.0f);
        g.setColour(juce::Colours::black); g.fillRoundedRectangle(island, 12.0f);
        g.setColour(juce::Colour(0xff1e293b)); g.fillEllipse(island.getRight() - 18.0f, island.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.4f)); g.fillEllipse(island.getRight() - 16.0f, island.getCentreY() - 2.0f, 3.0f, 3.0f);

        if (bypassed)
        {
            g.setColour(juce::Colour(0xfff59e0b)); g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText("AIRPLANE", island.withTrimmedRight(18.0f).toNearestInt(), juce::Justification::centred);
        }
        else if (hasAudio)
        {
            g.setColour(juce::Colour(0xff22c55e)); g.fillEllipse(island.getX() + 10.0f, island.getCentreY() - 3.5f, 7.0f, 7.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f)); g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText("LIVE FX", island.withTrimmedLeft(12.0f).withTrimmedRight(16.0f).toNearestInt(), juce::Justification::centred);
        }

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(juce::Time::getCurrentTime().formatted("%I:%M"), 36, 19, 60, 20, juce::Justification::left);
        for (int i = 0; i < 4; ++i)
        {
            const float bh = 4.0f + i * 2.5f;
            g.setColour(bypassed ? juce::Colours::white.withAlpha(0.25f) : juce::Colours::white);
            g.fillRoundedRectangle(getWidth() - 96.0f + i * 4.5f, 33.0f - bh, 3.0f, bh, 1.0f);
        }
        auto bat = juce::Rectangle<float>(getWidth() - 68.0f, 22.0f, 24.0f, 12.0f);
        g.setColour(juce::Colours::white.withAlpha(0.6f)); g.drawRoundedRectangle(bat, 3.0f, 1.2f);
        g.fillRect(bat.getRight() + 1.0f, bat.getCentreY() - 2.5f, 2.0f, 5.0f);
        g.setColour(juce::Colour(0xff22c55e)); g.fillRoundedRectangle(bat.reduced(2.0f), 1.5f);

        if (screen == Home)
        {
            juce::Path sClip; sClip.addRoundedRectangle(phone.reduced(5.0f), 38.0f);
            g.saveState(); g.reduceClipRegion(sClip);

            auto cloutBox = juce::Rectangle<float>(34.0f + homeScrollX, 70.0f, getWidth() - 68.0f, 88.0f);
            g.setColour(juce::Colours::black.withAlpha(0.36f)); g.fillRoundedRectangle(cloutBox, 20.0f);
            g.setColour(juce::Colours::white.withAlpha(0.14f)); g.drawRoundedRectangle(cloutBox, 20.0f, 1.0f);
            g.setColour(juce::Colour(0xfff472b6)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText("INSTAMIX CLOUT TRACKER", static_cast<int>(cloutBox.getX() + 14), static_cast<int>(cloutBox.getY() + 10), 200, 14, juce::Justification::left);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
            g.drawText(juce::String(instaReels.getFollowers()) + " Followers", static_cast<int>(cloutBox.getX() + 14), static_cast<int>(cloutBox.getY() + 26), 280, 26, juce::Justification::left);
            g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText("Tier: " + instaReels.getFameTierName() + "   |   Swipe -> More", static_cast<int>(cloutBox.getX() + 14), static_cast<int>(cloutBox.getY() + 58), 310, 16, juce::Justification::left);

            auto arcBox = juce::Rectangle<float>(34.0f + homeScrollX + 380.0f, 70.0f, getWidth() - 68.0f, 88.0f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xaa7e22ce), arcBox.getTopLeft(), juce::Colour(0xaa0284c7), arcBox.getBottomRight(), false));
            g.fillRoundedRectangle(arcBox, 20.0f);
            g.setColour(juce::Colours::white.withAlpha(0.22f)); g.drawRoundedRectangle(arcBox, 20.0f, 1.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
            g.drawText("SOUNDBOARD & ARCADE", static_cast<int>(arcBox.getX() + 14), static_cast<int>(arcBox.getY() + 18), 280, 24, juce::Justification::left);
            g.setColour(juce::Colours::white.withAlpha(0.82f)); g.setFont(juce::FontOptions(11.5f));
            g.drawText("TagPad, SubwaySurf, Presets & Mini-Games", static_cast<int>(arcBox.getX() + 14), static_cast<int>(arcBox.getY() + 48), 310, 18, juce::Justification::left);

            g.restoreState();

            const float dotY = 608.0f, dcx = getWidth() * 0.5f;
            g.setColour(juce::Colours::white.withAlpha(homePage == 0 ? 0.95f : 0.30f)); g.fillEllipse(dcx - 10.0f, dotY, 7.0f, 7.0f);
            g.setColour(juce::Colours::white.withAlpha(homePage == 1 ? 0.95f : 0.30f)); g.fillEllipse(dcx + 4.0f, dotY, 7.0f, 7.0f);

            g.setColour(juce::Colours::white.withAlpha(0.15f));
            g.fillRoundedRectangle(24.0f, getHeight() - 142.0f, getWidth() - 48.0f, 94.0f, 28.0f);
            return;
        }

        if ((screen == AppFlappy || screen == AppSnake) && gameLoadProgress < 1.0f)
        {
            drawGameSplashScreen(g, juce::Rectangle<float>(30.0f, 105.0f, getWidth() - 60.0f, getHeight() - 165.0f));
            drawHeader(g, screen == AppFlappy ? "FlappyPork" : "PorkSnake");
            return;
        }

        if (screen == CallKeypad)
        {
            drawHeader(g, "PorkCall Keypad");
            if (cheatStatus.isNotEmpty())
            {
                g.setColour(juce::Colour(0xff4ade80)); g.setFont(juce::FontOptions(18.5f, juce::Font::bold));
                g.drawText(cheatStatus, 26, 112, getWidth() - 52, 38, juce::Justification::centred);
            }
            else
            {
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(dialedNumber.isEmpty() ? 18.0f : 30.0f, juce::Font::bold));
                g.drawText(dialedNumber.isEmpty() ? "808 / 420 / 911 / 777 / 999" : dialedNumber, 26, 112, getWidth() - 52, 38, juce::Justification::centred);
            }
        }
        else if (screen == CallIncoming || screen == CallAnswered || screen == CallDeclined)
        {
            const float cx = getWidth() * 0.5f, cy = (screen == CallIncoming) ? 225.0f : 148.0f, r = (screen == CallIncoming) ? 66.0f : 40.0f;
            if (screen == CallIncoming)
            {
                float pulse = 0.5f + 0.5f * std::sin(pulsePhase);
                g.setColour(juce::Colour(0xff22c55e).withAlpha(0.28f * (1.0f - pulse)));
                float pr = r + 10.0f + pulse * 28.0f; g.fillEllipse(cx - pr, cy - pr, pr * 2.0f, pr * 2.0f);
            }
            juce::Path clip; clip.addEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
            g.saveState(); g.reduceClipRegion(clip);
            if (callerImage.isValid()) g.drawImage(callerImage, cx - r, cy - r, r * 2.0f, r * 2.0f, 0, 0, callerImage.getWidth(), callerImage.getHeight());
            else { g.setColour(juce::Colour(0xff334155)); g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f); g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(r * 0.7f, juce::Font::bold)); g.drawText("JP", static_cast<int>(cx - r), static_cast<int>(cy - r), static_cast<int>(r * 2), static_cast<int>(r * 2), juce::Justification::centred); }
            g.restoreState();
        }
        else if (screen == AppSat)      drawHeader(g, "DeepFry");
        else if (screen == AppBit)      drawHeader(g, "PotatoFi");
        else if (screen == AppDel)      drawHeader(g, "EchoGram");
        else if (screen == AppShp)      drawHeader(g, "BeatBender (Draw!)");
        else if (screen == AppCandy)    drawHeader(g, "CandyCam");
        else if (screen == AppPresets)  drawHeader(g, "CloudVault Presets");
        else if (screen == AppSettings) drawHeader(g, "iSettings");
        else if (screen == AppFlappy)   drawHeader(g, "FlappyPork");
        else if (screen == AppSnake)    drawHeader(g, "PorkSnake");
    }

    void resized() override
    {
        if (isLandscape())
        {
            sidePowerBtn.setBounds(200, 3, 86, 8);
            homeBarBtn.setBounds(getWidth() / 2 - 75, getHeight() - 22, 150, 5);
            trapQ4.setBounds(38, 22, getWidth() - 62, getHeight() - 50);
            return;
        }

        sidePowerBtn.setBounds(getWidth() - 10, 200, 9, 86);
        homeBarBtn.setBounds(getWidth() / 2 - 65, getHeight() - 28, 130, 6);
        layoutHomeIcons();

        const auto appBounds = juce::Rectangle<int>(26, 56, getWidth() - 52, getHeight() - 104);
        const auto replicaBounds = appBounds.withTrimmedTop(24).withTrimmedBottom(20);
        instaReels.setBounds(appBounds); googolApp.setBounds(appBounds); subwayApp.setBounds(appBounds);
        rvoxApp.setBounds(replicaBounds); ozoneApp.setBounds(replicaBounds);
        halfApp.setBounds(replicaBounds); superApp.setBounds(replicaBounds);
        ottApp.setBounds(replicaBounds); rc20App.setBounds(replicaBounds);
        grossApp.setBounds(replicaBounds); tagPadApp.setBounds(replicaBounds);

        callerNameEditor.setBounds(44, 325, getWidth() - 88, 36);
        choosePhotoBtn.setBounds(42, 380, 74, 32); ringBtn.setBounds(122, 380, 82, 32);
        voicemailBtn.setBounds(210, 380, 78, 32); keypadOpenBtn.setBounds(294, 380, 70, 32);
        answerBtn.setBounds(72, 540, 92, 88); declineBtn.setBounds(242, 540, 92, 88);

        const int kw = 82, kh = 82, ksx = 66, ksy = 185;
        for (int i = 0; i < 12; ++i) dtmfKeys[i].setBounds(ksx + (i % 3) * 96, ksy + (i / 3) * 86, kw, kh);
        keypadBackBtn.setBounds(58, 565, 76, 36); keypadCallBtn.setBounds(getWidth() / 2 - 46, 540, 92, 88); keypadClearBtn.setBounds(getWidth() - 134, 565, 76, 36);

        wetLabel.setBounds(143, 210, 120, 20); wetSlider.setBounds(128, 230, 150, 150);
        sizeLabel.setBounds(40, 405, 100, 20); sizeSlider.setBounds(40, 425, 100, 100); dampLabel.setBounds(153, 405, 100, 20); dampSlider.setBounds(153, 425, 100, 100); widthLabel.setBounds(266, 405, 100, 20); widthSlider.setBounds(266, 425, 100, 100);
        dryLabel.setBounds(143, 220, 120, 20); drySlider.setBounds(128, 240, 150, 150); phoneFxToggle.setBounds(115, 435, 190, 32);
        hangUpBtn.setBounds(getWidth() / 2 - 46, 550, 92, 88);

        satOnToggle.setBounds(120, 110, 180, 28); satModeBox.setBounds(128, 155, 150, 32);
        satDriveLabel.setBounds(50, 235, 130, 20); satDriveSlider.setBounds(50, 260, 130, 130); satMixLabel.setBounds(226, 235, 130, 20); satMixSlider.setBounds(226, 260, 130, 130);

        bitOnToggle.setBounds(120, 110, 180, 28);
        bitDepthLabel.setBounds(50, 190, 130, 20); bitDepthSlider.setBounds(50, 215, 130, 130); bitRateLabel.setBounds(226, 190, 130, 20); bitRateSlider.setBounds(226, 215, 130, 130); bitMixLabel.setBounds(138, 380, 130, 20); bitMixSlider.setBounds(138, 405, 130, 130);

        delOnToggle.setBounds(115, 110, 190, 28); delPpToggle.setBounds(138, 145, 150, 28);
        delTimeLabel.setBounds(50, 205, 130, 20); delTimeSlider.setBounds(50, 230, 130, 130); delFbLabel.setBounds(226, 205, 130, 20); delFbSlider.setBounds(226, 230, 130, 130); delMixLabel.setBounds(138, 395, 130, 20); delMixSlider.setBounds(138, 420, 130, 130);

        shpOnToggle.setBounds(110, 108, 200, 28); shaperGraph.setBounds(36, 146, getWidth() - 72, 210);
        shpPresetBox.setBounds(38, 372, 175, 32); shpRateBox.setBounds(230, 372, 134, 32);
        shpMixLabel.setBounds(138, 430, 130, 20); shpMixSlider.setBounds(138, 452, 130, 130);

        candyModeBox.setBounds(93, 112, 220, 32); candyCam.setBounds(36, 160, getWidth() - 72, 450);
        for (int i = 0; i < 6; ++i) factoryPresetBtns[i].setBounds(48, 120 + i * 54, getWidth() - 96, 42);
        savePresetBtn.setBounds(48, 470, 146, 44); loadPresetBtn.setBounds(212, 470, 146, 44); presetStatusLbl.setBounds(30, 535, getWidth() - 60, 26);

        bypassToggle.setBounds(82, 120, 250, 30); masterLabel.setBounds(138, 178, 130, 20); masterSlider.setBounds(138, 200, 130, 130);
        wallpaperBox.setBounds(83, 355, 240, 34); loadWallpaperBtn.setBounds(83, 405, 240, 38);
        rebootPhoneBtn.setBounds(83, 495, 240, 44);

        flappyGame.setBounds(30, 105, getWidth() - 60, getHeight() - 165);
        snakeGame.setBounds(30, 105, getWidth() - 60, getHeight() - 165);
    }

private:
    void triggerReboot()
    {
        proc.resetAllSoundsAndFx();
        instaReels.resetUiAfterReboot();
        ringBtn.setButtonText("Ring: OFF");
        shpPresetBox.setSelectedId(1, juce::dontSendNotification);
        dialedNumber.clear();
        cheatStatus.clear();
        homePage = 0;
        homeScrollX = 0.0f;
        isLocked = false;
        isRebooting = true;
        bootProgress = 0.0f;
        setScreen(Booting);
    }

    void drawBootScreen(juce::Graphics& g, juce::Rectangle<float> phone)
    {
        // Pure OLED black screen inside titanium bezel
        g.setColour(juce::Colour(0xff020306));
        g.fillRoundedRectangle(phone, 44.0f);
        g.setColour(juce::Colour(0xff71717a));
        g.drawRoundedRectangle(phone, 44.0f, 3.8f);
        g.setColour(juce::Colours::black);
        g.drawRoundedRectangle(phone.reduced(3.2f), 41.0f, 2.5f);

        const float cx = phone.getCentreX();
        const float cy = phone.getCentreY() - 36.0f;

        // Smooth fade-in and fade-out at end of boot
        const float fadeIn  = juce::jlimit(0.0f, 1.0f, bootProgress / 0.16f);
        const float fadeOut = juce::jlimit(0.0f, 1.0f, (1.0f - bootProgress) / 0.12f);
        const float alpha   = fadeIn * fadeOut;
        const float pulse   = 0.5f + 0.5f * std::sin(bootProgress * 12.0f);

        // Ambient glow behind TrapPhone emblem
        const float glowR = 68.0f + pulse * 10.0f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38bdf8).withAlpha(0.24f * alpha), cx, cy,
                                               juce::Colours::transparentBlack, cx + glowR, cy + glowR, true));
        g.fillEllipse(cx - glowR, cy - glowR, glowR * 2.0f, glowR * 2.0f);

        // Glowing Phone + Audio Waveform Emblem
        auto emblem = juce::Rectangle<float>(cx - 32.0f, cy - 48.0f, 64.0f, 96.0f);
        g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
        g.drawRoundedRectangle(emblem, 15.0f, 3.5f);
        g.fillRoundedRectangle(cx - 11.0f, emblem.getY() + 7.0f, 22.0f, 4.5f, 2.2f);

        // Animated EQ bars inside the boot logo
        const float barHeights[5] = { 16.0f, 34.0f, 46.0f, 28.0f, 18.0f };
        for (int i = 0; i < 5; ++i)
        {
            const float wave = 0.70f + 0.30f * std::sin(bootProgress * 14.0f + i * 0.9f);
            const float bh = barHeights[i] * wave;
            const auto barCol = (i == 2) ? juce::Colour(0xff38bdf8) : juce::Colours::white;
            g.setColour(barCol.withAlpha(0.95f * alpha));
            g.fillRoundedRectangle(cx - 19.0f + i * 8.5f, cy + 4.0f - bh * 0.5f, 4.5f, bh, 2.2f);
        }

        // Brand Wordmark
        g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
        g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
        g.drawText("TrapPhone OS", static_cast<int>(phone.getX()), static_cast<int>(cy + 66.0f),
                   static_cast<int>(phone.getWidth()), 28, juce::Justification::centred);

        g.setColour(juce::Colours::white.withAlpha(0.55f * alpha));
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText(isRebooting ? "Rebooting & resetting all FX..." : "Starting PhoneVerb Studio...",
                   static_cast<int>(phone.getX()), static_cast<int>(cy + 96.0f),
                   static_cast<int>(phone.getWidth()), 20, juce::Justification::centred);

        // Sleek iOS-style white progress bar
        auto bar = juce::Rectangle<float>(cx - 88.0f, cy + 138.0f, 176.0f, 5.5f);
        g.setColour(juce::Colours::white.withAlpha(0.18f * alpha));
        g.fillRoundedRectangle(bar, 3.0f);
        g.setColour(juce::Colours::white.withAlpha(0.95f * alpha));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, bootProgress)), 3.0f);
    }

    void layoutHomeIcons()
    {
        const int w = 78, h = 92, sx = 34, dx = 86;
        const int p0 = static_cast<int>(std::round(homeScrollX)), p1 = p0 + 380;

        auto placePaged = [this, w, h](juce::Component& c, int x, int y)
        {
            c.setBounds(x, y, w, h);
            const float dist = std::abs(static_cast<float>(x + w / 2) - getWidth() * 0.5f);
            const float alpha = juce::jlimit(0.0f, 1.0f, 1.55f - (dist / 170.0f));
            c.setAlpha(alpha);
            c.setVisible(!isLocked && screen == Home && alpha > 0.04f);
        };

        // Page 0: 12 Studio FX Replicas
        placePaged(appRVox,  sx + p0,          178); placePaged(appOzone, sx + dx + p0,     178);
        placePaged(appHalf,  sx + dx * 2 + p0, 178); placePaged(appSuper, sx + dx * 3 + p0, 178);
        placePaged(appOtt,   sx + p0,          286); placePaged(appRc20,  sx + dx + p0,     286);
        placePaged(appGross, sx + dx * 2 + p0, 286); placePaged(appShp,   sx + dx * 3 + p0, 286);
        placePaged(appSat,   sx + p0,          394); placePaged(appBit,   sx + dx + p0,     394);
        placePaged(appDel,   sx + dx * 2 + p0, 394); placePaged(appCandy, sx + dx * 3 + p0, 394);

        // Page 1: Soundboard, Utilities & Arcade (including SubwaySurf)
        placePaged(appTagPad,   sx + p1,          178); placePaged(appPresets,  sx + dx + p1,     178);
        placePaged(appSettings, sx + dx * 2 + p1, 178);
        placePaged(appSubway,   sx + p1,          286); placePaged(appFlappy,   sx + dx + p1,     286);
        placePaged(appSnake,    sx + dx * 2 + p1, 286);

        // Pinned 4-App Bottom Dock
        const int dockY = getHeight() - 138;
        appPhone.setBounds(sx, dockY, w, h); appInsta.setBounds(sx + dx, dockY, w, h);
        appEq.setBounds(sx + dx * 2, dockY, w, h); appGoogol.setBounds(sx + dx * 3, dockY, w, h);
    }

    void drawGameSplashScreen(juce::Graphics& g, juce::Rectangle<float> area)
    {
        const bool isFlap = (screen == AppFlappy);
        g.setGradientFill(juce::ColourGradient(isFlap ? juce::Colour(0xff0284c7) : juce::Colour(0xff065f46), area.getTopLeft(),
                                               juce::Colour(0xff090b12), area.getBottomRight(), false));
        g.fillRoundedRectangle(area, 18.0f);
        g.setColour(juce::Colours::white.withAlpha(0.18f)); g.drawRoundedRectangle(area, 18.0f, 1.2f);
        g.setColour(juce::Colours::white.withAlpha(0.7f)); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("TRAPPHONE ARCADE", area.withTrimmedTop(110.0f).withHeight(18.0f).toNearestInt(), juce::Justification::centred);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(30.0f, juce::Font::bold));
        g.drawText(isFlap ? "FLAPPY PORK" : "PORK SNAKE", area.withTrimmedTop(135.0f).withHeight(40.0f).toNearestInt(), juce::Justification::centred);

        auto bar = juce::Rectangle<float>(area.getX() + 44.0f, area.getCentreY() + 26.0f, area.getWidth() - 88.0f, 10.0f);
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(bar, 5.0f);
        g.setColour(isFlap ? juce::Colour(0xfffacc15) : juce::Colour(0xff4ade80));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * gameLoadProgress), 5.0f);
        g.setColour(juce::Colours::white.withAlpha(0.65f)); g.setFont(juce::FontOptions(11.5f));
        g.drawText(isFlap ? "Inflating John Pork's wings..." : "Spawning neon apples...",
                   area.withTrimmedTop(area.getHeight() * 0.5f + 46.0f).withHeight(20.0f).toNearestInt(), juce::Justification::centred);
    }

    void drawHeader(juce::Graphics& g, const juce::String& title)
    {
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(18.5f, juce::Font::bold));
        g.drawText(title, 28, 60, getWidth() - 56, 28, juce::Justification::centred);
    }

    juce::Component* getActiveAppContainer()
    {
        switch (screen)
        {
            case AppInsta:  return &instaReels; case AppEQ:     return &trapQ4;
            case AppGoogol: return &googolApp;  case AppSubway: return &subwayApp;
            case AppRVox:   return &rvoxApp;    case AppOzone:  return &ozoneApp;
            case AppHalf:   return &halfApp;    case AppSuper:  return &superApp;
            case AppOTT:    return &ottApp;     case AppRC20:   return &rc20App;
            case AppGross:  return &grossApp;   case AppTagPad: return &tagPadApp;
            case AppCandy:  return &candyCam;   case AppFlappy: return &flappyGame;
            case AppSnake:  return &snakeGame;  default:        return nullptr;
        }
    }

    void timerCallback() override
    {
        const bool is30HzTick = ((tickCounter++ & 1) == 0);
        pulsePhase += 0.06f;

        if (proc.stateReloadedFlag.exchange(false, std::memory_order_acq_rel))
        {
            instaReels.syncFromPersistentState();
            callerNameEditor.setText(proc.callerName, false);
            wallpaperBox.setSelectedId(proc.wallpaperIdx + 1, juce::dontSendNotification);
            if (proc.callerImagePath.isNotEmpty()) callerImage = juce::ImageFileFormat::loadFrom(juce::File(proc.callerImagePath));
            if (proc.wallpaperPath.isNotEmpty()) customWallpaper = juce::ImageFileFormat::loadFrom(juce::File(proc.wallpaperPath));
            repaint();
        }

        if (screen == Booting)
        {
            bootProgress += isRebooting ? 0.0085f : 0.011f;
            if (bootProgress >= 1.0f)
            {
                bootProgress = 1.0f;
                isRebooting = false;
                setScreen(Home);
                return;
            }
            repaint();
            return;
        }

        if (std::abs(animWidth - targetWidth) > 1.5f || std::abs(animHeight - targetHeight) > 1.5f)
        {
            animWidth  += (targetWidth  - animWidth)  * 0.34f;
            animHeight += (targetHeight - animHeight) * 0.34f;
            if (std::abs(animWidth - targetWidth) < 2.0f)   animWidth = targetWidth;
            if (std::abs(animHeight - targetHeight) < 2.0f) animHeight = targetHeight;
            setSize(static_cast<int>(std::round(animWidth)), static_cast<int>(std::round(animHeight)));
        }

        if (appTransition < 1.0f)
        {
            appTransition = std::min(1.0f, appTransition + 0.09f);
            const float ease = 1.0f - std::pow(1.0f - appTransition, 3.0f);
            if (auto* active = getActiveAppContainer())
            {
                if (appTransition >= 0.999f) { active->setTransform(juce::AffineTransform()); active->setAlpha(1.0f); }
                else
                {
                    const float sc = 0.91f + 0.09f * ease;
                    active->setTransform(juce::AffineTransform::scale(sc, sc, active->getX() + active->getWidth() * 0.5f, active->getY() + active->getHeight() * 0.5f));
                    active->setAlpha(ease);
                }
            }
        }

        if (is30HzTick && !isLocked && proc.apvts.getRawParameterValue("bypass")->load() < 0.5f)
            instaReels.registerTrapPhoneUsage(std::max(proc.peakL.load(), proc.peakR.load()) > 0.015f);

        if (isLocked) { if (is30HzTick) repaint(); return; }

        if (screen == Home)
        {
            if (!homeSwipeActive)
            {
                const float targetX = homePage * -380.0f;
                if (std::abs(targetX - homeScrollX) > 0.5f)
                {
                    homeScrollX += (targetX - homeScrollX) * 0.24f;
                    if (std::abs(targetX - homeScrollX) <= 0.6f) homeScrollX = targetX;
                    layoutHomeIcons();
                }
            }
            if (is30HzTick)
            {
                appPhone.isActiveDot = proc.apvts.getRawParameterValue("rev_wet")->load() > 0.01f;
                appInsta.isActiveDot = proc.apvts.getRawParameterValue("insta_scroll")->load() > 0.5f;
                appEq.isActiveDot    = proc.apvts.getRawParameterValue("eq_on")->load() > 0.5f;
                appShp.isActiveDot   = proc.apvts.getRawParameterValue("shp_on")->load() > 0.5f;
                appRVox.isActiveDot  = proc.apvts.getRawParameterValue("rvox_on")->load() > 0.5f;
                appOzone.isActiveDot = proc.apvts.getRawParameterValue("oz_on")->load() > 0.5f;
                appHalf.isActiveDot  = proc.apvts.getRawParameterValue("ht_on")->load() > 0.5f;
                appSuper.isActiveDot = proc.apvts.getRawParameterValue("sm_on")->load() > 0.5f;
                appOtt.isActiveDot   = proc.apvts.getRawParameterValue("ott_on")->load() > 0.5f;
                appRc20.isActiveDot  = proc.apvts.getRawParameterValue("rc_on")->load() > 0.5f;
                appGross.isActiveDot = proc.apvts.getRawParameterValue("gb_on")->load() > 0.5f;
                appSat.isActiveDot   = proc.apvts.getRawParameterValue("sat_on")->load() > 0.5f;
                appBit.isActiveDot   = proc.apvts.getRawParameterValue("bit_on")->load() > 0.5f;
                appDel.isActiveDot   = proc.apvts.getRawParameterValue("del_on")->load() > 0.5f;
            }
            repaint();
            return;
        }

        if ((screen == AppFlappy || screen == AppSnake) && gameLoadProgress < 1.0f)
        {
            gameLoadProgress = std::min(1.0f, gameLoadProgress + 0.024f);
            if (gameLoadProgress >= 1.0f) { appTransition = 0.0f; updateVisibility(); if (screen == AppSnake) snakeGame.grabKeyboardFocus(); }
            repaint();
            return;
        }

        if (screen == AppEQ) { trapQ4.tick(); return; }

        if (is30HzTick)
        {
            if      (screen == AppInsta)  instaReels.tick();
            else if (screen == AppSubway) subwayApp.tick();
            else if (screen == AppGoogol) googolApp.tick();
            else if (screen == AppRVox)   rvoxApp.tick();
            else if (screen == AppOzone)  ozoneApp.tick();
            else if (screen == AppHalf)   halfApp.tick();
            else if (screen == AppOTT)    ottApp.tick();
            else if (screen == AppRC20)   rc20App.tick();
            else if (screen == AppGross)  grossApp.tick();
            else if (screen == AppTagPad) tagPadApp.tick();
            else if (screen == AppShp)    shaperGraph.repaint();
            else if (screen == AppCandy)  candyCam.tick();
            else if (screen == AppFlappy) flappyGame.tick();
            else if (screen == AppSnake)  snakeGame.tick();
            else repaint();
        }
    }

    void updateTargetSize()
    {
        targetWidth  = isLandscape() ? 940.0f : 406.0f;
        targetHeight = isLandscape() ? 540.0f : 780.0f;
    }

    void setScreen(Screen s)
    {
        if (auto* prev = getActiveAppContainer()) { prev->setTransform(juce::AffineTransform()); prev->setAlpha(1.0f); }
        screen = s; appTransition = 0.0f;
        gameLoadProgress = (s == AppFlappy || s == AppSnake) ? 0.0f : 1.0f;
        updateTargetSize(); updateVisibility();
        if (s == AppGoogol) googolApp.grabKeyboardFocus();
    }

    void updateVisibility()
    {
        const bool u = !isLocked && (screen != Booting);
        homeBarBtn.setVisible(u);
        auto show = [u](bool cond) { return u && cond; };

        const bool isHome  = show(screen == Home), isInc = show(screen == CallIncoming), isAns = show(screen == CallAnswered);
        const bool isDec   = show(screen == CallDeclined), isKey = show(screen == CallKeypad);
        const bool isInsta = show(screen == AppInsta), isEQ = show(screen == AppEQ), isGoo = show(screen == AppGoogol);
        const bool isSub   = show(screen == AppSubway);
        const bool isRVox  = show(screen == AppRVox), isOz = show(screen == AppOzone), isHt = show(screen == AppHalf), isSm = show(screen == AppSuper);
        const bool isOtt   = show(screen == AppOTT), isRc = show(screen == AppRC20), isGb = show(screen == AppGross), isTag = show(screen == AppTagPad);
        const bool isSat   = show(screen == AppSat), isBit = show(screen == AppBit), isDel = show(screen == AppDel), isShp = show(screen == AppShp);
        const bool isCandy = show(screen == AppCandy), isPre = show(screen == AppPresets), isSet = show(screen == AppSettings);
        const bool isFlap  = show(screen == AppFlappy && gameLoadProgress >= 1.0f);
        const bool isSnk   = show(screen == AppSnake  && gameLoadProgress >= 1.0f);

        appPhone.setVisible(isHome); appInsta.setVisible(isHome); appEq.setVisible(isHome); appGoogol.setVisible(isHome);
        if (isHome) layoutHomeIcons();
        else
        {
            appRVox.setVisible(false); appOzone.setVisible(false); appHalf.setVisible(false); appSuper.setVisible(false);
            appOtt.setVisible(false); appRc20.setVisible(false); appGross.setVisible(false); appTagPad.setVisible(false);
            appShp.setVisible(false); appSat.setVisible(false); appBit.setVisible(false); appDel.setVisible(false);
            appCandy.setVisible(false); appPresets.setVisible(false); appSettings.setVisible(false);
            appSubway.setVisible(false); appFlappy.setVisible(false); appSnake.setVisible(false);
        }

        instaReels.setVisible(isInsta);
        instaReels.setAppActive(isInsta);
        subwayApp.setVisible(isSub);
        subwayApp.setAppActive(isSub);

        trapQ4.setVisible(isEQ); googolApp.setVisible(isGoo);
        rvoxApp.setVisible(isRVox); ozoneApp.setVisible(isOz); halfApp.setVisible(isHt); superApp.setVisible(isSm);
        ottApp.setVisible(isOtt); rc20App.setVisible(isRc); grossApp.setVisible(isGb); tagPadApp.setVisible(isTag);

        callerNameEditor.setVisible(isInc); choosePhotoBtn.setVisible(isInc); ringBtn.setVisible(isInc);
        voicemailBtn.setVisible(isInc); keypadOpenBtn.setVisible(isInc); answerBtn.setVisible(isInc); declineBtn.setVisible(isInc);
        for (auto& k : dtmfKeys) k.setVisible(isKey);
        keypadClearBtn.setVisible(isKey); keypadBackBtn.setVisible(isKey); keypadCallBtn.setVisible(isKey);

        wetSlider.setVisible(isAns); wetLabel.setVisible(isAns); sizeSlider.setVisible(isAns); sizeLabel.setVisible(isAns); dampSlider.setVisible(isAns); dampLabel.setVisible(isAns); widthSlider.setVisible(isAns); widthLabel.setVisible(isAns);
        drySlider.setVisible(isDec); dryLabel.setVisible(isDec); phoneFxToggle.setVisible(isDec); hangUpBtn.setVisible(isAns || isDec);

        satOnToggle.setVisible(isSat); satModeBox.setVisible(isSat); satDriveSlider.setVisible(isSat); satDriveLabel.setVisible(isSat); satMixSlider.setVisible(isSat); satMixLabel.setVisible(isSat);
        bitOnToggle.setVisible(isBit); bitDepthSlider.setVisible(isBit); bitDepthLabel.setVisible(isBit); bitRateSlider.setVisible(isBit); bitRateLabel.setVisible(isBit); bitMixSlider.setVisible(isBit); bitMixLabel.setVisible(isBit);
        delOnToggle.setVisible(isDel); delPpToggle.setVisible(isDel); delTimeSlider.setVisible(isDel); delTimeLabel.setVisible(isDel); delFbSlider.setVisible(isDel); delFbLabel.setVisible(isDel); delMixSlider.setVisible(isDel); delMixLabel.setVisible(isDel);
        shpOnToggle.setVisible(isShp); shaperGraph.setVisible(isShp); shpPresetBox.setVisible(isShp); shpRateBox.setVisible(isShp); shpMixSlider.setVisible(isShp); shpMixLabel.setVisible(isShp);
        candyCam.setVisible(isCandy); candyModeBox.setVisible(isCandy);
        for (auto& b : factoryPresetBtns) b.setVisible(isPre); savePresetBtn.setVisible(isPre); loadPresetBtn.setVisible(isPre); presetStatusLbl.setVisible(isPre);
        bypassToggle.setVisible(isSet); masterSlider.setVisible(isSet); masterLabel.setVisible(isSet); wallpaperBox.setVisible(isSet); loadWallpaperBtn.setVisible(isSet); rebootPhoneBtn.setVisible(isSet);
        flappyGame.setVisible(isFlap); snakeGame.setVisible(isSnk);

        resized(); repaint();
    }

    void openPhotoChooser(bool isWallpaper)
    {
        fileChooser = std::make_unique<juce::FileChooser>(isWallpaper ? "Choose Wallpaper" : "Choose Caller Photo", juce::File(), "*.png;*.jpg;*.jpeg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, isWallpaper](const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f.existsAsFile())
                {
                    if (isWallpaper) { proc.wallpaperPath = f.getFullPathName(); customWallpaper = juce::ImageFileFormat::loadFrom(f); proc.wallpaperIdx = 5; wallpaperBox.setSelectedId(6, juce::dontSendNotification); }
                    else { proc.callerImagePath = f.getFullPathName(); callerImage = juce::ImageFileFormat::loadFrom(f); }
                    repaint();
                }
            });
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

    StudioLookAndFeel studioLnf;
    PhoneVerbAudioProcessor& proc;
    Screen screen = Booting;
    bool isLocked = false, homeSwipeActive = false, isRebooting = false;
    int homePage = 0, tickCounter = 0;
    float pulsePhase = 0.0f, homeScrollX = 0.0f, homeSwipeStartX = 0.0f, homeSwipeStartScroll = 0.0f;
    float animWidth = 406.0f, animHeight = 780.0f, targetWidth = 406.0f, targetHeight = 780.0f;
    float appTransition = 1.0f, gameLoadProgress = 1.0f, bootProgress = 0.0f;

    juce::String dialedNumber, cheatStatus;
    juce::Image callerImage, customWallpaper;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::TextButton sidePowerBtn, homeBarBtn;
    TrapIconButton appPhone, appInsta, appEq, appGoogol, appSubway;
    TrapIconButton appRVox, appOzone, appHalf, appSuper, appOtt, appRc20, appGross, appShp;
    TrapIconButton appSat, appBit, appDel, appCandy, appTagPad, appPresets, appSettings, appFlappy, appSnake;

    InstaMixReelsComponent instaReels;
    TrapQ4Component trapQ4;
    GoogolDinoApp googolApp;
    SubwaySurfersApp subwayApp;
    RVoxReplicaApp rvoxApp;
    OzoneReplicaApp ozoneApp;
    HalfTimeReplicaApp halfApp;
    SupermassiveReplicaApp superApp;
    OTTReplicaApp ottApp;
    RC20ReplicaApp rc20App;
    GrossBeatReplicaApp grossApp;
    TagPadApp tagPadApp;
    ShaperGraphComponent shaperGraph;
    CandyCamComponent candyCam;
    FlappyPorkGame flappyGame;
    PorkSnakeGame snakeGame;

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
    juce::ToggleButton bypassToggle; juce::Slider masterSlider; juce::Label masterLabel; juce::ComboBox wallpaperBox; juce::TextButton loadWallpaperBtn, rebootPhoneBtn;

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
