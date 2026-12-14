#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <mutex>
#include <vector>

// ==============================================================================
// 1. Dynamic FX Chain Slot Order (Powers Jiggle-Mode Reordering)
// ==============================================================================
struct OS15FxChainOrder
{
    enum SlotId
    {
        SlotHalf = 0, SlotGross, SlotEQ, SlotRVox, SlotOTT, SlotRC20,
        SlotBit, SlotSat, SlotShaper, SlotDelay, SlotSuper, SlotOzone,
        NumSlots
    };

    OS15FxChainOrder() { resetDefault(); }

    void resetDefault()
    {
        for (int i = 0; i < NumSlots; ++i)
            order[static_cast<size_t>(i)].store(i, std::memory_order_relaxed);
    }

    int getSlotAt(int pos) const
    {
        return order[static_cast<size_t>(juce::jlimit(0, NumSlots - 1, pos))].load(std::memory_order_relaxed);
    }

    void swapPositions(int a, int b)
    {
        if (a < 0 || a >= NumSlots || b < 0 || b >= NumSlots || a == b) return;
        const int va = order[static_cast<size_t>(a)].load(std::memory_order_relaxed);
        const int vb = order[static_cast<size_t>(b)].load(std::memory_order_relaxed);
        order[static_cast<size_t>(a)].store(vb, std::memory_order_relaxed);
        order[static_cast<size_t>(b)].store(va, std::memory_order_relaxed);
    }

    static const char* getSlotName(int id)
    {
        static const char* names[NumSlots] = {
            "HalfBaked", "GrossPork", "TrapQ4", "R-Pork", "OverPork", "Retro-20",
            "PotatoFi", "DeepFry", "BeatBender", "EchoGram", "SuperPork", "iMaster"
        };
        return names[juce::jlimit(0, NumSlots - 1, id)];
    }

    static const char* getSlotParamId(int id)
    {
        static const char* pids[NumSlots] = {
            "ht_on", "gb_on", "eq_on", "rvox_on", "ott_on", "rc_on",
            "bit_on", "sat_on", "shp_on", "del_on", "sm_on", "oz_on"
        };
        return pids[juce::jlimit(0, NumSlots - 1, id)];
    }

    std::array<std::atomic<int>, NumSlots> order;
};

// ==============================================================================
// 2. Voice Memos Looper & Resampler DSP (2 / 4 / 8 Bar Capture + Scrub/Rev/Half)
// ==============================================================================
class OS15VoiceMemosDSP
{
public:
    void prepare(double sampleRate)
    {
        sr = std::max(8000.0, sampleRate);
        maxSamples = static_cast<int>(sr * 20.0);
        bufL.assign(static_cast<size_t>(maxSamples), 0.0f);
        bufR.assign(static_cast<size_t>(maxSamples), 0.0f);
        reset();
    }

    void reset()
    {
        recording.store(false); playing.store(false);
        recLen.store(0); writePos = 0; readPos = 0.0;
        hpL = hpR = lpL = lpR = 0.0f;
        std::fill(bufL.begin(), bufL.end(), 0.0f);
        std::fill(bufR.begin(), bufR.end(), 0.0f);
    }

    void startRecord(double bpm)
    {
        const int bars = barMode.load(); // 2, 4, or 8
        const double secs = (60.0 / std::max(40.0, bpm)) * 4.0 * bars;
        targetSamples = juce::jlimit(4096, std::max(4096, maxSamples - 64), static_cast<int>(secs * sr));
        writePos = 0;
        recLen.store(0);
        playing.store(false);
        recording.store(true);
    }

    void stopAll() { recording.store(false); playing.store(false); }

    void togglePlay()
    {
        if (recLen.load() > 256)
        {
            recording.store(false);
            playing.store(!playing.load());
            readPos = 0.0;
        }
    }

    void processSample(float& l, float& r)
    {
        if (bufL.empty()) return;

        if (recording.load(std::memory_order_relaxed))
        {
            if (writePos < targetSamples && writePos < maxSamples)
            {
                bufL[static_cast<size_t>(writePos)] = l;
                bufR[static_cast<size_t>(writePos)] = r;
                ++writePos;
                recLen.store(writePos, std::memory_order_relaxed);
            }
            else
            {
                recording.store(false, std::memory_order_relaxed);
                playing.store(true, std::memory_order_relaxed);
                readPos = 0.0;
            }
            return;
        }

        const int len = recLen.load(std::memory_order_relaxed);
        if (playing.load(std::memory_order_relaxed) && len > 256)
        {
            const bool rev  = reverseOn.load(std::memory_order_relaxed);
            const bool half = halfSpeedOn.load(std::memory_order_relaxed);
            const float scrub = scrubOverride.load(std::memory_order_relaxed);
            if (scrub >= 0.0f)
            {
                readPos = static_cast<double>(scrub) * static_cast<double>(len - 2);
                scrubOverride.store(-1.0f, std::memory_order_relaxed);
            }

            const int i0 = juce::jlimit(0, len - 1, static_cast<int>(readPos));
            const int i1 = (i0 + 1) % len;
            const float frac = static_cast<float>(readPos - std::floor(readPos));
            float ml = bufL[static_cast<size_t>(i0)] * (1.0f - frac) + bufL[static_cast<size_t>(i1)] * frac;
            float mr = bufR[static_cast<size_t>(i0)] * (1.0f - frac) + bufR[static_cast<size_t>(i1)] * frac;

            if (phoneMicOn.load(std::memory_order_relaxed))
            {
                hpL += 0.08f * (ml - hpL); hpR += 0.08f * (mr - hpR);
                lpL += 0.22f * ((ml - hpL) - lpL); lpR += 0.22f * ((mr - hpR) - lpR);
                ml = std::tanh(lpL * 2.2f); mr = std::tanh(lpR * 2.2f);
            }

            const float mix = wetMix.load(std::memory_order_relaxed);
            l = l * (1.0f - mix) + ml * mix;
            r = r * (1.0f - mix) + mr * mix;

            const double step = half ? 0.5 : 1.0;
            readPos += rev ? -step : step;
            if (readPos >= len) readPos -= len;
            if (readPos < 0.0)  readPos += len;
            playheadNorm.store(static_cast<float>(readPos / std::max(1, len)), std::memory_order_relaxed);
        }
    }

    void copyPreviewWave(float* dst, int numBars) const
    {
        const int len = recLen.load(std::memory_order_relaxed);
        if (len < 64 || bufL.empty()) { for (int i = 0; i < numBars; ++i) dst[i] = 0.05f; return; }
        const int stride = std::max(1, len / std::max(1, numBars));
        for (int i = 0; i < numBars; ++i)
        {
            const int idx = std::min(len - 1, i * stride);
            dst[i] = juce::jlimit(0.05f, 1.0f, std::abs(bufL[static_cast<size_t>(idx)]) * 1.4f);
        }
    }

    std::atomic<bool>  recording { false }, playing { false };
    std::atomic<bool>  reverseOn { false }, halfSpeedOn { false }, phoneMicOn { true };
    std::atomic<int>   barMode   { 4 }, recLen { 0 };
    std::atomic<float> wetMix    { 0.85f }, playheadNorm { 0.0f }, scrubOverride { -1.0f };

private:
    double sr = 44100.0, readPos = 0.0;
    int maxSamples = 0, targetSamples = 0, writePos = 0;
    float hpL = 0.0f, hpR = 0.0f, lpL = 0.0f, lpR = 0.0f;
    std::vector<float> bufL, bufR;
};

// ==============================================================================
// 3. Live Spectral Analyzer (Powers Face ID Auto-Mix, Find My, & Porkzam)
// ==============================================================================
class OS15AudioAnalyzer
{
public:
    void prepare(double sampleRate)
    {
        sr = std::max(8000.0, sampleRate);
        ring.fill(0.0f);
        writeIdx.store(0);
    }

    void pushMonoSample(float m)
    {
        int w = writeIdx.load(std::memory_order_relaxed);
        ring[static_cast<size_t>(w)] = m;
        writeIdx.store((w + 1) & 2047, std::memory_order_relaxed);
    }

    struct AnalysisResult
    {
        juce::String sourceType = "Full Mix"; // "808 / Bass", "Vocal / Lead", "Drums", "Full Mix"
        float resonantHz = 440.0f;
        float resonantStrength = 0.0f;
        juce::String detectedKey = "C Minor";
        int detectedBpm = 140;
    };

    AnalysisResult analyzeNow(double hostBpm) const
    {
        AnalysisResult res;
        res.detectedBpm = static_cast<int>(std::round(hostBpm > 30.0 ? hostBpm : 140.0));

        std::array<float, 2048> snap;
        const int idx = writeIdx.load(std::memory_order_relaxed);
        for (int i = 0; i < 2048; ++i)
            snap[static_cast<size_t>(i)] = ring[static_cast<size_t>((idx + i) & 2047)];

        // Goertzel-like 32-band log frequency probe (50 Hz to 8000 Hz)
        float lowE = 0.0f, midE = 0.0f, hiE = 0.0f, maxMag = 0.0f, bestHz = 440.0f;
        float pitchClassEnergy[12] = {};

        for (int b = 0; b < 36; ++b)
        {
            const float freq = 55.0f * std::pow(2.0f, static_cast<float>(b) / 5.0f);
            if (freq >= sr * 0.45f) break;
            const float w = 2.0f * juce::MathConstants<float>::pi * freq / static_cast<float>(sr);
            const float coeff = 2.0f * std::cos(w);
            float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f;
            for (int n = 0; n < 1024; n += 2)
            {
                s0 = snap[static_cast<size_t>(n)] + coeff * s1 - s2;
                s2 = s1; s1 = s0;
            }
            const float mag = std::sqrt(std::max(0.0f, s1 * s1 + s2 * s2 - coeff * s1 * s2));

            if (freq < 220.0f) lowE += mag;
            else if (freq < 2200.0f) midE += mag;
            else hiE += mag;

            if (freq > 180.0f && freq < 6500.0f && mag > maxMag)
            {
                maxMag = mag;
                bestHz = freq;
            }

            const int midi = static_cast<int>(std::round(69.0 + 12.0 * std::log2(std::max(20.0f, freq) / 440.0f)));
            pitchClassEnergy[((midi % 12) + 12) % 12] += mag;
        }

        // Source Classification for Face ID Auto-Mix
        const float tot = std::max(0.0001f, lowE + midE + hiE);
        if (lowE / tot > 0.56f)      res.sourceType = "808 / Bass";
        else if (midE / tot > 0.55f) res.sourceType = "Vocal / Lead";
        else if (hiE / tot > 0.42f)  res.sourceType = "Drum Bus";
        else                         res.sourceType = "Full Mix";

        res.resonantHz = bestHz;
        res.resonantStrength = juce::jlimit(0.0f, 1.0f, maxMag / std::max(0.001f, tot * 0.25f));

        // Musical Key Estimation for Porkzam
        int bestNote = 0;
        for (int n = 1; n < 12; ++n)
            if (pitchClassEnergy[n] > pitchClassEnergy[bestNote]) bestNote = n;
        static const char* noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const bool isMajor = pitchClassEnergy[(bestNote + 4) % 12] > pitchClassEnergy[(bestNote + 3) % 12];
        res.detectedKey = juce::String(noteNames[bestNote]) + (isMajor ? " Major" : " Minor");

        return res;
    }

private:
    double sr = 44100.0;
    std::array<float, 2048> ring {};
    std::atomic<int> writeIdx { 0 };
};

// ==============================================================================
// 4. AirDrop Inter-Plugin Hub (Shared Across All TrapPhone Instances in FL Studio)
// ==============================================================================
class OS15AirDropHub
{
public:
    struct InstanceSlot
    {
        int id = 0;
        juce::String trackName;
        float liveEnvelope = 0.0f;
        juce::String pendingPresetXml;
    };

    int registerInstance(const juce::String& defaultName)
    {
        const std::lock_guard<std::mutex> lock(mtx);
        const int id = nextId++;
        slots.push_back({ id, defaultName + " #" + juce::String(id), 0.0f, {} });
        return id;
    }

    void unregisterInstance(int id)
    {
        const std::lock_guard<std::mutex> lock(mtx);
        slots.erase(std::remove_if(slots.begin(), slots.end(), [id](const InstanceSlot& s) { return s.id == id; }), slots.end());
    }

    void setTrackName(int id, const juce::String& name)
    {
        const std::lock_guard<std::mutex> lock(mtx);
        for (auto& s : slots) if (s.id == id) s.trackName = name;
    }

    void publishEnvelope(int id, float env)
    {
        if (mtx.try_lock())
        {
            for (auto& s : slots) if (s.id == id) { s.liveEnvelope = env; break; }
            mtx.unlock();
        }
    }

    float readEnvelope(int sourceId)
    {
        float out = 0.0f;
        if (sourceId > 0 && mtx.try_lock())
        {
            for (const auto& s : slots) if (s.id == sourceId) { out = s.liveEnvelope; break; }
            mtx.unlock();
        }
        return out;
    }

    bool beamPresetTo(int targetId, const juce::String& xmlStr)
    {
        const std::lock_guard<std::mutex> lock(mtx);
        for (auto& s : slots)
            if (s.id == targetId) { s.pendingPresetXml = xmlStr; return true; }
        return false;
    }

    juce::String popIncomingPreset(int myId)
    {
        const std::lock_guard<std::mutex> lock(mtx);
        for (auto& s : slots)
            if (s.id == myId && s.pendingPresetXml.isNotEmpty())
            {
                auto copy = s.pendingPresetXml;
                s.pendingPresetXml.clear();
                return copy;
            }
        return {};
    }

    std::vector<std::pair<int, juce::String>> getOtherInstances(int myId)
    {
        const std::lock_guard<std::mutex> lock(mtx);
        std::vector<std::pair<int, juce::String>> out;
        for (const auto& s : slots)
            if (s.id != myId) out.emplace_back(s.id, s.trackName);
        return out;
    }

private:
    std::mutex mtx;
    int nextId = 1;
    std::vector<InstanceSlot> slots;
};
