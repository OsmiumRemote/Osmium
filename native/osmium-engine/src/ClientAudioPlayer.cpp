#include "ClientAudioPlayer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace osmium
{
    namespace
    {
        constexpr int kDefaultSampleRate = 48000;
        constexpr int kDefaultChannels = 2;
        constexpr int kDefaultFrameSamples = 960;
        constexpr int kFadeInSamples = 240;

        inline int32_t SeqDiff(uint32_t a, uint32_t b)
        {
            return static_cast<int32_t>(a - b);
        }
    }

    ClientAudioPlayer::~ClientAudioPlayer()
    {
        Shutdown();
    }

    bool ClientAudioPlayer::Initialize()
    {
        std::lock_guard<std::mutex> lock(m_LifecycleMutex);
        if (m_Initialized.load(std::memory_order_acquire))
        {
            return true;
        }

        if (!SDL_WasInit(SDL_INIT_AUDIO))
        {
            if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
            {
                OSM_LOG_WARN("SDL_InitSubSystem(AUDIO) failed: %s", SDL_GetError());
                return false;
            }
        }

        int err = OPUS_OK;
        m_Opus = opus_decoder_create(kDefaultSampleRate, kDefaultChannels, &err);
        if (!m_Opus || err != OPUS_OK)
        {
            OSM_LOG_ERROR("opus_decoder_create failed: %d", err);
            return false;
        }

        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_F32;
        spec.channels = kDefaultChannels;
        spec.freq = kDefaultSampleRate;
        m_AudioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &OnAudioRequested, this);
        if (!m_AudioStream)
        {
            OSM_LOG_WARN("SDL_OpenAudioDeviceStream failed: %s", SDL_GetError());
            opus_decoder_destroy(m_Opus);
            m_Opus = nullptr;
            return false;
        }

        m_DeviceLatencyUs = 15'000;
        RefreshDeviceLatency();
        m_SampleRate = kDefaultSampleRate;
        m_Channels = kDefaultChannels;
        m_PendingClear.store(false, std::memory_order_relaxed);
        m_Draining.store(false, std::memory_order_relaxed);
        m_HadUnderrun.store(false, std::memory_order_relaxed);
        m_Playing = false;
        m_PcmBuf.resize(5760 * 2);
        ResetDecoder();

        {
            std::lock_guard<std::mutex> ql(m_QueueMutex);
            m_JitterMap.clear();
            m_HasExpectedSeq = false;
            m_ExpectedSeq = 0;
            m_LastPacketReceivedUs = 0;
            m_DecodeResetRequested = false;
            m_HasLastArrival = false;
            m_LastCaptureUs = 0;
            m_JitterUs = 6000.0;
            m_PeakExcursionUs = 10000.0;
            m_PlaybackReserve = {};
            m_StatsExpected = 0;
            m_StatsLost = 0;
            m_StatsWindowStartMs = NowMillis();
        }
        {
            std::lock_guard<std::mutex> sl(m_SyncMutex);
            m_HasClockOffset = false;
            m_ClockOffsetUs = 0;
            m_BestClockRttUs = UINT32_MAX;
            m_LastBestRttResetUs = 0;
            m_HasVideoOffset = false;
            m_VideoPresentOffsetUs = 0;
            m_VideoPipelineUs = 25000;
            m_LastVideoRenderUs = 0;
            m_SmoothedFreqRatio = 1.0f;
            m_AppliedFreqRatio = 1.0f;
        }

        m_StopFlag.store(false, std::memory_order_release);
        m_Initialized.store(true, std::memory_order_release);
        m_WorkerThread = std::thread(&ClientAudioPlayer::WorkerLoop, this);
        return true;
    }

    void ClientAudioPlayer::Shutdown()
    {
        std::lock_guard<std::mutex> lock(m_LifecycleMutex);
        m_Initialized.store(false, std::memory_order_release);
        m_StopFlag.store(true, std::memory_order_release);
        m_QueueCv.notify_all();

        if (m_WorkerThread.joinable())
        {
            m_WorkerThread.join();
        }

        {
            std::lock_guard<std::mutex> ql(m_QueueMutex);
            m_JitterMap.clear();
        }

        if (m_AudioStream)
        {
            SDL_DestroyAudioStream(m_AudioStream);
            m_AudioStream = nullptr;
        }
        if (m_Opus)
        {
            opus_decoder_destroy(m_Opus);
            m_Opus = nullptr;
        }
    }

    void SDLCALL ClientAudioPlayer::OnAudioRequested(void* userdata, SDL_AudioStream*, int additionalBytes, int)
    {
        if (additionalBytes <= 0) return;
        auto& player = *static_cast<ClientAudioPlayer*>(userdata);
        if (!player.m_Draining.load(std::memory_order_acquire) && !player.m_Muted.load(std::memory_order_relaxed))
        {
            player.m_HadUnderrun.store(true, std::memory_order_release);
        }
    }

    void ClientAudioPlayer::SetOutputVolume(float gain)
    {
        if (!std::isfinite(gain)) gain = 1.0f;
        m_OutputGain.store(std::clamp(gain, 0.0f, 1.0f), std::memory_order_relaxed);
    }

    void ClientAudioPlayer::SetMuted(bool muted)
    {
        m_Muted.store(muted, std::memory_order_release);
        if (muted)
        {
            {
                std::lock_guard<std::mutex> ql(m_QueueMutex);
                m_JitterMap.clear();
                m_HasExpectedSeq = false;
                m_PendingClear.store(true, std::memory_order_release);
            }
            m_QueueCv.notify_one();
        }
    }

    void ClientAudioPlayer::NotifyVideoFrameRendered(uint64_t hostCaptureTimeUs, uint64_t clientRenderTimeUs)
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
            if (pipe >= 4000LL && pipe <= 300000LL)
            {
                m_VideoPipelineUs = static_cast<int64_t>(
                    static_cast<double>(m_VideoPipelineUs) * 0.90 + static_cast<double>(pipe) * 0.10);
            }
        }
    }

    void ClientAudioPlayer::RecordClockOffset(int64_t clockOffsetUs, uint32_t rttUs)
    {
        const uint64_t nowUs = NowMicros();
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

        if (rttUs <= m_BestClockRttUs + 3000U)
        {
            if (rttUs < m_BestClockRttUs) m_BestClockRttUs = rttUs;
            m_ClockOffsetUs = static_cast<int64_t>(
                static_cast<double>(m_ClockOffsetUs) * 0.85 + static_cast<double>(clockOffsetUs) * 0.15);
        }
    }

    void ClientAudioPlayer::GetAudioTelemetry(uint16_t& outLossPermille, uint16_t& outJitterMs,
                                              uint16_t& outBufferMs) const
    {
        outLossPermille = m_TelemetryLossPermille.load(std::memory_order_relaxed);
        outJitterMs = m_TelemetryJitterMs.load(std::memory_order_relaxed);
        outBufferMs = m_TelemetryBufferMs.load(std::memory_order_relaxed);
    }

    void ClientAudioPlayer::PushOpusFrame(
        const uint8_t* data,
        int len,
        int sampleRate,
        int channels,
        int sampleCount,
        uint32_t sequence,
        uint64_t captureTimeUs,
        uint8_t flags,
        const uint8_t* redundantData,
        int redundantLen,
        const uint8_t* earlierData,
        int earlierLength)
    {
        if (!m_Initialized.load(std::memory_order_acquire) || !data || len <= 0 || len > 4096) return;
        if (m_Muted.load(std::memory_order_acquire)) return;

        const int sr = sampleRate > 0 ? sampleRate : kDefaultSampleRate;
        const int ch = (channels == 1 || channels == 2) ? channels : kDefaultChannels;
        const int sc = sampleCount > 0 ? sampleCount : kDefaultFrameSamples;

        {
            std::lock_guard<std::mutex> ql(m_QueueMutex);
            if (!m_Initialized.load(std::memory_order_acquire) || m_Muted.load(std::memory_order_acquire)) return;
            const bool isStreamStart = (flags & proto::kAudioFlagStreamStart) != 0;
            const bool behindExpected = m_HasExpectedSeq && SeqDiff(sequence, m_ExpectedSeq) < 0;
            if (behindExpected && (!isStreamStart || captureTimeUs <= m_LastCaptureUs)) return;
            const auto existing = m_JitterMap.find(sequence);
            if (existing != m_JitterMap.end() && !existing->second.redundant) return;
            const uint64_t nowUs = NowMicros();
            m_LastPacketReceivedUs = nowUs;
            if (m_HasLastArrival && captureTimeUs > m_LastCaptureUs && (flags & proto::kAudioFlagStreamStart) == 0)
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

            if (behindExpected) m_JitterMap.clear();
            if (!m_HasExpectedSeq || behindExpected)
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
            insertRepair(1, redundantData, redundantLen);

            if (SeqDiff(sequence, m_ExpectedSeq) >= 0)
            {
                JitterSlot slot;
                slot.captureTimeUs = captureTimeUs;
                slot.arrivalUs = nowUs;
                slot.sampleRate = sr;
                slot.channels = ch;
                slot.sampleCount = sc;
                slot.flags = flags;
                slot.data.assign(data, data + len);
                m_JitterMap.insert_or_assign(sequence, std::move(slot));
            }


            if (audio::TrimBacklog(m_JitterMap, m_PlaybackReserve.TargetMs(m_JitterUs, m_PeakExcursionUs), m_ExpectedSeq))
            {
                m_DecodeResetRequested = true;
            }
        }
        m_QueueCv.notify_one();
    }

    void ClientAudioPlayer::ApplyFadeIn(float* pcm, int sampleCount, int channels)
    {
        const int ramp = std::min(sampleCount, kFadeInSamples);
        for (int i = 0; i < ramp; ++i)
        {
            const float g = static_cast<float>(i) / static_cast<float>(ramp);
            for (int c = 0; c < channels; ++c)
            {
                pcm[i * channels + c] *= g;
            }
        }
    }

    void ClientAudioPlayer::QueueDecodedAudio(int frames)
    {
        if (m_Muted.load(std::memory_order_acquire)) return;
        const int sampleCount = frames * m_Channels;
        const float gain = m_OutputGain.load(std::memory_order_relaxed);
        if (gain < 1.0f)
        {
            for (int i = 0; i < sampleCount; ++i)
            {
                m_PcmBuf[i] *= gain;
            }
        }
        opus_pcm_soft_clip(m_PcmBuf.data(), frames, m_Channels, m_OutputClipMemory);
        SDL_PutAudioStreamData(m_AudioStream, m_PcmBuf.data(), sampleCount * static_cast<int>(sizeof(float)));
    }

    int64_t ClientAudioPlayer::BufferedAudioUs() const
    {
        SDL_AudioSpec output{};
        if (!SDL_GetAudioStreamFormat(m_AudioStream, nullptr, &output)) return 0;
        const auto bytesPerFrame = SDL_AUDIO_FRAMESIZE(output);
        if (output.freq <= 0 || bytesPerFrame == 0) return 0;
        const int available = SDL_GetAudioStreamAvailable(m_AudioStream);
        return std::max(0, available) * 1'000'000LL / (static_cast<int64_t>(output.freq) * bytesPerFrame);
    }

    int64_t ClientAudioPlayer::TargetQueuedUsLocked() const
    {
        const int deviceMinimumMs = static_cast<int>((m_DeviceLatencyUs + 999) / 1000) + audio::kFrameMs;
        return m_PlaybackReserve.TargetMs(m_JitterUs, m_PeakExcursionUs, deviceMinimumMs) * 1000LL;
    }

    void ClientAudioPlayer::RefreshDeviceLatency()
    {
        SDL_AudioSpec deviceSpec{};
        int deviceFrames = 0;
        if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(m_AudioStream), &deviceSpec, &deviceFrames) &&
            deviceSpec.freq > 0 && deviceFrames > 0)
        {
            m_DeviceLatencyUs = std::clamp<int64_t>(deviceFrames * 1'000'000LL / deviceSpec.freq, 4'000, 100'000);
        }
    }

    void ClientAudioPlayer::SetPlaybackActive(bool active)
    {
        if (m_Playing == active) return;
        const bool changed = active ? SDL_ResumeAudioStreamDevice(m_AudioStream)
                                    : SDL_PauseAudioStreamDevice(m_AudioStream);
        if (changed) m_Playing = active;
    }

    void ClientAudioPlayer::DrainPlayback()
    {
        m_Draining.store(true, std::memory_order_release);
        SDL_FlushAudioStream(m_AudioStream);
    }

    void ClientAudioPlayer::ResetDecoder()
    {
        opus_decoder_ctl(m_Opus, OPUS_RESET_STATE);
        std::fill_n(m_OutputClipMemory, 2, 0.0f);
        m_NeedFadeIn = true;
        m_ConsecutivePlc = 0;
    }

    void ClientAudioPlayer::UpdateAvSyncRatio(uint64_t audioCaptureTimeUs, int64_t bufferedUs, int64_t targetUs)
    {
        if (!m_Playing) return;
        const auto nowUs = NowMicros();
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
        const int64_t mismatchUs = static_cast<int64_t>(nowUs) + bufferedUs + m_DeviceLatencyUs -
            static_cast<int64_t>(audioCaptureTimeUs) - targetOffsetUs;
        const float rate = static_cast<float>(audio::PlaybackRate(bufferedUs, targetUs, haveSyncRef, mismatchUs));
        m_SmoothedFreqRatio += (rate - m_SmoothedFreqRatio) * 0.20f;
        if (std::fabs(m_SmoothedFreqRatio - 1.0f) < 0.00005f) m_SmoothedFreqRatio = 1.0f;
        if (std::fabs(m_SmoothedFreqRatio - m_AppliedFreqRatio) >= 0.0004f ||
            (m_SmoothedFreqRatio == 1.0f && m_AppliedFreqRatio != 1.0f))
        {
            if (SDL_SetAudioStreamFrequencyRatio(m_AudioStream, m_SmoothedFreqRatio))
                m_AppliedFreqRatio = m_SmoothedFreqRatio;
        }
    }

    void ClientAudioPlayer::DecodeAndQueueSlot(const JitterSlot& slot, int64_t bufferedUs, int64_t targetUs)
    {
        if (!m_AudioStream || !m_Opus || slot.data.empty() || m_Muted.load(std::memory_order_acquire)) return;

        if (slot.sampleRate != m_SampleRate || slot.channels != m_Channels)
        {
            OpusDecoder* nextDecoder = opus_decoder_create(slot.sampleRate, slot.channels, nullptr);
            if (!nextDecoder) return;
            const SDL_AudioSpec srcSpec{SDL_AUDIO_F32, slot.channels, slot.sampleRate};
            if (!SDL_SetAudioStreamFormat(m_AudioStream, &srcSpec, nullptr))
            {
                opus_decoder_destroy(nextDecoder);
                return;
            }
            opus_decoder_destroy(m_Opus);
            m_Opus = nextDecoder;
            m_SampleRate = slot.sampleRate;
            m_Channels = slot.channels;
            ResetDecoder();
        }
        else if ((slot.flags & proto::kAudioFlagStreamStart) != 0)
        {
            ResetDecoder();
        }

        const int decoded = opus_decode_float(
            m_Opus,
            slot.data.data(),
            static_cast<int>(slot.data.size()),
            m_PcmBuf.data(),
            m_SampleRate * 120 / 1000,
            0);
        if (decoded <= 0 || m_Muted.load(std::memory_order_acquire)) return;
        if (m_NeedFadeIn)
        {
            ApplyFadeIn(m_PcmBuf.data(), decoded, m_Channels);
            m_NeedFadeIn = false;
        }
        UpdateAvSyncRatio(slot.captureTimeUs, bufferedUs, targetUs);
        QueueDecodedAudio(decoded);
        if ((slot.flags & proto::kAudioFlagSilenceEnd) != 0) DrainPlayback();
        else m_Draining.store(false, std::memory_order_release);
        m_ConsecutivePlc = 0;
    }

    void ClientAudioPlayer::ConcealMissingFrame(const JitterSlot& following)
    {
        if (!m_AudioStream || !m_Opus || m_Muted.load(std::memory_order_acquire)) return;

        const int plcSamples = m_SampleRate / 50;

        const bool hasFec = !following.data.empty() && following.sampleRate == m_SampleRate &&
            following.channels == m_Channels && following.sampleCount == plcSamples &&
            opus_packet_has_lbrr(following.data.data(), static_cast<opus_int32>(following.data.size())) == 1;
        if (!hasFec && m_ConsecutivePlc >= 3)
        {
            m_NeedFadeIn = true;
            return;
        }
        int decoded = hasFec
            ? opus_decode_float(m_Opus, following.data.data(),
                static_cast<opus_int32>(following.data.size()), m_PcmBuf.data(), plcSamples, 1)
            : OPUS_INVALID_PACKET;
        const bool recovered = decoded > 0;
        if (!recovered)
        {
            decoded = opus_decode_float(m_Opus, nullptr, 0, m_PcmBuf.data(), plcSamples, 0);
        }
        if (decoded > 0)
        {
            if (!recovered && m_ConsecutivePlc >= 1)
            {
                const float startGain = (m_ConsecutivePlc == 1) ? 0.85f : 0.45f;
                const float endGain = (m_ConsecutivePlc == 1) ? 0.45f : 0.0f;
                for (int i = 0; i < decoded; ++i)
                {
                    const float g = startGain + (endGain - startGain) * (static_cast<float>(i) / static_cast<float>(
                        decoded));
                    for (int c = 0; c < m_Channels; ++c)
                    {
                        m_PcmBuf[i * m_Channels + c] *= g;
                    }
                }
            }
            QueueDecodedAudio(decoded);
        }
        m_ConsecutivePlc = recovered ? 0 : m_ConsecutivePlc + 1;
    }

    void ClientAudioPlayer::WorkerLoop()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

        for (;;)
        {
            if (m_PendingClear.exchange(false, std::memory_order_acq_rel))
            {
                SetPlaybackActive(false);
                SDL_ClearAudioStream(m_AudioStream);
                if (SDL_SetAudioStreamFrequencyRatio(m_AudioStream, 1.0f))
                    m_AppliedFreqRatio = 1.0f;
                m_SmoothedFreqRatio = 1.0f;
                m_TelemetryBufferMs.store(0, std::memory_order_relaxed);
                m_HadUnderrun.store(false, std::memory_order_relaxed);
                m_Draining.store(false, std::memory_order_release);
                ResetDecoder();
            }

            JitterSlot toDecode;
            JitterSlot fecSource;
            bool doDecode = false;
            bool doPlc = false;
            bool pauseAfterUnderrun = false;
            bool drainIdle = false;
            int64_t bufferedUs = 0;
            int64_t targetUs = 0;

            {
                std::unique_lock<std::mutex> ql(m_QueueMutex);
                const auto canProcess = [this]()
                {
                    if (m_StopFlag.load(std::memory_order_acquire) ||
                        m_PendingClear.load(std::memory_order_acquire) ||
                        m_HadUnderrun.load(std::memory_order_acquire))
                    {
                        return true;
                    }
                    return m_HasExpectedSeq && m_JitterMap.find(m_ExpectedSeq) != m_JitterMap.end() &&
                           BufferedAudioUs() < TargetQueuedUsLocked() + static_cast<int64_t>(audio::kFrameUs);
                };
                const auto waitMs = m_HasExpectedSeq || m_Playing ? 5 : 100;
                m_QueueCv.wait_for(ql, std::chrono::milliseconds(waitMs), canProcess);
                if (m_StopFlag.load(std::memory_order_acquire)) break;
                if (m_PendingClear.load(std::memory_order_acquire) || m_Muted.load(std::memory_order_acquire))
                {
                    m_HadUnderrun.store(false, std::memory_order_relaxed);
                    continue;
                }

                if (std::exchange(m_DecodeResetRequested, false)) ResetDecoder();

                const uint64_t nowUs = NowMicros();
                const bool draining = m_Draining.load(std::memory_order_relaxed);
                if (m_HadUnderrun.exchange(false, std::memory_order_acq_rel) && m_Playing && !draining)
                {
                    pauseAfterUnderrun = true;
                    m_NeedFadeIn = true;
                    if (m_PlaybackReserve.OnUnderrun(nowUs))
                    {
                        OSM_LOG_INFO("Windows audio playback reserve grew to %d ms after underrun",
                            static_cast<int>(TargetQueuedUsLocked() / 1000));
                    }
                }
                else if (m_Playing && !draining)
                {
                    m_PlaybackReserve.Recover(nowUs);
                }

                const uint64_t nowMs = nowUs / 1000ULL;
                if (nowMs - m_StatsWindowStartMs >= 1000ULL)
                {
                    RefreshDeviceLatency();
                    const auto lossPermille = m_StatsExpected > 0 ? m_StatsLost * 1000U / m_StatsExpected : 0U;
                    m_TelemetryLossPermille.store(static_cast<uint16_t>(std::min(lossPermille, 1000U)),
                        std::memory_order_relaxed);
                    m_StatsExpected = 0;
                    m_StatsLost = 0;
                    m_StatsWindowStartMs = nowMs;
                }

                bufferedUs = BufferedAudioUs();
                targetUs = TargetQueuedUsLocked();
                const auto totalBufferMs = bufferedUs / 1000 + static_cast<int64_t>(m_JitterMap.size()) * audio::kFrameMs;
                m_TelemetryBufferMs.store(static_cast<uint16_t>(std::clamp<int64_t>(totalBufferMs, 0, 500)),
                    std::memory_order_relaxed);

                const bool canFeed = bufferedUs < targetUs + static_cast<int64_t>(audio::kFrameUs);
                if (m_HasExpectedSeq && m_JitterMap.empty())
                {
                    if (nowUs - m_LastPacketReceivedUs >= audio::kUnsignaledIdleUs)
                    {
                        m_HasExpectedSeq = false;
                        drainIdle = true;
                    }
                }
                else if (m_HasExpectedSeq && canFeed)
                {
                    const auto exactIt = m_JitterMap.find(m_ExpectedSeq);
                    if (exactIt != m_JitterMap.end())
                    {
                        toDecode = std::move(exactIt->second);
                        m_JitterMap.erase(exactIt);
                        ++m_ExpectedSeq;
                        ++m_StatsExpected;
                        if (toDecode.redundant) ++m_StatsLost;
                        doDecode = true;
                        if ((toDecode.flags & proto::kAudioFlagSilenceEnd) != 0 && m_JitterMap.empty())
                        {
                            m_HasExpectedSeq = false;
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
                        else
                        {
                            const bool nearlyEmpty = m_Playing && bufferedUs <= m_DeviceLatencyUs + 5'000;
                            const auto gapBudgetUs = audio::GapWaitUs(m_JitterUs, m_PeakExcursionUs);
                            if (nearlyEmpty || nowUs - oldest->second.arrivalUs >= gapBudgetUs)
                            {
                                if (gap == 1 && (oldest->second.flags & proto::kAudioFlagStreamStart) == 0)
                                    fecSource = oldest->second;
                                ++m_ExpectedSeq;
                                ++m_StatsExpected;
                                ++m_StatsLost;
                                doPlc = true;
                            }
                        }
                    }
                }
            }

            if (pauseAfterUnderrun) SetPlaybackActive(false);
            if (drainIdle) DrainPlayback();
            if (doDecode)
            {
                DecodeAndQueueSlot(toDecode, bufferedUs, targetUs);
            }
            else if (doPlc)
            {
                ConcealMissingFrame(fecSource);
            }

            if (m_Muted.load(std::memory_order_acquire) || m_PendingClear.load(std::memory_order_acquire)) continue;
            const bool draining = m_Draining.load(std::memory_order_relaxed);
            if (!m_Playing)
            {
                const int64_t readyUs = BufferedAudioUs();
                SetPlaybackActive(readyUs >= targetUs || (draining && readyUs > 0));
            }
            else if (draining && BufferedAudioUs() == 0)
            {
                SetPlaybackActive(false);
            }
        }
    }
}
