#include "AndroidAudioEngine.h"
#include "MobileTransport.h"

#include <android/log.h>
#include <sys/resource.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <dlfcn.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "OsmiumAudio", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "OsmiumAudio", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "OsmiumAudio", __VA_ARGS__)

namespace osmium::mobile
{
    namespace
    {
        constexpr int kDefaultSampleRate = 48000;
        constexpr int kDefaultFrameSamples = 960; // 20ms @ 48kHz
        constexpr int kFadeInSamples = 240;       // 5ms @ 48kHz
        constexpr uint64_t kIdleKeepAliveUs = 15000000ULL; // keep AAudio warm for 15s of silence
        constexpr int kMicSampleRate = 48000;
        constexpr int kMicChannels = 1;
        constexpr int kMicFrameSamples = 960;
#if defined(OSMIUM_MOBILE_ANDROID)
        constexpr double kMinimumLatencyEstimateUs = 1'000.0;
#else
        constexpr double kMinimumLatencyEstimateUs = 10'000.0;
#endif

        inline int32_t SeqDiff(uint32_t a, uint32_t b)
        {
            return static_cast<int32_t>(a - b);
        }

        inline int64_t NowMonotonicNanos()
        {
            struct timespec ts{};
            clock_gettime(CLOCK_MONOTONIC, &ts);
            return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + static_cast<int64_t>(ts.tv_nsec);
        }
    }

    AndroidAudioEngine::~AndroidAudioEngine()
    {
        StopAll();
    }

    void AndroidAudioEngine::SetMuted(bool muted)
    {
        const bool prev = m_Muted.exchange(muted, std::memory_order_acq_rel);
        if (muted && !prev)
        {
            {
                std::lock_guard<std::mutex> ql(m_QueueMutex);
                m_JitterMap.clear();
                m_HasExpectedSeq = false;
            }
            m_DiscardRingBefore.store(m_RingWriteFrame.load(std::memory_order_acquire), std::memory_order_relaxed);
            m_PendingRingReset.store(true, std::memory_order_release);
            m_QueueCv.notify_one();
        }
    }

    void AndroidAudioEngine::SetVolume(float volume)
    {
        // NaN-safe clamp: anything that is not a real number above zero falls
        // back to silence rather than poisoning the PCM.
        if (!(volume > 0.0f)) volume = 0.0f;
        if (volume > 1.0f) volume = 1.0f;
        m_Volume.store(volume, std::memory_order_relaxed);
    }

    void AndroidAudioEngine::PrepareOutput(float* pcm, int frames, uint8_t channels)
    {
        const float gain = m_Volume.load(std::memory_order_relaxed);
        if (gain < 1.0f)
        {
            for (int i = 0; i < frames * channels; ++i)
            {
                pcm[i] *= gain;
            }
        }
        opus_pcm_soft_clip(pcm, frames, channels, m_OutputClipMemory);
    }

    void AndroidAudioEngine::NotifyVideoFrameRendered(uint64_t hostCaptureTimeUs, uint64_t clientRenderTimeUs)
    {
        if (hostCaptureTimeUs == 0 || clientRenderTimeUs == 0) return;
        const int64_t sampleOffset = static_cast<int64_t>(clientRenderTimeUs) - static_cast<int64_t>(hostCaptureTimeUs);

        std::lock_guard<std::mutex> sl(m_SyncMutex);
        m_VideoPresentOffsetUs = audio::TrackVideoOffset(m_VideoPresentOffsetUs, sampleOffset, m_HasVideoOffset);
        m_HasVideoOffset = true;
        m_LastVideoRenderUs = clientRenderTimeUs;
        if (m_HasClockOffset)
        {
            const int64_t pipe = m_VideoPresentOffsetUs - m_ClockOffsetUs;
            if (pipe >= 4000LL && pipe <= 350000LL)
            {
                m_VideoPipelineUs = static_cast<int64_t>(
                    static_cast<double>(m_VideoPipelineUs) * 0.90 + static_cast<double>(pipe) * 0.10);
            }
        }
    }

    void AndroidAudioEngine::RecordClockOffset(int64_t clockOffsetUs, uint32_t rttUs)
    {
        const uint64_t nowUs = MobileTransport::NowMicros();
        std::lock_guard<std::mutex> sl(m_SyncMutex);
        if (!m_HasClockOffset || nowUs - m_LastBestRttResetUs > 15000000ULL)
        {
            m_BestClockRttUs = rttUs;
            m_LastBestRttResetUs = nowUs;
            if (!m_HasClockOffset || std::llabs(clockOffsetUs - m_ClockOffsetUs) > 500000LL)
            {
                m_ClockOffsetUs = clockOffsetUs;
                m_HasClockOffset = true;
            }
            else
            {
                m_ClockOffsetUs = static_cast<int64_t>(
                    static_cast<double>(m_ClockOffsetUs) * 0.75 + static_cast<double>(clockOffsetUs) * 0.25);
            }
            return;
        }

        if (rttUs <= m_BestClockRttUs + 3500U)
        {
            if (rttUs < m_BestClockRttUs) m_BestClockRttUs = rttUs;
            m_ClockOffsetUs = static_cast<int64_t>(
                static_cast<double>(m_ClockOffsetUs) * 0.85 + static_cast<double>(clockOffsetUs) * 0.15);
        }
    }

    void AndroidAudioEngine::GetAudioTelemetry(
        uint16_t& outLossPermille,
        uint16_t& outJitterMs,
        uint16_t& outBufferMs) const
    {
        outLossPermille = m_TelemetryLossPermille.load(std::memory_order_relaxed);
        outJitterMs = m_TelemetryJitterMs.load(std::memory_order_relaxed);
        outBufferMs = m_TelemetryBufferMs.load(std::memory_order_relaxed);
    }

    void AndroidAudioEngine::StopAll()
    {
        StopMicCapture();

        std::thread workerToJoin;
        {
            std::lock_guard<std::mutex> ql(m_QueueMutex);
            m_DecodeStop = true;
            m_JitterMap.clear();
            if (m_DecodeThread.joinable())
            {
                workerToJoin = std::move(m_DecodeThread);
            }
        }
        m_QueueCv.notify_all();
        if (workerToJoin.joinable())
        {
            workerToJoin.join();
        }
        StopPlayback();
    }

    void AndroidAudioEngine::ClosePlaybackStream()
    {
        if (m_PlayStream)
        {
            AAudioStream_requestStop(m_PlayStream);
            AAudioStream_close(m_PlayStream);
            m_PlayStream = nullptr;
        }
        m_StreamNeedsRebuild.store(false, std::memory_order_release);
        m_PendingTrimKeepFrames.store(0, std::memory_order_relaxed);
        m_OutputCallbackFrames.store(0, std::memory_order_relaxed);
        m_PlayingPcm.store(false, std::memory_order_relaxed);
        m_HadUnderrun.store(false, std::memory_order_relaxed);
        m_FracPos = 0.0;
        m_PrevOutSample[0] = 0.0f;
        m_PrevOutSample[1] = 0.0f;
        m_FadeAnchorSample[0] = 0.0f;
        m_FadeAnchorSample[1] = 0.0f;
        m_CallbackFadeInLeft = 0;
        m_HasRingPrev = false;
        m_PlaybackRate.store(1.0, std::memory_order_relaxed);
        m_SmoothedRate = 1.0;
#if defined(OSMIUM_MOBILE_ANDROID)
        m_LastOutputCallbackUs.store(0, std::memory_order_relaxed);
        m_SmoothedRingUs = -1.0;
        m_RebufferingPcm = false;
#endif
    }

    void AndroidAudioEngine::StopPlayback()
    {
        ClosePlaybackStream();
        if (m_Decoder)
        {
            opus_decoder_destroy(m_Decoder);
            m_Decoder = nullptr;
        }
        m_NextOutputRetryUs = 0;
        m_OutputRetryUs = 250'000;
        m_PlaySampleRate = 0;
        m_PlayChannels.store(2, std::memory_order_relaxed);
        m_RingReadFrame.store(0, std::memory_order_relaxed);
        m_RingWriteFrame.store(0, std::memory_order_relaxed);
        m_PendingRingReset.store(false, std::memory_order_relaxed);
        m_DrainPlayback.store(false, std::memory_order_relaxed);
        std::fill_n(m_OutputClipMemory, 2, 0.0f);
        m_NeedFadeIn = true;
    }

    bool AndroidAudioEngine::EnsurePlayback(uint16_t sampleRate, uint8_t channels)
    {
        if (sampleRate == 0) sampleRate = kDefaultSampleRate;
        if (channels == 0 || channels > 2) channels = 2;

        if (!m_Decoder || m_PlaySampleRate != sampleRate ||
            m_PlayChannels.load(std::memory_order_relaxed) != channels)
        {
            StopPlayback();
            int err = 0;
            m_Decoder = opus_decoder_create(sampleRate, channels, &err);
            if (!m_Decoder || err != OPUS_OK)
            {
                LOGE("opus_decoder_create failed: %d", err);
                StopPlayback();
                return false;
            }
            m_PcmRing.resize(static_cast<size_t>(kRingFrames) * 2);
            m_DecodeScratch.resize(5760 * channels);
            m_PlaySampleRate = sampleRate;
            m_PlayChannels.store(channels, std::memory_order_release);
        }

        if (!m_PlayStream) OpenPlaybackStream();
        return true;
    }

    bool AndroidAudioEngine::OpenPlaybackStream()
    {
        if (MobileTransport::NowMicros() < m_NextOutputRetryUs) return false;
        const auto sampleRate = m_PlaySampleRate;
        const auto channels = m_PlayChannels.load(std::memory_order_relaxed);
        const auto tryStartStream = [&](aaudio_format_t format, int32_t requestedMode) -> bool
        {
            AAudioStreamBuilder* builder = nullptr;
            if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder)
            {
                return false;
            }

            AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
            AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
            AAudioStreamBuilder_setSampleRate(builder, sampleRate);
            AAudioStreamBuilder_setChannelCount(builder, channels);
            AAudioStreamBuilder_setFormat(builder, format);
            AAudioStreamBuilder_setPerformanceMode(builder, requestedMode);
            using SetInt32Fn = void (*)(AAudioStreamBuilder*, int32_t);
            if (auto fn = reinterpret_cast<SetInt32Fn>(dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setUsage")))
            {
                fn(builder, AAUDIO_USAGE_MEDIA);
            }
#if !defined(OSMIUM_MOBILE_ANDROID)
            if (auto fn = reinterpret_cast<SetInt32Fn>(dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setContentType")))
            {
                fn(builder, AAUDIO_CONTENT_TYPE_MUSIC);
            }
#endif
            AAudioStreamBuilder_setDataCallback(builder, &AndroidAudioEngine::PlaybackCallback, this);
            AAudioStreamBuilder_setErrorCallback(builder, &AndroidAudioEngine::PlaybackErrorCallback, this);

            AAudioStream* stream = nullptr;
            auto result = AAudioStreamBuilder_openStream(builder, &stream);
            AAudioStreamBuilder_delete(builder);
            if (result != AAUDIO_OK || !stream)
            {
                return false;
            }

            const int32_t reportedBurst = AAudioStream_getFramesPerBurst(stream);
            const int32_t burst = std::max(1, reportedBurst);
            const int32_t capacity = AAudioStream_getBufferCapacityInFrames(stream);
            int32_t minimumBuffer = sampleRate / 20;
#if defined(OSMIUM_MOBILE_ANDROID)
            const int32_t mode = AAudioStream_getPerformanceMode(stream);
            const bool shortBurst = reportedBurst > 0 && reportedBurst <= sampleRate / 50;
            if (AAudioStream_getSampleRate(stream) != sampleRate ||
                AAudioStream_getChannelCount(stream) != channels ||
                AAudioStream_getFormat(stream) != format ||
                (requestedMode == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY &&
                    (mode != AAUDIO_PERFORMANCE_MODE_LOW_LATENCY || !shortBurst)))
            {
                AAudioStream_close(stream);
                return false;
            }
            if (mode == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY && shortBurst)
            {
                minimumBuffer = sampleRate / 100;
            }
#endif
            const auto targetFrames = static_cast<int32_t>(std::clamp<int64_t>(
                std::max<int64_t>(static_cast<int64_t>(burst) * 3, minimumBuffer),
                burst, std::max(burst, capacity)));
            AAudioStream_setBufferSizeInFrames(stream, targetFrames);
            const int32_t actualBuffer = AAudioStream_getBufferSizeInFrames(stream);
            const bool useFloat = format == AAUDIO_FORMAT_PCM_FLOAT;
            m_UseFloatOutput.store(useFloat, std::memory_order_release);
            m_PlayStream = stream;
            m_LastHardwareXRunCount = 0;
            m_LastHwTimestampQueryUs = 0;
            m_HwDacLatencyUs = 45000.0;
#if defined(OSMIUM_MOBILE_ANDROID)
            m_OutputCallbackFrames.store(std::min<uint32_t>(burst, kRingFrames / 2), std::memory_order_relaxed);
            m_OutputDeviceId = AAudioStream_getDeviceId(stream);
            m_OutputBufferFloorFrames = actualBuffer > 0 ? actualBuffer : targetFrames;
            m_LastHardwareAdjustmentUs = MobileTransport::NowMicros();
            m_LastOutputCallbackUs.store(m_LastHardwareAdjustmentUs, std::memory_order_relaxed);
            m_HwDacLatencyUs = std::clamp(m_OutputBufferFloorFrames * 1'000'000.0 / sampleRate, 1'000.0, 350'000.0);
            {
                std::lock_guard<std::mutex> lock(m_QueueMutex);
                m_PlaybackReserve = audio::PlaybackReserve{};
                m_TargetRingMs.store(ComputeMinSafeRingMsLocked(sampleRate), std::memory_order_relaxed);
            }
            m_PendingTrimKeepFrames.store(TargetRingFrames(sampleRate), std::memory_order_relaxed);
#endif
            result = AAudioStream_requestStart(stream);
            if (result != AAUDIO_OK)
            {
                LOGW("AAudio start output failed (mode=%d, fmt=%d, result=%d)", requestedMode, format, result);
                ClosePlaybackStream();
                return false;
            }

            m_NextOutputRetryUs = 0;
            m_OutputRetryUs = 250'000;
#if defined(OSMIUM_MOBILE_ANDROID)
            LOGI("AAudio output started (%u Hz, %u ch, fmt=%s, perf=%d, burst=%d, buf=%d, cap=%d, device=%d, ringTargetMs=%d)",
                 sampleRate, channels, useFloat ? "F32" : "I16", mode, burst, actualBuffer, capacity,
                 m_OutputDeviceId, m_TargetRingMs.load(std::memory_order_relaxed));
#else
            LOGI("AAudio output started (%u Hz, %u ch, fmt=%s, burst=%d, buf=%d)",
                 sampleRate, channels, useFloat ? "F32" : "I16", burst, actualBuffer);
#endif
            return true;
        };

#if defined(OSMIUM_MOBILE_ANDROID)
        if (tryStartStream(AAUDIO_FORMAT_PCM_FLOAT, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY) ||
            tryStartStream(AAUDIO_FORMAT_PCM_I16, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY))
        {
            return true;
        }
#endif
        if (tryStartStream(AAUDIO_FORMAT_PCM_FLOAT, AAUDIO_PERFORMANCE_MODE_NONE) ||
            tryStartStream(AAUDIO_FORMAT_PCM_I16, AAUDIO_PERFORMANCE_MODE_NONE))
        {
            return true;
        }
        m_NextOutputRetryUs = MobileTransport::NowMicros() + m_OutputRetryUs;
        m_OutputRetryUs = std::min(m_OutputRetryUs * 2, 2'000'000U);
        LOGW("AAudio output unavailable; retry scheduled");
        return false;
    }

    void AndroidAudioEngine::PlaybackErrorCallback(
        AAudioStream* /*stream*/,
        void* userData,
        aaudio_result_t error)
    {
        auto* self = static_cast<AndroidAudioEngine*>(userData);
        if (!self->m_StreamNeedsRebuild.exchange(true, std::memory_order_acq_rel))
        {
            LOGW("AAudio output stream error (%d), scheduling rebuild", static_cast<int>(error));
            self->m_QueueCv.notify_one();
        }
    }

    aaudio_data_callback_result_t AndroidAudioEngine::PlaybackCallback(
        AAudioStream* /*stream*/,
        void* userData,
        void* audioData,
        int32_t numFrames)
    {
        auto* self = static_cast<AndroidAudioEngine*>(userData);
        if (numFrames <= 0) return AAUDIO_CALLBACK_RESULT_CONTINUE;

        const uint8_t ch = std::clamp<uint8_t>(self->m_PlayChannels.load(std::memory_order_acquire), 1, 2);
        const bool isFloat = self->m_UseFloatOutput.load(std::memory_order_acquire);
        auto* outF = static_cast<float*>(audioData);
        auto* outI16 = static_cast<int16_t*>(audioData);
        const auto callbackFrames = std::min(static_cast<uint32_t>(numFrames), kRingFrames / 2);
        if (callbackFrames > self->m_OutputCallbackFrames.load(std::memory_order_relaxed))
        {
            self->m_OutputCallbackFrames.store(callbackFrames, std::memory_order_relaxed);
        }
#if defined(OSMIUM_MOBILE_ANDROID)
        self->m_LastOutputCallbackUs.store(MobileTransport::NowMicros(), std::memory_order_relaxed);
#endif

        uint32_t r = self->m_RingReadFrame.load(std::memory_order_relaxed);
        const bool reset = self->m_PendingRingReset.exchange(false, std::memory_order_acq_rel);
        uint32_t w = self->m_RingWriteFrame.load(std::memory_order_acquire);

        if (reset)
        {
            const auto discardBefore = self->m_DiscardRingBefore.load(std::memory_order_relaxed);
            if (discardBefore - r <= w - r) r = discardBefore;
            self->m_RingReadFrame.store(r, std::memory_order_release);
            self->m_FracPos = 0.0;
            self->m_HasRingPrev = false;
            self->m_PlayingPcm.store(false, std::memory_order_relaxed);
            self->m_PendingTrimKeepFrames.store(0, std::memory_order_relaxed);
            self->m_FadeAnchorSample[0] = self->m_PrevOutSample[0];
            self->m_FadeAnchorSample[1] = self->m_PrevOutSample[1];
            self->m_CallbackFadeInLeft = 192;
#if defined(OSMIUM_MOBILE_ANDROID)
            self->m_RebufferingPcm = false;
#endif
        }
        else
        {
            const uint32_t requestedKeep = self->m_PendingTrimKeepFrames.exchange(0, std::memory_order_acq_rel);
            if (requestedKeep > 0)
            {
                const uint32_t trimKeep = std::max(requestedKeep, self->TargetRingFrames(self->m_PlaySampleRate));
                const uint32_t availNow = w - r;
                if (availNow > trimKeep)
                {
                    r = w - trimKeep;
                    self->m_RingReadFrame.store(r, std::memory_order_release);
                    self->m_FracPos = 0.0;
                    self->m_HasRingPrev = false;
                    self->m_FadeAnchorSample[0] = self->m_PrevOutSample[0];
                    self->m_FadeAnchorSample[1] = self->m_PrevOutSample[1];
                    self->m_CallbackFadeInLeft = 192;
                }
            }
        }

        const bool muted = self->m_Muted.load(std::memory_order_relaxed);
        const double rate = std::clamp(self->m_PlaybackRate.load(std::memory_order_relaxed), 0.96, 1.04);
        const bool ringReady = self->m_PcmRing.size() >= static_cast<size_t>(kRingFrames) * 2;
        bool playing = self->m_PlayingPcm.load(std::memory_order_relaxed);
        const bool draining = self->m_DrainPlayback.load(std::memory_order_acquire);
        if (!playing && !muted && ringReady)
        {
            auto startFrames = self->TargetRingFrames(self->m_PlaySampleRate);
#if defined(OSMIUM_MOBILE_ANDROID)
            const auto renderFrames = std::min(kRingFrames / 2,
                static_cast<uint32_t>(std::ceil(callbackFrames * std::max(rate, 1.0))) + 2U);
            if (self->m_RebufferingPcm && callbackFrames >= self->m_PlaySampleRate / 25U)
            {
                const auto headroom = std::max(callbackFrames / 4U, self->m_PlaySampleRate / 200U);
                startFrames = std::min(startFrames, renderFrames + headroom);
            }
            startFrames = std::max(startFrames, renderFrames);
#endif
            if (w - r >= startFrames || (draining && w != r))
            {
                playing = true;
                self->m_PlayingPcm.store(true, std::memory_order_relaxed);
#if defined(OSMIUM_MOBILE_ANDROID)
                self->m_RebufferingPcm = false;
#endif
                self->m_FadeAnchorSample[0] = self->m_PrevOutSample[0];
                self->m_FadeAnchorSample[1] = self->m_PrevOutSample[1];
                self->m_CallbackFadeInLeft = 192;
            }
        }

        if (muted || !ringReady || !playing)
        {
            if (muted)
            {
                self->m_RingReadFrame.store(w, std::memory_order_release);
                self->m_FracPos = 0.0;
                self->m_HasRingPrev = false;
                self->m_PlayingPcm.store(false, std::memory_order_relaxed);
#if defined(OSMIUM_MOBILE_ANDROID)
                self->m_RebufferingPcm = false;
#endif
            }
            // Smooth exponential fade-out to silence (~2ms) instead of hard-zero click!
            for (int32_t i = 0; i < numFrames; ++i)
            {
                for (uint8_t c = 0; c < ch; ++c)
                {
                    float s = self->m_PrevOutSample[c] * 0.965f;
                    if (std::fabs(s) < 1e-6f) s = 0.0f;
                    self->m_PrevOutSample[c] = s;
                    if (isFloat)
                    {
                        outF[i * ch + c] = s;
                    }
                    else
                    {
                        float cl = std::clamp(s, -1.0f, 1.0f);
                        outI16[i * ch + c] = static_cast<int16_t>(std::lrintf(cl * 32767.0f));
                    }
                }
            }
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        }

        const float* ring = self->m_PcmRing.data();
        double frac = self->m_FracPos;
        const bool rateIsUnity = (std::fabs(rate - 1.0) < 1e-6);

        for (int32_t i = 0; i < numFrames; ++i)
        {
            if (playing && w == r)
            {
                w = self->m_RingWriteFrame.load(std::memory_order_acquire);
            }

            const uint32_t avail = w - r;
            if (playing && avail != 0)
            {
                float sampleOut[2]{0.0f, 0.0f};
                if ((rateIsUnity && frac < 1e-6) || avail == 1)
                {
                    const uint32_t idx0 = (r & kRingFrameMask) * 2U;
                    for (uint8_t c = 0; c < ch; ++c)
                    {
                        sampleOut[c] = ring[idx0 + c];
                    }
                    r += 1U;
                    frac = 0.0;
                    self->m_HasRingPrev = true;
                }
                else
                {
                    const uint32_t idx0 = (r & kRingFrameMask) * 2U;
                    const uint32_t idx1 = ((r + 1U) & kRingFrameMask) * 2U;
                    const float t = static_cast<float>(frac);
                    if (self->m_HasRingPrev && avail >= 3)
                    {
                        const uint32_t idxM1 = ((r - 1U) & kRingFrameMask) * 2U;
                        const uint32_t idx2 = ((r + 2U) & kRingFrameMask) * 2U;
                        const float t2 = t * t;
                        const float t3 = t2 * t;
                        for (uint8_t c = 0; c < ch; ++c)
                        {
                            const float y0 = ring[idxM1 + c];
                            const float y1 = ring[idx0 + c];
                            const float y2 = ring[idx1 + c];
                            const float y3 = ring[idx2 + c];
                            const float s = 0.5f * (
                                (2.0f * y1) +
                                (-y0 + y2) * t +
                                (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3) * t2 +
                                (-y0 + 3.0f * y1 - 3.0f * y2 + y3) * t3);
                            sampleOut[c] = std::clamp(s, -1.0f, 1.0f);
                        }
                    }
                    else
                    {
                        for (uint8_t c = 0; c < ch; ++c)
                        {
                            const float s0 = ring[idx0 + c];
                            const float s1 = ring[idx1 + c];
                            sampleOut[c] = s0 + (s1 - s0) * t;
                        }
                    }

                    if (rateIsUnity)
                    {
                        frac = std::max(0.0, frac - 1.0 / 1024);
                        ++r;
                        self->m_HasRingPrev = true;
                    }
                    else
                    {
                        frac += rate;
                        const auto step = static_cast<uint32_t>(frac);
                        frac -= static_cast<double>(step);
                        r += std::min(step, avail - 1U);
                        if (step > 0) self->m_HasRingPrev = true;
                    }
                }

                const bool applyFade = (self->m_CallbackFadeInLeft > 0);
                const float alpha = applyFade
                    ? (1.0f - static_cast<float>(self->m_CallbackFadeInLeft) / 192.0f)
                    : 1.0f;
                if (applyFade)
                {
                    self->m_CallbackFadeInLeft--;
                }

                for (uint8_t c = 0; c < ch; ++c)
                {
                    const float s = applyFade
                        ? (self->m_FadeAnchorSample[c] * (1.0f - alpha) + sampleOut[c] * alpha)
                        : sampleOut[c];
                    self->m_PrevOutSample[c] = s;
                    if (isFloat)
                    {
                        outF[i * ch + c] = s;
                    }
                    else
                    {
                        float cl = std::clamp(s, -1.0f, 1.0f);
                        outI16[i * ch + c] = static_cast<int16_t>(std::lrintf(cl * 32767.0f));
                    }
                }
            }
            else
            {
                // Ring underrun: smooth exponential decay from last sample -> ZERO electronic POP!
                if (playing)
                {
                    playing = false;
                    self->m_PlayingPcm.store(false, std::memory_order_relaxed);
                    self->m_HasRingPrev = false;
                    if (!self->m_DrainPlayback.load(std::memory_order_acquire))
                    {
                        self->m_HadUnderrun.store(true, std::memory_order_release);
#if defined(OSMIUM_MOBILE_ANDROID)
                        self->m_RebufferingPcm = true;
#endif
                    }
                }
                for (uint8_t c = 0; c < ch; ++c)
                {
                    float s = self->m_PrevOutSample[c] * 0.965f;
                    if (std::fabs(s) < 1e-6f) s = 0.0f;
                    self->m_PrevOutSample[c] = s;
                    if (isFloat)
                    {
                        outF[i * ch + c] = s;
                    }
                    else
                    {
                        float cl = std::clamp(s, -1.0f, 1.0f);
                        outI16[i * ch + c] = static_cast<int16_t>(std::lrintf(cl * 32767.0f));
                    }
                }
                frac = 0.0;
            }
        }

        self->m_FracPos = frac;
        self->m_RingReadFrame.store(r, std::memory_order_release);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    int AndroidAudioEngine::ComputeMinSafeRingMsLocked(uint32_t sampleRate) const
    {
#if defined(OSMIUM_MOBILE_ANDROID)
        const auto deviceMs = static_cast<int>((DeviceReserveFrames(sampleRate) * 1000 + sampleRate - 1) / sampleRate);
        return m_PlaybackReserve.TargetMs(m_JitterUs, m_PeakExcursionUs, deviceMs);
#else
        static_cast<void>(sampleRate);
        return m_PlaybackReserve.TargetMs(m_JitterUs, m_PeakExcursionUs);
#endif
    }

    uint32_t AndroidAudioEngine::DeviceReserveFrames(uint32_t sampleRate) const
    {
        const uint32_t callbackFrames = m_OutputCallbackFrames.load(std::memory_order_relaxed);
        auto headroom = sampleRate / 50;
#if defined(OSMIUM_MOBILE_ANDROID)
        headroom = std::max(headroom, callbackFrames / 2);
#endif
        return std::min(kRingFrames / 2, callbackFrames + headroom);
    }

    uint32_t AndroidAudioEngine::TargetRingFrames(uint32_t sampleRate) const
    {
        const auto targetMs = static_cast<uint32_t>(m_TargetRingMs.load(std::memory_order_relaxed));
        const uint32_t targetFrames = std::max(sampleRate * targetMs / 1000, DeviceReserveFrames(sampleRate));
        return std::min(targetFrames, kRingFrames / 2);
    }

    bool AndroidAudioEngine::CanFeedRing(uint32_t bufferedFrames, uint32_t sampleRate) const
    {
        auto headroom = sampleRate / 50;
#if defined(OSMIUM_MOBILE_ANDROID)
        headroom = std::max(headroom, m_OutputCallbackFrames.load(std::memory_order_relaxed) / 2);
#endif
        return bufferedFrames < TargetRingFrames(sampleRate) + headroom;
    }

    bool AndroidAudioEngine::NeedsConcealmentSoon(uint32_t bufferedFrames, uint32_t sampleRate, uint64_t nowUs) const
    {
        const auto callbackFrames = m_OutputCallbackFrames.load(std::memory_order_relaxed);
        if (!m_PlayingPcm.load(std::memory_order_relaxed) || bufferedFrames > callbackFrames + sampleRate / 200)
        {
            return false;
        }
#if defined(OSMIUM_MOBILE_ANDROID)
        const auto last = m_LastOutputCallbackUs.load(std::memory_order_relaxed);
        if (callbackFrames >= sampleRate / 25U && last != 0 && nowUs >= last)
        {
            const auto intervalUs = static_cast<uint64_t>(callbackFrames) * 1'000'000 / sampleRate;
            return nowUs - last + 10'000 >= intervalUs;
        }
#else
        static_cast<void>(nowUs);
#endif
        return true;
    }

    void AndroidAudioEngine::EnsureDecodeThreadLocked()
    {
        if (!m_DecodeThread.joinable())
        {
            m_DecodeStop = false;
            m_StatsWindowStartMs = MobileTransport::NowMillis();
            m_DecodeThread = std::thread(&AndroidAudioEngine::DecodeWorkerLoop, this);
        }
    }

    void AndroidAudioEngine::PushOpusFrame(
        const uint8_t* data,
        uint16_t bytes,
        uint16_t sampleRate,
        uint8_t channels,
        uint16_t sampleCount,
        uint32_t sequence,
        uint64_t captureTimeUs,
        uint8_t flags,
        const uint8_t* redundantData,
        uint16_t redundantBytes,
        const uint8_t* earlierData,
        uint16_t earlierLength)
    {
        if (!data || bytes == 0 || bytes > 4096) return;
        if (m_Muted.load(std::memory_order_relaxed)) return;

        const uint64_t nowUs = MobileTransport::NowMicros();
        const uint16_t sr = sampleRate > 0 ? sampleRate : kDefaultSampleRate;
        const uint8_t ch = (channels == 1 || channels == 2) ? channels : 2;
        const uint16_t sc = sampleCount > 0 ? sampleCount : kDefaultFrameSamples;

        {
            std::lock_guard<std::mutex> ql(m_QueueMutex);
            if (m_Muted.load(std::memory_order_relaxed)) return;
            const bool isStreamStart = (flags & osmium::proto::kAudioFlagStreamStart) != 0;
            if (m_HasExpectedSeq && SeqDiff(sequence, m_ExpectedSeq) < 0 &&
                (!isStreamStart || captureTimeUs <= m_LastCaptureUs)) return;
            const auto existing = m_JitterMap.find(sequence);
            if (existing != m_JitterMap.end() && !existing->second.redundant) return;
            EnsureDecodeThreadLocked();
            m_LastPacketReceivedUs = nowUs;

            // RFC3550 inter-arrival jitter + peak late-arrival burst excursion estimator
            if (m_HasLastArrival && captureTimeUs > m_LastCaptureUs &&
                (flags & osmium::proto::kAudioFlagStreamStart) == 0)
            {
                const int64_t dArrival = static_cast<int64_t>(nowUs - m_LastArrivalUs);
                const int64_t dCapture = static_cast<int64_t>(captureTimeUs - m_LastCaptureUs);
                if (dCapture > 0 && dCapture < 250000LL)
                {
                    const int64_t lateUs = dArrival - dCapture;
                    const double err = std::fabs(static_cast<double>(lateUs));
                    m_JitterUs += (std::min(err, 150000.0) - m_JitterUs) / 16.0;
                    if (lateUs > 0)
                    {
                        const double clampedLate = std::min(static_cast<double>(lateUs), 90000.0);
                        if (clampedLate > m_PeakExcursionUs)
                        {
                            m_PeakExcursionUs = m_PeakExcursionUs * 0.35 + clampedLate * 0.65;
                        }
                        else
                        {
                            m_PeakExcursionUs *= 0.985;
                        }
                    }
                    else
                    {
                        m_PeakExcursionUs *= 0.985;
                    }
                    m_TargetRingMs.store(ComputeMinSafeRingMsLocked(sr), std::memory_order_relaxed);
                    m_TelemetryJitterMs.store(
                        static_cast<uint16_t>(std::clamp(std::max(m_JitterUs, m_PeakExcursionUs * 0.5) / 1000.0, 0.0, 500.0)),
                        std::memory_order_relaxed);
                }
            }
            if (captureTimeUs > m_LastCaptureUs)
            {
                m_HasLastArrival = true;
                m_LastArrivalUs = nowUs;
                m_LastCaptureUs = captureTimeUs;
            }

            if (isStreamStart)
            {
                m_JitterMap.clear();
                m_ExpectedSeq = sequence;
                m_HasExpectedSeq = true;
                m_DecodeResetRequested = true;
            }
            else if (!m_HasExpectedSeq)
            {
                m_ExpectedSeq = sequence;
                m_HasExpectedSeq = true;
                m_DecodeResetRequested = true;
            }

            const auto insertRepair = [&](uint32_t offset, const uint8_t* repair, int length)
            {
                if (!repair || length <= 0 || length > 4096 || isStreamStart) return;
                const uint32_t repairedSequence = sequence - offset;
                if (SeqDiff(repairedSequence, m_ExpectedSeq) < 0 ||
                    m_JitterMap.find(repairedSequence) != m_JitterMap.end()) return;
                JitterSlot repaired;
                repaired.sequence = repairedSequence;
                const auto durationUs = audio::FrameDurationUs(sc, sr) * offset;
                repaired.captureTimeUs = captureTimeUs > durationUs ? captureTimeUs - durationUs : 0;
                repaired.arrivalUs = nowUs;
                repaired.sampleRate = sr;
                repaired.channels = ch;
                repaired.sampleCount = sc;
                repaired.redundant = true;
                repaired.data.assign(repair, repair + length);
                m_JitterMap.emplace(repairedSequence, std::move(repaired));
            };
            insertRepair(2, earlierData, earlierLength);
            insertRepair(1, redundantData, redundantBytes);

            if (SeqDiff(sequence, m_ExpectedSeq) >= 0)
            {
                JitterSlot slot;
                slot.sequence = sequence;
                slot.captureTimeUs = captureTimeUs;
                slot.arrivalUs = nowUs;
                slot.sampleRate = sr;
                slot.channels = ch;
                slot.sampleCount = sc;
                slot.flags = flags;
                slot.data.assign(data, data + bytes);
                m_JitterMap.insert_or_assign(sequence, std::move(slot));
            }

            if (audio::TrimBacklog(m_JitterMap, ComputeMinSafeRingMsLocked(sr), m_ExpectedSeq))
            {
                m_DecodeResetRequested = true;
            }
        }
        m_QueueCv.notify_one();
    }

    void AndroidAudioEngine::ApplyFadeIn(float* pcm, int sampleCount, uint8_t ch)
    {
        const int ramp = std::min(sampleCount, kFadeInSamples);
        for (int i = 0; i < ramp; ++i)
        {
            const float g = static_cast<float>(i) / static_cast<float>(ramp);
            for (uint8_t c = 0; c < ch; ++c)
            {
                pcm[i * ch + c] *= g;
            }
        }
    }

    void AndroidAudioEngine::WriteFloatFrames(const float* samples, uint32_t frameCount, uint8_t ch)
    {
        if (!samples || frameCount == 0 || m_PcmRing.size() < static_cast<size_t>(kRingFrames) * 2) return;

        const uint32_t r = m_RingReadFrame.load(std::memory_order_acquire);
        const uint32_t w = m_RingWriteFrame.load(std::memory_order_relaxed);
        const uint32_t used = w - r;
        const uint32_t rate = m_PlaySampleRate > 0 ? m_PlaySampleRate : kDefaultSampleRate;

        const auto targetFrames = TargetRingFrames(rate);
        auto trimHeadroom = rate * 60 / 1000;
#if defined(OSMIUM_MOBILE_ANDROID)
        trimHeadroom = std::max(trimHeadroom, m_OutputCallbackFrames.load(std::memory_order_relaxed));
#endif
        if (used + frameCount > targetFrames + trimHeadroom)
        {
            m_PendingTrimKeepFrames.store(targetFrames, std::memory_order_release);
        }
        if (used + frameCount >= kRingFrames) return;

        float* ring = m_PcmRing.data();
        if (ch == 2)
        {
            const uint32_t writeIdx = w & kRingFrameMask;
            const uint32_t firstFrames = std::min(frameCount, kRingFrames - writeIdx);
            std::memcpy(ring + static_cast<size_t>(writeIdx) * 2, samples,
                        static_cast<size_t>(firstFrames) * 2 * sizeof(float));
            if (frameCount > firstFrames)
            {
                std::memcpy(ring, samples + static_cast<size_t>(firstFrames) * 2,
                            static_cast<size_t>(frameCount - firstFrames) * 2 * sizeof(float));
            }
        }
        else
        {
            for (uint32_t i = 0; i < frameCount; ++i)
            {
                const uint32_t dst = ((w + i) & kRingFrameMask) * 2U;
                ring[dst] = samples[i];
                ring[dst + 1U] = samples[i];
            }
        }
        m_RingWriteFrame.store(w + frameCount, std::memory_order_release);
    }

    void AndroidAudioEngine::UpdateHardwareLatencyEstimate()
    {
        if (!m_PlayStream || m_PlaySampleRate == 0) return;
        const uint64_t nowUs = MobileTransport::NowMicros();
        if (nowUs - m_LastHwTimestampQueryUs < 250000ULL) return;
        m_LastHwTimestampQueryUs = nowUs;

#if defined(OSMIUM_MOBILE_ANDROID)
        const int32_t deviceId = AAudioStream_getDeviceId(m_PlayStream);
        const bool deviceChanged = deviceId > 0 && m_OutputDeviceId > 0 && deviceId != m_OutputDeviceId;
        const auto callbackFrames = m_OutputCallbackFrames.load(std::memory_order_relaxed);
        const auto lastCallbackUs = m_LastOutputCallbackUs.load(std::memory_order_relaxed);
        const auto callbackTimeoutUs = std::max<uint64_t>(1'500'000,
            static_cast<uint64_t>(callbackFrames) * 4'000'000 / m_PlaySampleRate);
        const auto bufferedFrames = m_RingWriteFrame.load(std::memory_order_relaxed) -
            m_RingReadFrame.load(std::memory_order_acquire);
        const bool callbackStalled = bufferedFrames > 0 && lastCallbackUs != 0 &&
            nowUs > lastCallbackUs && nowUs - lastCallbackUs >= callbackTimeoutUs;
        if (deviceChanged || callbackStalled || AAudioStream_getState(m_PlayStream) == AAUDIO_STREAM_STATE_DISCONNECTED)
        {
            if (!m_StreamNeedsRebuild.exchange(true, std::memory_order_acq_rel))
            {
                LOGW("AAudio output needs rebuild (device=%d, next=%d, stalled=%d)",
                     m_OutputDeviceId, deviceId, callbackStalled);
            }
            return;
        }
        if (deviceId > 0) m_OutputDeviceId = deviceId;

        const int32_t xruns = AAudioStream_getXRunCount(m_PlayStream);
        const int32_t burst = AAudioStream_getFramesPerBurst(m_PlayStream);
        const int32_t current = AAudioStream_getBufferSizeInFrames(m_PlayStream);
        if (burst > 0 && current > 0 && xruns >= 0)
        {
            const bool underrun = xruns > m_LastHardwareXRunCount;
            m_LastHardwareXRunCount = xruns;
            if (underrun)
            {
                m_LastHardwareAdjustmentUs = nowUs;
                const auto limit = std::min<int64_t>(AAudioStream_getBufferCapacityInFrames(m_PlayStream),
                    std::max<int64_t>(static_cast<int64_t>(burst) * 4, m_PlaySampleRate / 10));
                const auto target = static_cast<int32_t>(std::min(static_cast<int64_t>(current) + burst, limit));
                if (target > current)
                {
                    const auto actual = AAudioStream_setBufferSizeInFrames(m_PlayStream, target);
                    if (actual > current) LOGI("AAudio buffer grew after underruns (%d -> %d frames)", current, actual);
                }
            }
            else if (current > m_OutputBufferFloorFrames && nowUs - m_LastHardwareAdjustmentUs >= 15'000'000)
            {
                m_LastHardwareAdjustmentUs = nowUs;
                const auto target = std::max(m_OutputBufferFloorFrames, current - burst);
                const auto actual = AAudioStream_setBufferSizeInFrames(m_PlayStream, target);
                if (actual > 0 && actual < current)
                {
                    LOGI("AAudio buffer recovered (%d -> %d frames)", current, actual);
                }
            }
        }
#endif

        int64_t framePosition = 0;
        int64_t timeNanoseconds = 0;
        if (AAudioStream_getTimestamp(m_PlayStream, CLOCK_MONOTONIC, &framePosition, &timeNanoseconds) == AAUDIO_OK)
        {
            const int64_t framesWritten = AAudioStream_getFramesWritten(m_PlayStream);
            const int64_t nowNs = NowMonotonicNanos();
            const int64_t pendingFrames = framesWritten - framePosition;
            if (pendingFrames >= 0 && pendingFrames < static_cast<int64_t>(m_PlaySampleRate) * 2)
            {
                const int64_t deltaTimeUs = (nowNs - timeNanoseconds) / 1000LL;
                const double estUs =
                    (static_cast<double>(pendingFrames) * 1000000.0) / static_cast<double>(m_PlaySampleRate) -
                    static_cast<double>(deltaTimeUs);
                if (estUs >= kMinimumLatencyEstimateUs && estUs <= 350'000.0)
                {
                    m_HwDacLatencyUs = m_HwDacLatencyUs * 0.80 + estUs * 0.20;
                }
            }
        }
    }

    void AndroidAudioEngine::UpdateAvSyncRate(uint64_t audioCaptureTimeUs, uint32_t ringFramesAvail)
    {
        if (!m_PlayStream || !m_PlaySampleRate) return;
        const uint64_t nowUs = MobileTransport::NowMicros();
        const int64_t bufferedUs = ringFramesAvail * 1'000'000LL / m_PlaySampleRate;
        int64_t targetUs = TargetRingFrames(m_PlaySampleRate) * 1'000'000LL / m_PlaySampleRate;
        auto controlBufferUs = bufferedUs;
#if defined(OSMIUM_MOBILE_ANDROID)
        if (!m_PlayingPcm.load(std::memory_order_relaxed) || m_DrainPlayback.load(std::memory_order_relaxed))
        {
            m_SmoothedRingUs = -1.0;
            m_SmoothedRate = 1.0;
            m_PlaybackRate.store(1.0, std::memory_order_relaxed);
            return;
        }
        const int64_t callbackUs = m_OutputCallbackFrames.load(std::memory_order_relaxed) * 1'000'000LL / m_PlaySampleRate;
        const auto meanOffsetUs = std::min(targetUs / 2, (callbackUs + static_cast<int64_t>(audio::kFrameUs)) / 2);
        targetUs -= meanOffsetUs;
        if (m_SmoothedRingUs < 0) m_SmoothedRingUs = static_cast<double>(targetUs);
        m_SmoothedRingUs += (static_cast<double>(bufferedUs) - m_SmoothedRingUs) * 0.125;
        controlBufferUs = static_cast<int64_t>(m_SmoothedRingUs);
#endif
        int64_t targetOffsetUs = 0;
        bool haveSyncRef = false;
        {
            std::lock_guard<std::mutex> sl(m_SyncMutex);
            if (audioCaptureTimeUs && m_HasVideoOffset && nowUs - m_LastVideoRenderUs < 2'500'000)
            {
                targetOffsetUs = m_VideoPresentOffsetUs;
                haveSyncRef = true;
            }
            else if (audioCaptureTimeUs && m_HasClockOffset && m_HasVideoOffset)
            {
                targetOffsetUs = m_ClockOffsetUs + m_VideoPipelineUs;
                haveSyncRef = true;
            }
        }
        const int64_t mismatchUs = static_cast<int64_t>(nowUs) + bufferedUs +
            static_cast<int64_t>(m_HwDacLatencyUs) - static_cast<int64_t>(audioCaptureTimeUs) - targetOffsetUs;
        const double rate = audio::PlaybackRate(controlBufferUs, targetUs, haveSyncRef, mismatchUs);
        m_SmoothedRate += (rate - m_SmoothedRate) * 0.20;
        if (std::abs(m_SmoothedRate - 1.0) < 0.00005) m_SmoothedRate = 1.0;
        m_PlaybackRate.store(m_SmoothedRate, std::memory_order_relaxed);
    }

    void AndroidAudioEngine::DecodeSlot(const JitterSlot& slot)
    {
        if (slot.data.empty() || m_Muted.load(std::memory_order_relaxed)) return;
        if (!EnsurePlayback(slot.sampleRate, slot.channels)) return;

        const uint8_t ch = m_PlayChannels.load(std::memory_order_relaxed);
        const int maxPerCh = static_cast<int>(m_DecodeScratch.size() / std::max<uint8_t>(1, ch));
        const uint32_t ringAvail =
            m_RingWriteFrame.load(std::memory_order_relaxed) - m_RingReadFrame.load(std::memory_order_acquire);
        UpdateAvSyncRate(slot.captureTimeUs, ringAvail);

        int decodedFrames = opus_decode_float(
            m_Decoder,
            slot.data.data(),
            static_cast<int>(slot.data.size()),
            m_DecodeScratch.data(),
            maxPerCh,
            0);
        if (decodedFrames <= 0) return;

        if (m_NeedFadeIn || (slot.flags & osmium::proto::kAudioFlagStreamStart) != 0)
        {
            ApplyFadeIn(m_DecodeScratch.data(), decodedFrames, ch);
            m_NeedFadeIn = false;
        }
        PrepareOutput(m_DecodeScratch.data(), decodedFrames, ch);
        const bool silenceEnd = (slot.flags & osmium::proto::kAudioFlagSilenceEnd) != 0;
        if (!silenceEnd) m_DrainPlayback.store(false, std::memory_order_release);
        if (m_PlayStream) WriteFloatFrames(m_DecodeScratch.data(), static_cast<uint32_t>(decodedFrames), ch);
        if (silenceEnd) m_DrainPlayback.store(true, std::memory_order_release);
        m_ConsecutivePlc = 0;
    }

    void AndroidAudioEngine::ConcealMissingFrame(const JitterSlot& following)
    {
        if (!m_Decoder || m_Muted.load(std::memory_order_relaxed)) return;

        const uint8_t ch = m_PlayChannels.load(std::memory_order_relaxed);
        const int plcFrames = m_PlaySampleRate / 50;
        if (static_cast<int>(m_DecodeScratch.size()) < plcFrames * ch)
        {
            m_DecodeScratch.resize(static_cast<size_t>(plcFrames) * ch);
        }

        const bool hasFec = !following.data.empty() && following.sampleRate == m_PlaySampleRate &&
            following.channels == ch && following.sampleCount == plcFrames &&
            opus_packet_has_lbrr(following.data.data(), static_cast<opus_int32>(following.data.size())) == 1;
        if (!hasFec && m_ConsecutivePlc >= 3)
        {
            m_NeedFadeIn = true;
            return;
        }
        int decoded = hasFec
            ? opus_decode_float(m_Decoder, following.data.data(),
                static_cast<opus_int32>(following.data.size()), m_DecodeScratch.data(), plcFrames, 1)
            : OPUS_INVALID_PACKET;
        const bool recovered = decoded > 0;
        if (!recovered)
        {
            decoded = opus_decode_float(m_Decoder, nullptr, 0, m_DecodeScratch.data(), plcFrames, 0);
        }
        if (decoded > 0)
        {
            if (!recovered && m_ConsecutivePlc >= 1)
            {
                const float startGain = (m_ConsecutivePlc == 1) ? 0.85f : 0.45f;
                const float endGain = (m_ConsecutivePlc == 1) ? 0.45f : 0.0f;
                for (int i = 0; i < decoded; ++i)
                {
                    const float g = startGain + (endGain - startGain) * (static_cast<float>(i) / static_cast<float>(decoded));
                    for (uint8_t c = 0; c < ch; ++c)
                    {
                        m_DecodeScratch[i * ch + c] *= g;
                    }
                }
            }
            PrepareOutput(m_DecodeScratch.data(), decoded, ch);
            if (m_PlayStream) WriteFloatFrames(m_DecodeScratch.data(), static_cast<uint32_t>(decoded), ch);
        }
        m_ConsecutivePlc = recovered ? 0 : m_ConsecutivePlc + 1;
    }

    void AndroidAudioEngine::DecodeWorkerLoop()
    {
        setpriority(PRIO_PROCESS, 0, -6);

        for (;;)
        {
            JitterSlot toDecode;
            JitterSlot fecSource;
            bool doDecode = false;
            bool doPlc = false;
            bool shouldCloseIdle = false;
            bool shouldRebuildOutput = false;

            {
                std::unique_lock<std::mutex> ql(m_QueueMutex);
                const uint32_t srWait = m_PlaySampleRate > 0 ? m_PlaySampleRate : kDefaultSampleRate;
                auto canProcessNowLocked = [this, srWait]() -> bool
                {
                    if (m_DecodeStop || m_DecodeResetRequested || m_StreamNeedsRebuild.load(std::memory_order_acquire))
                    {
                        return true;
                    }
                    if (m_Muted.load(std::memory_order_acquire))
                    {
                        return m_Decoder != nullptr;
                    }
                    if (!m_HasExpectedSeq)
                    {
                        return !m_JitterMap.empty();
                    }
                    if (m_JitterMap.find(m_ExpectedSeq) != m_JitterMap.end())
                    {
                        const uint32_t rf =
                            m_RingWriteFrame.load(std::memory_order_relaxed) -
                            m_RingReadFrame.load(std::memory_order_acquire);
                        return CanFeedRing(rf, srWait);
                    }
                    if (!m_JitterMap.empty())
                    {
                        const int32_t gap = SeqDiff(m_JitterMap.begin()->first, m_ExpectedSeq);
                        if (gap <= 0 || gap > 6) return true;
                    }
                    return false;
                };

                if (!m_HasExpectedSeq && m_JitterMap.empty())
                {
                    m_QueueCv.wait_for(ql, std::chrono::milliseconds(200), canProcessNowLocked);
                }
                else
                {
                    m_QueueCv.wait_for(ql, std::chrono::milliseconds(5), canProcessNowLocked);
                }

                if (m_DecodeStop) break;

                if (m_DecodeResetRequested)
                {
                    m_DecodeResetRequested = false;
                    if (m_Decoder) opus_decoder_ctl(m_Decoder, OPUS_RESET_STATE);
                    std::fill_n(m_OutputClipMemory, 2, 0.0f);
                    m_NeedFadeIn = true;
                    m_ConsecutivePlc = 0;
                }

                const uint64_t nowUs = MobileTransport::NowMicros();
                if (m_HadUnderrun.exchange(false, std::memory_order_acq_rel))
                {
                    if (m_PlaybackReserve.OnUnderrun(nowUs))
                    {
                        const int targetMs = ComputeMinSafeRingMsLocked(srWait);
                        m_TargetRingMs.store(targetMs, std::memory_order_relaxed);
                        LOGI("Audio playback reserve grew to %d ms after PCM underrun", targetMs);
                    }
                }
                else if (m_PlayingPcm.load(std::memory_order_relaxed) && m_PlaybackReserve.Recover(nowUs))
                {
                    m_TargetRingMs.store(ComputeMinSafeRingMsLocked(srWait), std::memory_order_relaxed);
                }

                if (m_Muted.load(std::memory_order_acquire))
                {
                    shouldCloseIdle = (m_Decoder != nullptr);
                }
                else if (m_StreamNeedsRebuild.exchange(false, std::memory_order_acq_rel))
                {
                    shouldRebuildOutput = (m_PlayStream != nullptr);
                }
                else
                {
                    const uint64_t nowMs = nowUs / 1000ULL;
                    const uint32_t sr = m_PlaySampleRate > 0 ? m_PlaySampleRate : kDefaultSampleRate;
                    const uint32_t ringFrames =
                        m_RingWriteFrame.load(std::memory_order_relaxed) -
                        m_RingReadFrame.load(std::memory_order_acquire);
                    const int ringMs = static_cast<int>((static_cast<uint64_t>(ringFrames) * 1000ULL) / sr);

                    m_TelemetryBufferMs.store(
                        static_cast<uint16_t>(std::clamp(ringMs + static_cast<int>(m_JitterMap.size()) * 20, 0, 500)),
                        std::memory_order_relaxed);

                    if (nowMs - m_StatsWindowStartMs >= 1000ULL)
                    {
                        if (m_StatsExpected > 0)
                        {
                            uint32_t permille = (m_StatsLost * 1000U) / m_StatsExpected;
                            m_TelemetryLossPermille.store(
                                static_cast<uint16_t>(std::min<uint32_t>(permille, 1000U)),
                                std::memory_order_relaxed);
                        }
                        else
                        {
                            m_TelemetryLossPermille.store(0, std::memory_order_relaxed);
                        }
                        m_StatsExpected = 0;
                        m_StatsLost = 0;
                        m_StatsWindowStartMs = nowMs;
                    }

                    if (!m_HasExpectedSeq)
                    {
                        if (m_Decoder && m_LastPacketReceivedUs > 0 &&
                            (nowUs - m_LastPacketReceivedUs) >= kIdleKeepAliveUs)
                        {
                            shouldCloseIdle = true;
                        }
                    }
                    else if (m_JitterMap.empty())
                    {
                        if (nowUs - m_LastPacketReceivedUs >= audio::kUnsignaledIdleUs)
                        {
                            m_HasExpectedSeq = false;
                            m_DrainPlayback.store(true, std::memory_order_release);
                        }
                    }
                    else if (const auto exactIt = m_JitterMap.find(m_ExpectedSeq); exactIt != m_JitterMap.end())
                    {
                        if (CanFeedRing(ringFrames, sr))
                        {
                            toDecode = std::move(exactIt->second);
                            m_JitterMap.erase(exactIt);
                            ++m_ExpectedSeq;
                            ++m_StatsExpected;
                            if (toDecode.redundant) ++m_StatsLost;
                            doDecode = true;
                            if ((toDecode.flags & osmium::proto::kAudioFlagSilenceEnd) != 0 && m_JitterMap.empty())
                            {
                                m_HasExpectedSeq = false;
                            }
                        }
                    }
                    else
                    {
                        const auto oldest = m_JitterMap.begin();
                        const int32_t gap = SeqDiff(oldest->first, m_ExpectedSeq);
                        if (gap <= 0)
                        {
                            m_JitterMap.erase(oldest);
                        }
                        else if (gap > 6)
                        {
                            const auto missed = static_cast<uint32_t>(std::min<int32_t>(gap, 25));
                            m_StatsExpected += missed;
                            m_StatsLost += missed;
                            m_ExpectedSeq = oldest->first;
                            m_DecodeResetRequested = true;
                        }
                        else if (CanFeedRing(ringFrames, sr))
                        {
                            const bool aboutToUnderrun = NeedsConcealmentSoon(ringFrames, sr, nowUs);
                            const uint64_t gapBudgetUs = audio::GapWaitUs(m_JitterUs, m_PeakExcursionUs);
                            if (aboutToUnderrun || nowUs - oldest->second.arrivalUs >= gapBudgetUs)
                            {
                                if (gap == 1) fecSource = oldest->second;
                                ++m_ExpectedSeq;
                                ++m_StatsExpected;
                                ++m_StatsLost;
                                doPlc = true;
                            }
                        }
                    }
                }
            }

            if (shouldCloseIdle)
            {
                StopPlayback();
            }
            else if (shouldRebuildOutput)
            {
                ClosePlaybackStream();
                if (!m_Muted.load(std::memory_order_acquire) && !OpenPlaybackStream())
                {
                    m_RingReadFrame.store(m_RingWriteFrame.load(std::memory_order_relaxed), std::memory_order_relaxed);
                }
            }
            else
            {
                UpdateHardwareLatencyEstimate();
                if (doDecode) DecodeSlot(toDecode);
                else if (doPlc) ConcealMissingFrame(fecSource);
            }
        }
    }

    bool AndroidAudioEngine::StartMicCapture(MicFrameCallback callback)
    {
        std::lock_guard<std::mutex> lock(m_MicMutex);
        if (m_MicStream) return true;

        int err = 0;
        m_Encoder = opus_encoder_create(kMicSampleRate, kMicChannels, OPUS_APPLICATION_VOIP, &err);
        if (!m_Encoder || err != OPUS_OK)
        {
            LOGE("opus_encoder_create failed: %d", err);
            return false;
        }
        opus_encoder_ctl(m_Encoder, OPUS_SET_BITRATE(32000));
        opus_encoder_ctl(m_Encoder, OPUS_SET_COMPLEXITY(5));
        opus_encoder_ctl(m_Encoder, OPUS_SET_INBAND_FEC(1));
        opus_encoder_ctl(m_Encoder, OPUS_SET_PACKET_LOSS_PERC(5));
        opus_encoder_ctl(m_Encoder, OPUS_SET_DTX(1));

        m_MicCb = std::move(callback);
        m_MicAccum.clear();
        m_MicAccum.reserve(kMicFrameSamples * 4);
        m_MicReadPos = 0;

        AAudioStreamBuilder* builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder)
        {
            opus_encoder_destroy(m_Encoder);
            m_Encoder = nullptr;
            return false;
        }

        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_INPUT);
        AAudioStreamBuilder_setSampleRate(builder, kMicSampleRate);
        AAudioStreamBuilder_setChannelCount(builder, kMicChannels);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        using SetInputPresetFn = void (*)(AAudioStreamBuilder*, int32_t);
        if (auto fn = reinterpret_cast<SetInputPresetFn>(dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setInputPreset")))
        {
            fn(builder, AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION);
        }
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setDataCallback(builder, &AndroidAudioEngine::MicCallback, this);

        aaudio_result_t res = AAudioStreamBuilder_openStream(builder, &m_MicStream);
        AAudioStreamBuilder_delete(builder);
        if (res != AAUDIO_OK || !m_MicStream)
        {
            LOGW("AAudio mic stream open failed: %d", res);
            opus_encoder_destroy(m_Encoder);
            m_Encoder = nullptr;
            return false;
        }

        if (AAudioStream_requestStart(m_MicStream) != AAUDIO_OK)
        {
            AAudioStream_close(m_MicStream);
            m_MicStream = nullptr;
            opus_encoder_destroy(m_Encoder);
            m_Encoder = nullptr;
            return false;
        }

        LOGI("AAudio mic capture started");
        return true;
    }

    void AndroidAudioEngine::StopMicCapture()
    {
        std::lock_guard<std::mutex> lock(m_MicMutex);
        if (m_MicStream)
        {
            AAudioStream_requestStop(m_MicStream);
            AAudioStream_close(m_MicStream);
            m_MicStream = nullptr;
        }
        if (m_Encoder)
        {
            opus_encoder_destroy(m_Encoder);
            m_Encoder = nullptr;
        }
        m_MicCb = nullptr;
        m_MicAccum.clear();
        m_MicReadPos = 0;
    }

    aaudio_data_callback_result_t AndroidAudioEngine::MicCallback(
        AAudioStream* /*stream*/,
        void* userData,
        void* audioData,
        int32_t numFrames)
    {
        auto* self = static_cast<AndroidAudioEngine*>(userData);
        if (!self->m_Encoder || !self->m_MicCb || numFrames <= 0)
            return AAUDIO_CALLBACK_RESULT_CONTINUE;

        const auto* in = static_cast<const int16_t*>(audioData);
        self->m_MicAccum.insert(self->m_MicAccum.end(), in, in + numFrames);

        while (self->m_MicAccum.size() - self->m_MicReadPos >= kMicFrameSamples)
        {
            int encoded = opus_encode(
                self->m_Encoder,
                self->m_MicAccum.data() + self->m_MicReadPos,
                kMicFrameSamples,
                self->m_MicOutBuf,
                sizeof(self->m_MicOutBuf));
            self->m_MicReadPos += kMicFrameSamples;
            if (encoded > 0)
            {
                self->m_MicCb(
                    self->m_MicOutBuf,
                    static_cast<uint16_t>(encoded),
                    kMicSampleRate,
                    kMicChannels,
                    kMicFrameSamples);
            }
        }
        if (self->m_MicReadPos == self->m_MicAccum.size())
        {
            self->m_MicAccum.clear();
            self->m_MicReadPos = 0;
        }
        else if (self->m_MicReadPos >= static_cast<size_t>(kMicFrameSamples) * 4)
        {
            self->m_MicAccum.erase(self->m_MicAccum.begin(),
                                   self->m_MicAccum.begin() + static_cast<ptrdiff_t>(self->m_MicReadPos));
            self->m_MicReadPos = 0;
        }
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
}
