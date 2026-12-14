#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

#if JUCE_WINDOWS
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #include <objbase.h>
  #include <propidl.h>
  #include <mfapi.h>
  #include <mfidl.h>
  #include <mfreadwrite.h>
  #include <mferror.h>
  #pragma comment(lib, "mfplat.lib")
  #pragma comment(lib, "mfreadwrite.lib")
  #pragma comment(lib, "mfuuid.lib")
  #pragma comment(lib, "ole32.lib")
#endif

// ==============================================================================
// Background MP4 / MOV Video + Audio Decoder for InstaMix Reels
// ==============================================================================
class VideoReelPlayer : private juce::Thread
{
public:
    static constexpr int AudioFifoSize = 65536;

    VideoReelPlayer() : juce::Thread("TrapPhoneVideoReelDecoder")
    {
        fifoL.fill(0.0f);
        fifoR.fill(0.0f);
    }

    ~VideoReelPlayer() override
    {
        stopPlayback();
        stopThread(2000);
    }

    void prepareAudio(double sampleRate)
    {
        hostSampleRate.store(sampleRate > 0.0 ? sampleRate : 44100.0, std::memory_order_relaxed);
    }

    void loadVideo(const juce::File& file)
    {
        if (!file.existsAsFile()) return;
        {
            const juce::ScopedLock sl(fileLock);
            if (currentPath == file.getFullPathName() && isPlaying.load(std::memory_order_relaxed))
                return;
            pendingFile = file;
            currentPath = file.getFullPathName();
        }
        reloadRequested.store(true, std::memory_order_release);
        isPlaying.store(true, std::memory_order_release);
        if (!isThreadRunning())
            startThread(juce::Thread::Priority::normal);
        notify();
    }

    void stopPlayback()
    {
        isPlaying.store(false, std::memory_order_release);
        reloadRequested.store(true, std::memory_order_release);
        notify();
    }

    void setMuted(bool shouldMute) { muted.store(shouldMute, std::memory_order_relaxed); }
    bool isMuted() const { return muted.load(std::memory_order_relaxed); }

    bool hasValidFrame() const
    {
        const juce::ScopedLock sl(frameLock);
        return latestFrame.isValid();
    }

    juce::Image getLatestFrame() const
    {
        const juce::ScopedLock sl(frameLock);
        return latestFrame;
    }

    // Lock-free SPSC audio consumer called on FL Studio's audio thread
    void renderNextSample(float& outL, float& outR, float gain)
    {
        outL = 0.0f;
        outR = 0.0f;

        if (audioFifo.getNumReady() <= 0)
            return;

        const auto scope = audioFifo.read(1);
        if (scope.blockSize1 > 0)
        {
            const float l = fifoL[static_cast<size_t>(scope.startIndex1)];
            const float r = fifoR[static_cast<size_t>(scope.startIndex1)];
            if (!muted.load(std::memory_order_relaxed) && isPlaying.load(std::memory_order_relaxed))
            {
                outL = l * gain;
                outR = r * gain;
            }
        }
    }

    static bool isSupportedVideoFile(const juce::String& path)
    {
        const auto low = path.toLowerCase();
        return low.endsWith(".mp4") || low.endsWith(".mov") || low.endsWith(".m4v") || low.endsWith(".wmv");
    }

private:
    void pushStereoAudio(const float* src, int numFrames, int numCh, double srcRate)
    {
        if (numFrames <= 0 || numCh <= 0 || srcRate <= 0.0) return;

        const double dstRate = hostSampleRate.load(std::memory_order_relaxed);
        const double step = srcRate / std::max(8000.0, dstRate);
        const int maxOut = std::min(audioFifo.getFreeSpace(),
                                    static_cast<int>(static_cast<double>(numFrames) / step) + 2);
        if (maxOut <= 0) return;

        std::vector<float> tmpL, tmpR;
        tmpL.reserve(static_cast<size_t>(maxOut));
        tmpR.reserve(static_cast<size_t>(maxOut));

        double pos = 0.0;
        while (pos < static_cast<double>(numFrames) && static_cast<int>(tmpL.size()) < maxOut)
        {
            const int i0 = std::min(numFrames - 1, static_cast<int>(pos));
            const int i1 = std::min(numFrames - 1, i0 + 1);
            const float frac = static_cast<float>(pos - static_cast<double>(i0));

            const float l0 = src[i0 * numCh];
            const float l1 = src[i1 * numCh];
            const float r0 = (numCh > 1) ? src[i0 * numCh + 1] : l0;
            const float r1 = (numCh > 1) ? src[i1 * numCh + 1] : l1;

            tmpL.push_back(l0 + frac * (l1 - l0));
            tmpR.push_back(r0 + frac * (r1 - r0));
            pos += step;
        }

        const int toWrite = static_cast<int>(tmpL.size());
        if (toWrite <= 0) return;

        const auto scope = audioFifo.write(toWrite);
        for (int i = 0; i < scope.blockSize1; ++i)
        {
            fifoL[static_cast<size_t>(scope.startIndex1 + i)] = tmpL[static_cast<size_t>(i)];
            fifoR[static_cast<size_t>(scope.startIndex1 + i)] = tmpR[static_cast<size_t>(i)];
        }
        for (int i = 0; i < scope.blockSize2; ++i)
        {
            fifoL[static_cast<size_t>(scope.startIndex2 + i)] = tmpL[static_cast<size_t>(scope.blockSize1 + i)];
            fifoR[static_cast<size_t>(scope.startIndex2 + i)] = tmpR[static_cast<size_t>(scope.blockSize1 + i)];
        }
    }

    void run() override
    {
#if JUCE_WINDOWS
        const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool comInit = SUCCEEDED(hrCom);
        const bool mfInit  = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));

        IMFSourceReader* reader = nullptr;
        UINT32 vidW = 0, vidH = 0;
        int vidStride = 0;
        bool hasAudio = false;
        UINT32 audioCh = 2, audioRate = 44100;
        double playbackStartMs = 0.0;
        LONGLONG firstVideoPts = -1;

        auto releaseReader = [&]()
        {
            if (reader != nullptr) { reader->Release(); reader = nullptr; }
            vidW = vidH = 0; vidStride = 0; hasAudio = false;
        };

        auto refreshVideoFormat = [&]()
        {
            if (reader == nullptr) return;
            IMFMediaType* vidCur = nullptr;
            if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &vidCur)))
            {
                MFGetAttributeSize(vidCur, MF_MT_FRAME_SIZE, &vidW, &vidH);
                UINT32 rawStride = 0;
                if (SUCCEEDED(vidCur->GetUINT32(MF_MT_DEFAULT_STRIDE, &rawStride)))
                    vidStride = static_cast<int>(static_cast<INT32>(rawStride));
                else
                    vidStride = static_cast<int>(vidW) * 4;
                vidCur->Release();
            }
        };

        auto openPendingFile = [&]()
        {
            releaseReader();
            if (!isPlaying.load(std::memory_order_relaxed) || !mfInit)
                return;

            juce::File fileToOpen;
            {
                const juce::ScopedLock sl(fileLock);
                fileToOpen = pendingFile;
            }
            if (!fileToOpen.existsAsFile()) return;

            IMFAttributes* attrs = nullptr;
            if (SUCCEEDED(MFCreateAttributes(&attrs, 1)))
                attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

            HRESULT hr = MFCreateSourceReaderFromURL(fileToOpen.getFullPathName().toWideCharPointer(), attrs, &reader);
            if (attrs != nullptr) attrs->Release();
            if (FAILED(hr) || reader == nullptr) { releaseReader(); return; }

            // Configure Video Stream -> 32-bit RGB
            IMFMediaType* vidReq = nullptr;
            if (SUCCEEDED(MFCreateMediaType(&vidReq)))
            {
                vidReq->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                vidReq->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
                hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, vidReq);
                vidReq->Release();
            }
            if (FAILED(hr)) { releaseReader(); return; }

            refreshVideoFormat();
            if (vidW == 0 || vidH == 0) { releaseReader(); return; }

            // Configure Audio Stream (Optional) -> 32-bit Float PCM
            IMFMediaType* audReq = nullptr;
            if (SUCCEEDED(MFCreateMediaType(&audReq)))
            {
                audReq->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
                audReq->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
                if (SUCCEEDED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, audReq)))
                {
                    IMFMediaType* audCur = nullptr;
                    if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &audCur)))
                    {
                        audCur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &audioCh);
                        audCur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &audioRate);
                        audCur->Release();
                        if (audioCh > 0 && audioRate > 0) hasAudio = true;
                    }
                }
                audReq->Release();
            }

            playbackStartMs = juce::Time::getMillisecondCounterHiRes();
            firstVideoPts = -1;
        };

        while (!threadShouldExit())
        {
            if (reloadRequested.exchange(false, std::memory_order_acq_rel))
                openPendingFile();

            if (reader == nullptr || !isPlaying.load(std::memory_order_relaxed))
            {
                wait(40);
                continue;
            }

            DWORD streamIdx = 0, flags = 0;
            LONGLONG pts = 0;
            IMFSample* sample = nullptr;
            const DWORD reqStream = hasAudio
                ? static_cast<DWORD>(MF_SOURCE_READER_ANY_STREAM)
                : static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

            const HRESULT hr = reader->ReadSample(reqStream, 0, &streamIdx, &flags, &pts, &sample);
            if (FAILED(hr))
            {
                if (sample != nullptr) sample->Release();
                wait(25);
                continue;
            }

            if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0)
                refreshVideoFormat();

            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            {
                if (sample != nullptr) sample->Release();
                PROPVARIANT var;
                PropVariantInit(&var);
                var.vt = VT_I8;
                var.hVal.QuadPart = 0;
                reader->SetCurrentPosition(GUID_NULL, var);
                PropVariantClear(&var);
                playbackStartMs = juce::Time::getMillisecondCounterHiRes();
                firstVideoPts = -1;
                continue;
            }

            if (sample == nullptr) continue;

            IMFMediaType* curType = nullptr;
            GUID majorType = GUID_NULL;
            if (SUCCEEDED(reader->GetCurrentMediaType(streamIdx, &curType)))
            {
                curType->GetGUID(MF_MT_MAJOR_TYPE, &majorType);
                curType->Release();
            }

            IMFMediaBuffer* buf = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf != nullptr)
            {
                BYTE* pData = nullptr;
                DWORD maxLen = 0, curLen = 0;
                if (SUCCEEDED(buf->Lock(&pData, &maxLen, &curLen)) && pData != nullptr)
                {
                    if (majorType == MFMediaType_Video && vidW > 0 && vidH > 0)
                    {
                        if (firstVideoPts < 0)
                        {
                            firstVideoPts = pts;
                            playbackStartMs = juce::Time::getMillisecondCounterHiRes();
                        }

                        const double targetMs = static_cast<double>(pts - firstVideoPts) / 10000.0;
                        while (!threadShouldExit() && !reloadRequested.load(std::memory_order_relaxed))
                        {
                            const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - playbackStartMs;
                            const double remMs = targetMs - elapsedMs;
                            if (remMs <= 2.0) break;
                            wait(std::min(12, static_cast<int>(remMs)));
                        }

                        const int absStride = std::abs(vidStride);
                        const bool flipY = (vidStride < 0);
                        if (absStride >= static_cast<int>(vidW) * 4 &&
                            curLen >= static_cast<DWORD>(absStride * static_cast<int>(vidH)))
                        {
                            const int step = std::max(1, static_cast<int>(vidW) / 360);
                            const int outW = std::max(1, static_cast<int>(vidW) / step);
                            const int outH = std::max(1, static_cast<int>(vidH) / step);

                            juce::Image frame(juce::Image::ARGB, outW, outH, false);
                            {
                                juce::Image::BitmapData dst(frame, juce::Image::BitmapData::writeOnly);
                                for (int y = 0; y < outH; ++y)
                                {
                                    const int sy = std::min(static_cast<int>(vidH) - 1, y * step);
                                    const int memRow = flipY ? (static_cast<int>(vidH) - 1 - sy) : sy;
                                    const uint8_t* srcRow = pData + static_cast<size_t>(memRow) * static_cast<size_t>(absStride);
                                    uint8_t* dstRow = dst.getLinePointer(y);
                                    for (int x = 0; x < outW; ++x)
                                    {
                                        const int sx = std::min(static_cast<int>(vidW) - 1, x * step);
                                        const uint8_t* sp = srcRow + sx * 4;
                                        uint8_t* dp = dstRow + x * dst.pixelStride;
                                        dp[0] = sp[0];
                                        dp[1] = sp[1];
                                        dp[2] = sp[2];
                                        dp[3] = 255;
                                    }
                                }
                            }
                            const juce::ScopedLock sl(frameLock);
                            latestFrame = std::move(frame);
                        }
                    }
                    else if (majorType == MFMediaType_Audio && hasAudio && !muted.load(std::memory_order_relaxed))
                    {
                        const int frameBytes = static_cast<int>(audioCh) * static_cast<int>(sizeof(float));
                        if (frameBytes > 0)
                        {
                            const int numFrames = static_cast<int>(curLen) / frameBytes;
                            pushStereoAudio(reinterpret_cast<const float*>(pData), numFrames,
                                            static_cast<int>(audioCh), static_cast<double>(audioRate));
                        }
                    }
                    buf->Unlock();
                }
                buf->Release();
            }
            sample->Release();
        }

        releaseReader();
        if (mfInit)  MFShutdown();
        if (comInit) CoUninitialize();
#else
        while (!threadShouldExit())
            wait(100);
#endif
    }

    juce::CriticalSection fileLock, frameLock;
    juce::File pendingFile;
    juce::String currentPath;
    juce::Image latestFrame;

    std::atomic<bool> reloadRequested { false }, isPlaying { false }, muted { true };
    std::atomic<double> hostSampleRate { 44100.0 };

    juce::AbstractFifo audioFifo { AudioFifoSize };
    std::array<float, AudioFifoSize> fifoL, fifoR;
};
