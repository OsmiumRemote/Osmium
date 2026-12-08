#pragma once

#include "AudioPlayoutPolicy.h"
#include "OsmiumCommon.h"
#include "OsmiumProtocol.h"
#include <SDL3/SDL.h>
#include <opus.h>
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace osmium
{
    class ClientAudioPlayer
    {
    public:
        ClientAudioPlayer() = default;
        ~ClientAudioPlayer();

        bool Initialize();
        void Shutdown();

        void SetMuted(bool muted);

        /// Local output gain in [0, 1]. It only scales what this machine plays;
        /// the host keeps capturing and sending audio as usual.
        void SetOutputVolume(float gain);

        void PushOpusFrame(
            const uint8_t* data,
            int len,
            int sampleRate,
            int channels,
            int sampleCount,
            uint32_t sequence,
            uint64_t captureTimeUs = 0,
            uint8_t flags = 0,
            const uint8_t* redundantData = nullptr,
            int redundantLen = 0,
            const uint8_t* earlierData = nullptr,
            int earlierLength = 0);


        void NotifyVideoFrameRendered(uint64_t hostCaptureTimeUs, uint64_t clientRenderTimeUs);
        void RecordClockOffset(int64_t clockOffsetUs, uint32_t rttUs);


        void GetAudioTelemetry(uint16_t& outLossPermille, uint16_t& outJitterMs, uint16_t& outBufferMs) const;

    private:
        struct JitterSlot
        {
            uint64_t captureTimeUs = 0;
            uint64_t arrivalUs = 0;
            int sampleRate = 48000;
            int channels = 2;
            int sampleCount = 960;
            uint8_t flags = 0;
            bool redundant = false;
            std::vector<uint8_t> data;
        };

        int64_t BufferedAudioUs() const;
        int64_t TargetQueuedUsLocked() const;
        void RefreshDeviceLatency();
        void SetPlaybackActive(bool active);
        void DrainPlayback();
        void ResetDecoder();
        void WorkerLoop();
        void DecodeAndQueueSlot(const JitterSlot& slot, int64_t bufferedUs, int64_t targetUs);
        void ConcealMissingFrame(const JitterSlot& following);
        void UpdateAvSyncRatio(uint64_t audioCaptureTimeUs, int64_t bufferedUs, int64_t targetUs);
        void ApplyFadeIn(float* pcm, int sampleCount, int channels);
        void QueueDecodedAudio(int frames);
        static void SDLCALL OnAudioRequested(void* userdata, SDL_AudioStream*, int additionalBytes, int);

        SDL_AudioStream* m_AudioStream = nullptr;
        OpusDecoder* m_Opus = nullptr;
        int m_SampleRate = 48000;
        int m_Channels = 2;

        std::atomic<bool> m_Initialized{false};
        std::atomic<bool> m_Muted{false};
        std::atomic<float> m_OutputGain{1.0f};
        std::atomic<bool> m_PendingClear{false};
        std::atomic<bool> m_StopFlag{false};
        std::atomic<bool> m_Draining{false};
        std::atomic<bool> m_HadUnderrun{false};
        bool m_Playing = false;

        std::vector<float> m_PcmBuf;
        float m_OutputClipMemory[2]{};


        std::mutex m_QueueMutex;
        std::condition_variable m_QueueCv;
        std::map<uint32_t, JitterSlot> m_JitterMap;
        bool m_HasExpectedSeq = false;
        uint32_t m_ExpectedSeq = 0;
        uint64_t m_LastPacketReceivedUs = 0;
        bool m_DecodeResetRequested = false;
        int m_ConsecutivePlc = 0;
        bool m_NeedFadeIn = true;


        bool m_HasLastArrival = false;
        uint64_t m_LastArrivalUs = 0;
        uint64_t m_LastCaptureUs = 0;
        double m_JitterUs = 6000.0;
        double m_PeakExcursionUs = 10000.0;
        audio::PlaybackReserve m_PlaybackReserve;
        uint32_t m_StatsExpected = 0;
        uint32_t m_StatsLost = 0;
        uint64_t m_StatsWindowStartMs = 0;
        std::atomic<uint16_t> m_TelemetryLossPermille{0};
        std::atomic<uint16_t> m_TelemetryJitterMs{6};
        std::atomic<uint16_t> m_TelemetryBufferMs{0};


        mutable std::mutex m_SyncMutex;
        bool m_HasClockOffset = false;
        int64_t m_ClockOffsetUs = 0;
        uint32_t m_BestClockRttUs = UINT32_MAX;
        uint64_t m_LastBestRttResetUs = 0;
        bool m_HasVideoOffset = false;
        int64_t m_VideoPresentOffsetUs = 0;
        int64_t m_VideoPipelineUs = 25000;
        uint64_t m_LastVideoRenderUs = 0;
        float m_SmoothedFreqRatio = 1.0f;
        float m_AppliedFreqRatio = 1.0f;
        int64_t m_DeviceLatencyUs = 15000;

        std::thread m_WorkerThread;
        std::mutex m_LifecycleMutex;
    };
}
