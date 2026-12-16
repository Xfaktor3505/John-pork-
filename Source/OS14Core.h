#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <functional>
#include <vector>

// ==============================================================================
// Liquid Glass Rendering Helpers (TrapPhone OS 17)
// ==============================================================================
namespace OS14Glass
{
    inline void fillGlassPanel(juce::Graphics& g, juce::Rectangle<float> r, float radius,
                               juce::Colour tint = juce::Colour(0xff0f172a), float baseAlpha = 0.72f)
    {
        // Deep frosted glass body
        g.setGradientFill(juce::ColourGradient(tint.brighter(0.18f).withAlpha(baseAlpha), r.getTopLeft(),
                                               tint.darker(0.35f).withAlpha(std::min(0.95f, baseAlpha + 0.14f)), r.getBottomRight(), false));
        g.fillRoundedRectangle(r, radius);

        // Specular top-edge liquid sheen
        juce::Path clip; clip.addRoundedRectangle(r, radius);
        g.saveState();
        g.reduceClipRegion(clip);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.20f), r.getX(), r.getY(),
                                               juce::Colours::transparentBlack, r.getX(), r.getY() + r.getHeight() * 0.38f, false));
        g.fillRect(r.withHeight(r.getHeight() * 0.38f));
        g.restoreState();

        // Crisp refractive outer rim + subtle inner highlight
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.45f), r.getTopLeft(),
                                               juce::Colours::white.withAlpha(0.12f), r.getBottomRight(), false));
        g.drawRoundedRectangle(r, radius, 1.35f);
    }
}

// ==============================================================================
// OS 14-17 Shared State (Hardware, Durability, Control Center, Macros, Telemetry)
// ==============================================================================
struct OS14State
{
    // Control Center & Hardware
    std::atomic<int>   cellBars       { 4 };     // 4=5G(Clean), 3=4G, 2=3G, 1=1Bar(Crunch), 0=SOS
    std::atomic<float> brightness     { 0.5f };  // 0..1 (High-end air & shimmer)
    std::atomic<int>   speakerSim     { 0 };     // 0=Studio, 1=Civic06, 2=ClubBath, 3=GasStation, 4=AirPods, 5=PhoneOnBed
    std::atomic<bool>  dndMode        { false }; // Soft low-pass + mute banners
    std::atomic<bool>  rotationLock   { false }; // Prevents landscape flip
    std::atomic<int>   silentMode     { 0 };     // 0=Off, 1=Dim(-12dB), 2=MonoCheck
    std::atomic<float> sideDriveDb    { 0.0f };  // -6..+12 dB from Vol Up/Down
    std::atomic<int>   magSafeCase    { 0 };     // 0=None, 1=TubePack, 2=OtterBoxClip, 3=VintageClear

    // OS 17 Global Parallel Mix, Auto-Gain & Focus Mode
    std::atomic<float> parallelMix    { 1.0f };  // 0..1 Global Dry/Wet
    std::atomic<bool>  autoGainOn     { false }; // RMS Auto-Gain Match
    std::atomic<int>   focusMode      { 0 };     // 0=All, 1=Vocal, 2=808/Drums, 3=Mastering, 4=Brainrot

    // OS 17 Live Mix Telemetry (Powers Stocks Candlestick App & Mini-Widgets)
    std::atomic<float> liveLufs       { -24.0f };
    std::atomic<float> liveSubEnergy  { 0.0f };
    std::atomic<float> liveStereoWidth{ 0.5f };
    std::atomic<float> liveClipRate   { 0.0f };

    // Durability Physics
    std::atomic<float> batteryPct     { 100.0f };
    std::atomic<bool>  isCharging     { false };
    std::atomic<int>   crackLevel     { 0 };     // 0..3
    std::atomic<float> waterLevel     { 0.0f };  // 0..1
    std::atomic<bool>  inBagOfRice    { false };

    // Jailbreak Mode
    std::atomic<bool>  jailbreakOn    { false }; // Uncapped 200% DSP + iOS 6 Retro Skin

    // Creative App Params
    std::atomic<bool>  mapsOn         { false };
    std::atomic<float> mapsX          { 0.0f };
    std::atomic<float> mapsY          { 0.2f };
    std::atomic<bool>  mapsDriveBy    { false };

    std::atomic<int>   weatherMode    { 0 };     // 0=Clear, 1=Rain, 2=Blizzard, 3=Heatwave, 4=Storm
    std::atomic<float> weatherMix     { 0.55f };

    std::atomic<bool>  camOn          { false };
    std::atomic<int>   camZoom        { 1 };     // 0=0.5x, 1=1x, 2=5x
    std::atomic<bool>  camSloMo       { false };
    std::atomic<bool>  camCinematic   { false };
    std::atomic<float> camFlashEnv    { 0.0f };

    std::atomic<bool>  radarAlarmOn   { false };
    std::atomic<int>   walletCard     { 0 };     // 0=None, 1=BlackAmex, 2=AppleCard, 3=DeclinedDebit, 4=EBTClip, 5=GiftCardTape

    // Analytics & Project Notes
    std::atomic<int>   mixingTicks    { 0 };
    std::atomic<int>   brainrotTicks  { 0 };
    juce::String       projectNotes   { "BPM / Key / Mix Notes:\n- Keep 808 tuned\n- Check CarPlay Civic 06 before export" };

    // Reactive Banner
    juce::String bannerApp, bannerTitle, bannerBody;
    float bannerTimer = 0.0f;

    void pushBanner(const juce::String& app, const juce::String& title, const juce::String& body)
    {
        if (dndMode.load()) return;
        bannerApp = app; bannerTitle = title; bannerBody = body;
        bannerTimer = 3.2f;
    }

    void resetAll()
    {
        cellBars.store(4); brightness.store(0.5f); speakerSim.store(0);
        dndMode.store(false); rotationLock.store(false); silentMode.store(0);
        sideDriveDb.store(0.0f); magSafeCase.store(0);
        parallelMix.store(1.0f); autoGainOn.store(false); focusMode.store(0);
        batteryPct.store(100.0f); isCharging.store(false);
        crackLevel.store(0); waterLevel.store(0.0f); inBagOfRice.store(false);
        mapsOn.store(false); mapsDriveBy.store(false);
        weatherMode.store(0); camOn.store(false); camSloMo.store(false);
        camCinematic.store(false); radarAlarmOn.store(false); walletCard.store(0);
    }
};

// ==============================================================================
// OS 14-17 Audio DSP Engine (Lightweight, Zero-Allocation in processBlock)
// ==============================================================================
class OS14DSP
{
public:
    void prepare(double sampleRate)
    {
        sr = std::max(8000.0, sampleRate);
        const int maxD = static_cast<int>(sr * 0.15) + 32;
        dopplerBuf[0].assign(maxD, 0.0f);
        dopplerBuf[1].assign(maxD, 0.0f);
        dopplerW = 0;
        reset();
    }

    void reset()
    {
        lpState[0] = lpState[1] = 0.0f;
        hpState[0] = hpState[1] = 0.0f;
        airState[0] = airState[1] = 0.0f;
        bathState[0] = bathState[1] = 0.0f;
        holdL = holdR = 0.0f;
        crushCnt = 0;
        phase = 0.0;
        driveByPhase = 0.0;
        alarmPhase = 0.0;
        noiseSeed = 22222u;
        std::fill(dopplerBuf[0].begin(), dopplerBuf[0].end(), 0.0f);
        std::fill(dopplerBuf[1].begin(), dopplerBuf[1].end(), 0.0f);
    }

    static bool isAnyActive(const OS14State& st)
    {
        return std::abs(st.sideDriveDb.load(std::memory_order_relaxed)) > 0.05f
            || st.magSafeCase.load(std::memory_order_relaxed) != 0
            || st.weatherMode.load(std::memory_order_relaxed) != 0
            || st.mapsOn.load(std::memory_order_relaxed)
            || st.camOn.load(std::memory_order_relaxed)
            || std::abs(st.brightness.load(std::memory_order_relaxed) - 0.5f) > 0.02f
            || st.cellBars.load(std::memory_order_relaxed) < 4
            || st.isCharging.load(std::memory_order_relaxed)
            || st.batteryPct.load(std::memory_order_relaxed) < 20.0f
            || st.crackLevel.load(std::memory_order_relaxed) > 0
            || st.waterLevel.load(std::memory_order_relaxed) > 0.01f
            || st.speakerSim.load(std::memory_order_relaxed) != 0
            || st.dndMode.load(std::memory_order_relaxed)
            || st.radarAlarmOn.load(std::memory_order_relaxed)
            || st.walletCard.load(std::memory_order_relaxed) != 0
            || st.silentMode.load(std::memory_order_relaxed) != 0;
    }

    void processSample(float& l, float& r, OS14State& st, double bpm)
    {
        const float jbMult = st.jailbreakOn.load(std::memory_order_relaxed) ? 1.85f : 1.0f;

        // 1. Side Volume Drive
        const float driveDb = st.sideDriveDb.load(std::memory_order_relaxed);
        if (std::abs(driveDb) > 0.05f)
        {
            const float g = juce::Decibels::decibelsToGain(driveDb);
            l = std::tanh(l * g);
            r = std::tanh(r * g);
        }

        // 2. MagSafe Analog Color
        const int ms = st.magSafeCase.load(std::memory_order_relaxed);
        if (ms == 1)
        {
            const float d = 1.6f * jbMult;
            l = std::tanh(l * d + 0.08f * l * l);
            r = std::tanh(r * d + 0.08f * r * r);
        }
        else if (ms == 2)
        {
            const float d = 2.2f * jbMult;
            l = juce::jlimit(-0.82f, 0.82f, l * d);
            r = juce::jlimit(-0.82f, 0.82f, r * d);
        }
        else if (ms == 3)
        {
            lpState[0] += 0.25f * (l - lpState[0]);
            lpState[1] += 0.25f * (r - lpState[1]);
            l = std::tanh(lpState[0] * 1.25f);
            r = std::tanh(lpState[1] * 1.25f);
        }

        // 3. Weather Texture Engine
        const int wMode = st.weatherMode.load(std::memory_order_relaxed);
        if (wMode > 0)
        {
            const float wMix = st.weatherMix.load(std::memory_order_relaxed);
            const float n = nextNoise();
            if (wMode == 1)
            {
                lpState[0] += 0.16f * (l - lpState[0]);
                lpState[1] += 0.16f * (r - lpState[1]);
                const float rain = n * 0.025f * wMix;
                l = l * (1.0f - wMix * 0.65f) + lpState[0] * (wMix * 0.65f) + rain;
                r = r * (1.0f - wMix * 0.65f) + lpState[1] * (wMix * 0.65f) - rain * 0.8f;
            }
            else if (wMode == 2)
            {
                hpState[0] += 0.15f * (l - hpState[0]);
                hpState[1] += 0.15f * (r - hpState[1]);
                const float hiL = l - hpState[0], hiR = r - hpState[1];
                l += hiL * wMix * 0.7f * jbMult + n * 0.012f * wMix;
                r += hiR * wMix * 0.7f * jbMult + n * 0.012f * wMix;
            }
            else if (wMode == 3)
            {
                l = l * (1.0f - wMix * 0.6f) + std::tanh(l * (2.5f * jbMult)) * (wMix * 0.6f);
                r = r * (1.0f - wMix * 0.6f) + std::tanh(r * (2.5f * jbMult)) * (wMix * 0.6f);
            }
            else if (wMode == 4)
            {
                bathState[0] = bathState[0] * 0.92f + l * 0.08f;
                bathState[1] = bathState[1] * 0.92f + r * 0.08f;
                l = l * (1.0f - wMix * 0.45f) + bathState[0] * (wMix * 1.1f);
                r = r * (1.0f - wMix * 0.45f) + bathState[1] * (wMix * 1.1f);
            }
        }

        // 4. Maps 3D Spatial & Doppler Panner
        if (st.mapsOn.load(std::memory_order_relaxed) && !dopplerBuf[0].empty())
        {
            float mx = st.mapsX.load(std::memory_order_relaxed);
            float my = st.mapsY.load(std::memory_order_relaxed);
            if (st.mapsDriveBy.load(std::memory_order_relaxed))
            {
                driveByPhase += (bpm / 240.0) / sr;
                if (driveByPhase >= 1.0) driveByPhase -= 1.0;
                mx = std::sin(static_cast<float>(driveByPhase * juce::MathConstants<double>::twoPi));
                my = 0.25f + 0.55f * std::cos(static_cast<float>(driveByPhase * juce::MathConstants<double>::twoPi));
            }
            const float dist = juce::jlimit(0.05f, 1.4f, std::sqrt(mx * mx + my * my));
            const int bufSz = static_cast<int>(dopplerBuf[0].size());
            dopplerBuf[0][dopplerW] = l;
            dopplerBuf[1][dopplerW] = r;
            const int dSamp = juce::jlimit(1, bufSz - 2, static_cast<int>(dist * 0.035 * sr));
            const int rIdx = (dopplerW - dSamp + bufSz) % bufSz;
            float dl = dopplerBuf[0][rIdx], dr = dopplerBuf[1][rIdx];
            dopplerW = (dopplerW + 1) % bufSz;

            const float panR = juce::jlimit(0.0f, 1.0f, 0.5f * (mx + 1.0f));
            const float panL = 1.0f - panR;
            const float atten = 1.0f / (1.0f + dist * 0.65f);
            l = dl * panL * 1.4f * atten;
            r = dr * panR * 1.4f * atten;
        }

        // 5. Camera Live Concert Phone Mic
        if (st.camOn.load(std::memory_order_relaxed))
        {
            const int z = st.camZoom.load(std::memory_order_relaxed);
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r);
            const float width = (z == 0) ? 1.65f : (z == 2 ? 0.35f : 1.0f);
            l = std::tanh((mid + side * width) * 1.4f);
            r = std::tanh((mid - side * width) * 1.4f);
            if (st.camCinematic.load(std::memory_order_relaxed))
            {
                bathState[0] = bathState[0] * 0.88f + l * 0.12f;
                bathState[1] = bathState[1] * 0.88f + r * 0.12f;
                l = l * 0.65f + bathState[0] * 0.55f;
                r = r * 0.65f + bathState[1] * 0.55f;
            }
            float fl = st.camFlashEnv.load(std::memory_order_relaxed);
            if (fl > 0.001f)
            {
                l *= (1.0f + fl * 1.2f);
                r *= (1.0f + fl * 1.2f);
                st.camFlashEnv.store(fl * 0.996f, std::memory_order_relaxed);
            }
        }

        // 6. Control Center Brightness (Air/High-Shelf)
        const float bright = st.brightness.load(std::memory_order_relaxed);
        if (std::abs(bright - 0.5f) > 0.02f)
        {
            airState[0] += 0.22f * (l - airState[0]);
            airState[1] += 0.22f * (r - airState[1]);
            const float amt = (bright - 0.5f) * 1.4f * jbMult;
            l += (l - airState[0]) * amt;
            r += (r - airState[1]) * amt;
        }

        // 7. Cell Signal Codec Crunch (5G -> 1 Bar / SOS)
        const int bars = st.cellBars.load(std::memory_order_relaxed);
        if (bars < 4)
        {
            const int ds = (bars == 3) ? 2 : (bars == 2 ? 4 : (bars == 1 ? 8 : 14));
            if (++crushCnt >= ds)
            {
                crushCnt = 0;
                const float bits = (bars == 3) ? 12.0f : (bars == 2 ? 9.0f : (bars == 1 ? 6.0f : 4.0f));
                const float lv = std::pow(2.0f, bits) - 1.0f;
                holdL = std::round(l * lv) / lv;
                holdR = std::round(r * lv) / lv;
            }
            const float drop = (bars <= 1 && (nextNoise() > 0.96f)) ? 0.15f : 1.0f;
            l = holdL * drop;
            r = holdR * drop;
        }

        // 8. Durability Physics
        const float bat = st.batteryPct.load(std::memory_order_relaxed);
        if (st.isCharging.load(std::memory_order_relaxed))
        {
            l = std::tanh(l * 1.25f);
            r = std::tanh(r * 1.25f);
        }
        else if (bat < 20.0f)
        {
            const float sag = juce::jlimit(0.15f, 1.0f, bat / 20.0f);
            l = std::tanh(l * (1.8f - sag * 0.8f)) * (0.65f + 0.35f * sag);
            r = std::tanh(r * (1.8f - sag * 0.8f)) * (0.65f + 0.35f * sag);
        }

        const int cracks = st.crackLevel.load(std::memory_order_relaxed);
        if (cracks > 0 && nextNoise() > (0.996f - cracks * 0.004f)) { l *= -0.4f; r *= -0.4f; }

        const float water = st.waterLevel.load(std::memory_order_relaxed);
        if (water > 0.01f)
        {
            phase += 4.5 / sr;
            if (phase > 6.2831853) phase -= 6.2831853;
            const float cut = juce::jlimit(0.015f, 0.35f, (1.0f - water * 0.92f) * (0.85f + 0.15f * std::sin(static_cast<float>(phase))));
            lpState[0] += cut * (l - lpState[0]);
            lpState[1] += cut * (r - lpState[1]);
            l = l * (1.0f - water) + lpState[0] * water;
            r = r * (1.0f - water) + lpState[1] * water;
        }

        // 9. CarPlay / AirPlay Speaker Simulator
        const int spk = st.speakerSim.load(std::memory_order_relaxed);
        if (spk == 1)
        {
            lpState[0] += 0.06f * (l - lpState[0]); lpState[1] += 0.06f * (r - lpState[1]);
            l = std::tanh(l + lpState[0] * 1.35f) * 0.9f; r = std::tanh(r + lpState[1] * 1.35f) * 0.9f;
        }
        else if (spk == 2)
        {
            bathState[0] += 0.055f * (l - bathState[0]); bathState[1] += 0.055f * (r - bathState[1]);
            l = bathState[0] * 0.95f; r = bathState[1] * 0.95f;
        }
        else if (spk == 3)
        {
            hpState[0] += 0.14f * (l - hpState[0]); hpState[1] += 0.14f * (r - hpState[1]);
            const float m = 0.5f * ((l - hpState[0]) + (r - hpState[1]));
            l = r = std::tanh(m * 2.4f) * 0.72f;
        }
        else if (spk == 4) { l = std::tanh(l * 1.15f); r = std::tanh(r * 1.15f); }
        else if (spk == 5)
        {
            hpState[0] += 0.18f * (l - hpState[0]);
            const float m = 0.5f * (l + r) - hpState[0] * 0.7f;
            l = r = m * 0.8f;
        }

        // 10. Do Not Disturb
        if (st.dndMode.load(std::memory_order_relaxed))
        {
            lpState[0] += 0.12f * (l - lpState[0]); lpState[1] += 0.12f * (r - lpState[1]);
            l = lpState[0]; r = lpState[1];
        }

        // 11. Clock Radar Alarm Synth Riser
        if (st.radarAlarmOn.load(std::memory_order_relaxed))
        {
            alarmPhase += 1.0 / sr;
            const double beatLen = 60.0 / std::max(40.0, bpm);
            if (std::fmod(alarmPhase, beatLen) / beatLen < 0.18)
            {
                const float ping = std::sin(static_cast<float>(alarmPhase * 2.0 * 3.14159265 * 1760.0)) * 0.14f;
                l += ping; r += ping;
            }
        }

        // 12. Apple Wallet Master-Bus Card Color
        const int card = st.walletCard.load(std::memory_order_relaxed);
        if (card == 1)      { l = std::tanh(l * 1.45f) * 0.94f; r = std::tanh(r * 1.45f) * 0.94f; }
        else if (card == 2)
        {
            airState[0] += 0.28f * (l - airState[0]); airState[1] += 0.28f * (r - airState[1]);
            l = std::tanh((l + (l - airState[0]) * 0.45f) * 1.1f);
            r = std::tanh((r + (r - airState[1]) * 0.45f) * 1.1f);
        }
        else if (card == 3)
        {
            if (++crushCnt >= 5) { crushCnt = 0; holdL = std::round(l * 31.0f) / 31.0f; holdR = std::round(r * 31.0f) / 31.0f; }
            l = std::tanh(holdL * 1.6f) * 0.85f; r = std::tanh(holdR * 1.6f) * 0.85f;
        }
        else if (card == 4) { const float d = 2.8f * jbMult; l = juce::jlimit(-0.92f, 0.92f, l * d); r = juce::jlimit(-0.92f, 0.92f, r * d); }
        else if (card == 5)
        {
            lpState[0] += 0.30f * (l - lpState[0]); lpState[1] += 0.30f * (r - lpState[1]);
            l = std::tanh(lpState[0] * 1.55f) * 0.92f; r = std::tanh(lpState[1] * 1.55f) * 0.92f;
        }

        // 13. Working Left-Side Silent Switch
        const int sil = st.silentMode.load(std::memory_order_relaxed);
        if (sil == 1) { l *= 0.25f; r *= 0.25f; }
        else if (sil == 2) { const float m = 0.5f * (l + r); l = r = m; }
    }

private:
    float nextNoise()
    {
        noiseSeed = noiseSeed * 1664525u + 1013904223u;
        return (static_cast<float>(noiseSeed >> 8) / 8388608.0f) - 1.0f;
    }

    double sr = 44100.0, phase = 0.0, driveByPhase = 0.0, alarmPhase = 0.0;
    float lpState[2] = { 0.0f, 0.0f }, hpState[2] = { 0.0f, 0.0f };
    float airState[2] = { 0.0f, 0.0f }, bathState[2] = { 0.0f, 0.0f };
    float holdL = 0.0f, holdR = 0.0f;
    int crushCnt = 0, dopplerW = 0;
    uint32_t noiseSeed = 22222u;
    std::vector<float> dopplerBuf[2];
};

// ==============================================================================
// Dynamic Island Quick-FX Toggle Drawer + Live A/B Compare (Liquid Glass)
// ==============================================================================
class OS14QuickFxDrawer : public juce::Component
{
public:
    struct FxEntry { juce::String name; juce::String paramId; };

    OS14QuickFxDrawer(juce::AudioProcessorValueTreeState& state,
                      std::function<void()> onCloseCb,
                      std::function<void(int)> onSwitchAbCb = nullptr,
                      std::function<void()> onCopyAbCb = nullptr)
        : apvts(state), onClose(std::move(onCloseCb)),
          onSwitchAb(std::move(onSwitchAbCb)), onCopyAb(std::move(onCopyAbCb))
    {
        entries = {
            { "TrapQ4",    "eq_on" },   { "R-Pork",    "rvox_on" }, { "iMaster",  "oz_on" },
            { "HalfBaked", "ht_on" },   { "SuperPork", "sm_on" },   { "OverPork", "ott_on" },
            { "Retro-20",  "rc_on" },   { "GrossPork", "gb_on" },   { "BeatBend", "shp_on" },
            { "DeepFry",   "sat_on" },  { "PotatoFi",  "bit_on" },  { "EchoGram", "del_on" }
        };

        slotABtn.setButtonText("Chain A");
        slotABtn.onClick = [this] { activeAb = 0; if (onSwitchAb) onSwitchAb(0); refreshColors(); };
        slotBBtn.setButtonText("Chain B");
        slotBBtn.onClick = [this] { activeAb = 1; if (onSwitchAb) onSwitchAb(1); refreshColors(); };
        copyAbBtn.setButtonText("Copy A->B");
        copyAbBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        copyAbBtn.onClick = [this] { if (onCopyAb) onCopyAb(); refreshColors(); };
        addAndMakeVisible(slotABtn); addAndMakeVisible(slotBBtn); addAndMakeVisible(copyAbBtn);

        for (size_t i = 0; i < entries.size(); ++i)
        {
            auto b = std::make_unique<juce::TextButton>(entries[i].name);
            b->onClick = [this, i]
            {
                if (auto* p = apvts.getParameter(entries[i].paramId))
                {
                    const bool cur = apvts.getRawParameterValue(entries[i].paramId)->load() > 0.5f;
                    p->setValueNotifyingHost(cur ? 0.0f : 1.0f);
                }
                refreshColors();
            };
            addAndMakeVisible(*b);
            btns.push_back(std::move(b));
        }

        killAllBtn.setButtonText("KILL ALL FX");
        killAllBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626));
        killAllBtn.onClick = [this]
        {
            for (const auto& e : entries)
                if (auto* p = apvts.getParameter(e.paramId)) p->setValueNotifyingHost(0.0f);
            refreshColors();
        };
        addAndMakeVisible(killAllBtn);

        closeBtn.setButtonText("Close");
        closeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(closeBtn);
    }

    int countActiveFx() const
    {
        int n = 0;
        for (const auto& e : entries)
            if (apvts.getRawParameterValue(e.paramId)->load() > 0.5f) ++n;
        return n;
    }

    void setActiveAb(int slot) { activeAb = slot; refreshColors(); }

    void refreshColors()
    {
        slotABtn.setColour(juce::TextButton::buttonColourId, activeAb == 0 ? juce::Colour(0xff0284c7) : juce::Colour(0xff1e293b));
        slotBBtn.setColour(juce::TextButton::buttonColourId, activeAb == 1 ? juce::Colour(0xffa855f7) : juce::Colour(0xff1e293b));
        copyAbBtn.setButtonText(activeAb == 0 ? "Copy A->B" : "Copy B->A");

        for (size_t i = 0; i < entries.size(); ++i)
        {
            const bool on = apvts.getRawParameterValue(entries[i].paramId)->load() > 0.5f;
            btns[i]->setColour(juce::TextButton::buttonColourId, on ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));
        }
        repaint();
    }

    void resized() override
    {
        const int pad = 12, cols = 3, bw = (getWidth() - pad * 2 - 12) / cols, bh = 30;
        slotABtn.setBounds(pad, 38, bw, 26);
        slotBBtn.setBounds(pad + bw + 6, 38, bw, 26);
        copyAbBtn.setBounds(pad + (bw + 6) * 2, 38, bw, 26);

        for (size_t i = 0; i < btns.size(); ++i)
            btns[i]->setBounds(pad + static_cast<int>(i % cols) * (bw + 6),
                               72 + static_cast<int>(i / cols) * (bh + 6), bw, bh);
        killAllBtn.setBounds(pad, getHeight() - 38, (getWidth() - pad * 2 - 8) / 2, 28);
        closeBtn.setBounds(pad + (getWidth() - pad * 2 - 8) / 2 + 8, getHeight() - 38, (getWidth() - pad * 2 - 8) / 2, 28);
    }

    void paint(juce::Graphics& g) override
    {
        OS14Glass::fillGlassPanel(g, getLocalBounds().toFloat(), 22.0f, juce::Colour(0xff0b1220), 0.88f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText("DYNAMIC ISLAND  •  " + juce::String(countActiveFx()) + " FX ON  •  SLOT " + (activeAb == 0 ? "A" : "B"),
                   12, 10, getWidth() - 24, 20, juce::Justification::centred);
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    std::function<void()> onClose;
    std::function<void(int)> onSwitchAb;
    std::function<void()> onCopyAb;
    int activeAb = 0;
    std::vector<FxEntry> entries;
    std::vector<std::unique_ptr<juce::TextButton>> btns;
    juce::TextButton slotABtn, slotBBtn, copyAbBtn, killAllBtn, closeBtn;
};

// ==============================================================================
// Swipe-Down Control Center Overlay (Parallel Mix, Auto-Gain, Focus Modes, Glass)
// ==============================================================================
class OS14ControlCenter : public juce::Component
{
public:
    OS14ControlCenter(OS14State& s, std::function<void()> onCloseCb,
                      std::function<void(int)> onFocusModeCb = nullptr)
        : st(s), onClose(std::move(onCloseCb)), onFocusMode(std::move(onFocusModeCb))
    {
        cellBtn.onClick = [this] { st.cellBars.store((st.cellBars.load() + 4) % 5); syncLabels(); };
        dndBtn.onClick  = [this] { st.dndMode.store(!st.dndMode.load()); syncLabels(); };
        rotBtn.onClick  = [this] { st.rotationLock.store(!st.rotationLock.load()); syncLabels(); };
        spkBtn.onClick  = [this] { st.speakerSim.store((st.speakerSim.load() + 1) % 6); syncLabels(); };
        magBtn.onClick  = [this] { st.magSafeCase.store((st.magSafeCase.load() + 1) % 4); syncLabels(); };

        focusBtn.onClick = [this]
        {
            const int next = (st.focusMode.load() + 1) % 5;
            st.focusMode.store(next);
            if (onFocusMode) onFocusMode(next);
            syncLabels();
        };

        autoGainBtn.onClick = [this]
        {
            st.autoGainOn.store(!st.autoGainOn.load());
            syncLabels();
        };

        mixSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        mixSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        mixSlider.setRange(0.0, 1.0, 0.01);
        mixSlider.setValue(1.0);
        mixSlider.onValueChange = [this] { st.parallelMix.store(static_cast<float>(mixSlider.getValue())); repaint(); };

        brightSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        brightSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        brightSlider.setRange(0.0, 1.0, 0.01);
        brightSlider.setValue(0.5);
        brightSlider.onValueChange = [this] { st.brightness.store(static_cast<float>(brightSlider.getValue())); };

        dropBtn.setButtonText("Drop (Crack)");
        dropBtn.onClick = [this] { st.crackLevel.store(std::min(3, st.crackLevel.load() + 1)); st.pushBanner("APPLECARE", "Screen Cracked!", "Audio glitching. Tap Repair in Control Center."); syncLabels(); };
        repairBtn.setButtonText("AppleCare Fix");
        repairBtn.onClick = [this] { st.crackLevel.store(0); st.waterLevel.store(0.0f); st.inBagOfRice.store(false); syncLabels(); };
        waterBtn.setButtonText("Dunk Water");
        waterBtn.onClick = [this] { st.waterLevel.store(0.95f); st.inBagOfRice.store(false); st.pushBanner("LIQUID DETECTED", "Water in Port!", "Put phone in Bag of Rice to dry out."); syncLabels(); };
        riceBtn.setButtonText("Bag of Rice");
        riceBtn.onClick = [this] { st.inBagOfRice.store(true); syncLabels(); };
        chargeBtn.onClick = [this] { st.isCharging.store(!st.isCharging.load()); syncLabels(); };

        closeBtn.setButtonText("Done");
        closeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        closeBtn.onClick = [this] { if (onClose) onClose(); };

        for (auto* c : std::initializer_list<juce::Component*>{
            &focusBtn, &autoGainBtn, &mixSlider, &cellBtn, &dndBtn, &rotBtn, &spkBtn, &magBtn,
            &brightSlider, &dropBtn, &repairBtn, &waterBtn, &riceBtn, &chargeBtn, &closeBtn })
            addAndMakeVisible(*c);

        syncLabels();
    }

    void syncLabels()
    {
        static const char* focusNames[5] = { "Focus: All Apps", "Focus: Vocal", "Focus: 808/Drums", "Focus: Mastering", "Focus: Brainrot" };
        static const char* barNames[5]   = { "SOS (4-Bit)", "1 Bar (6-Bit)", "3G (9-Bit)", "4G (12-Bit)", "5G (Clean)" };
        static const char* spkNames[6]   = { "AirPlay: Studio", "CarPlay: Civic 06", "Club Bathroom", "Gas Station", "AirPods", "Phone on Bed" };
        static const char* magNames[4]   = { "MagSafe: None", "MagSafe: Tube", "MagSafe: OtterBox", "MagSafe: Vintage" };

        const int fm = juce::jlimit(0, 4, st.focusMode.load());
        focusBtn.setButtonText(focusNames[fm]);
        focusBtn.setColour(juce::TextButton::buttonColourId, fm > 0 ? juce::Colour(0xff7c3aed) : juce::Colour(0xff1e293b));

        const bool ag = st.autoGainOn.load();
        autoGainBtn.setButtonText(ag ? "Auto-Gain: ON" : "Auto-Gain: OFF");
        autoGainBtn.setColour(juce::TextButton::buttonColourId, ag ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));

        mixSlider.setValue(st.parallelMix.load(), juce::dontSendNotification);
        brightSlider.setValue(st.brightness.load(), juce::dontSendNotification);

        cellBtn.setButtonText(barNames[juce::jlimit(0, 4, st.cellBars.load())]);
        dndBtn.setButtonText(st.dndMode.load() ? "DND: ON (LPF)" : "DND: OFF");
        dndBtn.setColour(juce::TextButton::buttonColourId, st.dndMode.load() ? juce::Colour(0xff7c3aed) : juce::Colour(0xff1e293b));
        rotBtn.setButtonText(st.rotationLock.load() ? "Rot Lock: ON" : "Rot Lock: OFF");
        rotBtn.setColour(juce::TextButton::buttonColourId, st.rotationLock.load() ? juce::Colour(0xffdc2626) : juce::Colour(0xff1e293b));
        spkBtn.setButtonText(spkNames[juce::jlimit(0, 5, st.speakerSim.load())]);
        magBtn.setButtonText(magNames[juce::jlimit(0, 3, st.magSafeCase.load())]);
        chargeBtn.setButtonText(st.isCharging.load() ? "Charger: ON (+Drive)" : "Plug Charger");
        chargeBtn.setColour(juce::TextButton::buttonColourId, st.isCharging.load() ? juce::Colour(0xff16a34a) : juce::Colour(0xff1e293b));
        repaint();
    }

    void resized() override
    {
        const int p = 14, hw = (getWidth() - p * 2 - 8) / 2;
        focusBtn.setBounds(p, 38, hw, 34);       autoGainBtn.setBounds(p + hw + 8, 38, hw, 34);
        mixSlider.setBounds(p, 92, getWidth() - p * 2, 24);
        cellBtn.setBounds(p, 124, hw, 32);       dndBtn.setBounds(p + hw + 8, 124, hw, 32);
        spkBtn.setBounds(p, 162, hw, 32);        rotBtn.setBounds(p + hw + 8, 162, hw, 32);
        magBtn.setBounds(p, 200, getWidth() - p * 2, 30);
        brightSlider.setBounds(p, 250, getWidth() - p * 2, 24);

        dropBtn.setBounds(p, 296, hw, 30);       repairBtn.setBounds(p + hw + 8, 296, hw, 30);
        waterBtn.setBounds(p, 332, hw, 30);      riceBtn.setBounds(p + hw + 8, 332, hw, 30);
        chargeBtn.setBounds(p, 368, getWidth() - p * 2, 30);
        closeBtn.setBounds(p, getHeight() - 40, getWidth() - p * 2, 30);
    }

    void paint(juce::Graphics& g) override
    {
        OS14Glass::fillGlassPanel(g, getLocalBounds().toFloat(), 24.0f, juce::Colour(0xff0b1220), 0.90f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("CONTROL CENTER", 14, 10, getWidth() - 28, 22, juce::Justification::centred);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.setColour(juce::Colour(0xff38bdf8));
        g.drawText("GLOBAL PARALLEL MIX (DRY/WET): " + juce::String(static_cast<int>(std::round(st.parallelMix.load() * 100.0f))) + "%",
                   14, 76, getWidth() - 28, 14, juce::Justification::left);
        g.setColour(juce::Colours::white.withAlpha(0.7f));
        g.drawText("BRIGHTNESS (AIR & SHIMMER)", 14, 234, getWidth() - 28, 14, juce::Justification::left);
        g.drawText("DURABILITY PHYSICS  (Battery: " + juce::String(static_cast<int>(st.batteryPct.load())) + "%)", 14, 278, getWidth() - 28, 14, juce::Justification::left);
    }

private:
    OS14State& st;
    std::function<void()> onClose;
    std::function<void(int)> onFocusMode;
    juce::TextButton focusBtn, autoGainBtn, cellBtn, dndBtn, rotBtn, spkBtn, magBtn, dropBtn, repairBtn, waterBtn, riceBtn, chargeBtn, closeBtn;
    juce::Slider mixSlider, brightSlider;
};

// ==============================================================================
// "Hey Porki" Macro Command Bar (Liquid Glass)
// ==============================================================================
class OS14HeyPorkiBar : public juce::Component
{
public:
    OS14HeyPorkiBar(std::function<juce::String(const juce::String&)> onRunCb, std::function<void()> onCloseCb)
        : onRun(std::move(onRunCb)), onClose(std::move(onCloseCb))
    {
        input.setTextToShowWhenEmpty("Try: underwater, destroy 808, amex, ebt, radio, wide, car, rain, clean", juce::Colours::white.withAlpha(0.45f));
        input.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xaa111827));
        input.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        input.onReturnKey = [this] { runNow(); };
        addAndMakeVisible(input);

        goBtn.setButtonText("Run");
        goBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffa855f7));
        goBtn.onClick = [this] { runNow(); };
        addAndMakeVisible(goBtn);

        closeBtn.setButtonText("X");
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(closeBtn);
    }

    void runNow()
    {
        if (onRun) replyText = onRun(input.getText());
        input.clear();
        repaint();
    }

    void resized() override
    {
        input.setBounds(12, 42, getWidth() - 104, 30);
        goBtn.setBounds(getWidth() - 86, 42, 46, 30);
        closeBtn.setBounds(getWidth() - 36, 42, 24, 30);
    }

    void paint(juce::Graphics& g) override
    {
        OS14Glass::fillGlassPanel(g, getLocalBounds().toFloat(), 20.0f, juce::Colour(0xff1e1b4b), 0.90f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("HEY PORKI — MACRO ASSISTANT", 12, 10, getWidth() - 24, 22, juce::Justification::centred);
        g.setColour(juce::Colour(0xff38bdf8));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(replyText, 12, 78, getWidth() - 24, 20, juce::Justification::centred);
    }

private:
    std::function<juce::String(const juce::String&)> onRun;
    std::function<void()> onClose;
    juce::TextEditor input;
    juce::TextButton goBtn, closeBtn;
    juce::String replyText = "Type a vibe and press Enter!";
};

// ==============================================================================
// Glass Cracks, Water/Rice & Reactive Banner Renderer
// ==============================================================================
namespace OS14Overlays
{
    inline void drawDurability(juce::Graphics& g, juce::Rectangle<float> phone, const OS14State& st)
    {
        const int cracks = st.crackLevel.load(std::memory_order_relaxed);
        if (cracks > 0)
        {
            g.setColour(juce::Colours::white.withAlpha(0.42f));
            const float ox = phone.getX() + 65.0f, oy = phone.getY() + 110.0f;
            const int rays = 4 + cracks * 3;
            for (int i = 0; i < rays; ++i)
            {
                const float a = i * (6.28318f / rays) + 0.3f;
                const float len = 55.0f + cracks * 60.0f;
                g.drawLine(ox, oy, ox + std::cos(a) * len, oy + std::sin(a) * len, 1.3f);
            }
        }

        const float water = st.waterLevel.load(std::memory_order_relaxed);
        if (water > 0.02f)
        {
            const float wh = phone.getHeight() * water * 0.65f;
            g.setColour(juce::Colour(0xff0284c7).withAlpha(0.28f * water));
            g.fillRoundedRectangle(phone.withTop(phone.getBottom() - wh), 36.0f);
        }

        if (st.inBagOfRice.load(std::memory_order_relaxed))
        {
            g.setColour(juce::Colour(0xfffef3c7).withAlpha(0.85f));
            auto badge = juce::Rectangle<float>(phone.getCentreX() - 78.0f, phone.getBottom() - 62.0f, 156.0f, 24.0f);
            g.fillRoundedRectangle(badge, 12.0f);
            g.setColour(juce::Colour(0xff78350f));
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText("DRYING IN BAG OF RICE...", badge.toNearestInt(), juce::Justification::centred);
        }
    }

    inline void drawBanner(juce::Graphics& g, juce::Rectangle<float> phone, const OS14State& st)
    {
        if (st.bannerTimer <= 0.0f) return;
        const float a = juce::jlimit(0.0f, 1.0f, st.bannerTimer * 1.5f);
        auto card = juce::Rectangle<float>(phone.getX() + 18.0f, phone.getY() + 46.0f, phone.getWidth() - 36.0f, 58.0f);
        OS14Glass::fillGlassPanel(g, card, 18.0f, juce::Colour(0xff0f172a), 0.90f * a);
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(a));
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(st.bannerApp, static_cast<int>(card.getX() + 12), static_cast<int>(card.getY() + 6), 200, 12, juce::Justification::left);
        g.setColour(juce::Colours::white.withAlpha(a));
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(st.bannerTitle, static_cast<int>(card.getX() + 12), static_cast<int>(card.getY() + 20), static_cast<int>(card.getWidth() - 24), 16, juce::Justification::left);
        g.setColour(juce::Colours::white.withAlpha(0.8f * a));
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(st.bannerBody, static_cast<int>(card.getX() + 12), static_cast<int>(card.getY() + 36), static_cast<int>(card.getWidth() - 24), 16, juce::Justification::left);
    }
}
