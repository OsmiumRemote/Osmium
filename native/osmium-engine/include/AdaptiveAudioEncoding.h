#pragma once

#include "OsmiumProtocol.h"
#include <opus.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <utility>

namespace osmium::audio
{
    struct EncoderTuning
    {
        int bitrateKbps = 192;
        int lossPercent = 0;
        int bandwidth = OPUS_BANDWIDTH_FULLBAND;
        int forceChannels = OPUS_AUTO;
        int fec = 0;
        int signal = OPUS_AUTO;
        bool redundancy = false;

        bool operator==(const EncoderTuning& other) const
        {
            return bitrateKbps == other.bitrateKbps && lossPercent == other.lossPercent &&
                bandwidth == other.bandwidth && forceChannels == other.forceChannels &&
                fec == other.fec && signal == other.signal && redundancy == other.redundancy;
        }
    };

    inline void ConfigureOpusEncoder(OpusEncoder* encoder, const EncoderTuning& tuning)
    {
        opus_encoder_ctl(encoder, OPUS_SET_BITRATE(tuning.bitrateKbps * 1000));
        opus_encoder_ctl(encoder, OPUS_SET_MAX_BANDWIDTH(tuning.bandwidth));
        opus_encoder_ctl(encoder, OPUS_SET_FORCE_CHANNELS(tuning.forceChannels));
        opus_encoder_ctl(encoder, OPUS_SET_PACKET_LOSS_PERC(tuning.lossPercent));
        opus_encoder_ctl(encoder, OPUS_SET_INBAND_FEC(tuning.fec));
        opus_encoder_ctl(encoder, OPUS_SET_SIGNAL(tuning.signal));
    }

    class AdaptiveAudioEncoding
    {
    public:
        explicit AdaptiveAudioEncoding(int cleanBitrateKbps = 192) : m_CleanBitrateKbps(cleanBitrateKbps) {}

        void SetMusicProfile(bool musicProfile)
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_MusicProfile = musicProfile;
        }

        void SetRequestedQuality(uint16_t bitrateKbps, uint8_t preset)
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_RequestedBitrateKbps = bitrateKbps != 0
                ? std::clamp<int>(bitrateKbps, 32, 320)
                : preset == 1 ? 128 : preset == 2 ? 192 : preset == 3 ? 256 : 0;
        }

        void Observe(const proto::AudioPingPongPayload& report, uint64_t nowUs)
        {
            if ((report.hdr.flags & proto::kAudioPingFlagHasTelemetry) == 0) return;
            const auto loss = report.audioLossPermille;
            const auto jitter = report.hdr.reserved;
            std::lock_guard<std::mutex> lock(m_Mutex);
            const int tier = m_MusicProfile
                ? (loss >= 120 ? 3 : loss >= 55 || jitter >= 65 ? 2 : loss >= 10 || jitter >= 35 ? 1 : 0)
                : (loss >= 120 || jitter >= 65 ? 3 : loss >= 55 || jitter >= 35 ? 2 : loss >= 10 || jitter >= 16 ? 1 : 0);
            if (report.clientTimeUs != 0 && report.clientTimeUs <= m_LastClientReportUs) return;
            m_LastClientReportUs = report.clientTimeUs;
            if (tier >= m_Tier)
            {
                m_Tier = tier;
                m_LastUnstableUs = nowUs;
            }
            else if (nowUs >= m_LastUnstableUs && nowUs - m_LastUnstableUs >= 2'000'000)
            {
                --m_Tier;
                m_LastUnstableUs = nowUs;
            }
        }

        EncoderTuning Desired() const
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            EncoderTuning tuning;
            constexpr int bitrates[] = { 192, 120, 80, 48 };
            constexpr int loss[] = { 0, 5, 12, 22 };
            tuning.lossPercent = loss[m_Tier];
            tuning.redundancy = m_Tier >= 1;
            if (m_MusicProfile)
            {
                constexpr int musicBitrates[] = { 256, 192, 128, 96 };
                tuning.bitrateKbps = m_RequestedBitrateKbps != 0 ? m_RequestedBitrateKbps : musicBitrates[m_Tier];
                tuning.bandwidth = m_RequestedBitrateKbps == 0 && m_Tier == 3
                    ? OPUS_BANDWIDTH_SUPERWIDEBAND : OPUS_BANDWIDTH_FULLBAND;
                tuning.forceChannels = 2;
                tuning.signal = OPUS_SIGNAL_MUSIC;
                tuning.fec = m_Tier == 0 ? 0 : m_Tier == 3 ? 1 : 2;
                return tuning;
            }
            tuning.bitrateKbps = m_RequestedBitrateKbps != 0 ? m_RequestedBitrateKbps
                : std::min(m_CleanBitrateKbps, bitrates[m_Tier]);
            tuning.bandwidth = m_RequestedBitrateKbps != 0 || m_Tier < 2
                ? OPUS_BANDWIDTH_FULLBAND : m_Tier == 2 ? OPUS_BANDWIDTH_SUPERWIDEBAND : OPUS_BANDWIDTH_WIDEBAND;
            tuning.forceChannels = m_RequestedBitrateKbps == 0 && m_Tier == 3 ? 1 : OPUS_AUTO;
            tuning.fec = m_Tier >= 2 ? 1 : 2;
            return tuning;
        }

    private:
        const int m_CleanBitrateKbps;
        mutable std::mutex m_Mutex;
        bool m_MusicProfile = false;
        int m_RequestedBitrateKbps = 0;
        int m_Tier = 0;
        uint64_t m_LastUnstableUs = 0;
        uint64_t m_LastClientReportUs = 0;
    };

    class PreviousOpusFrame
    {
    public:
        void Reset() { m_Length = 0; }

        std::pair<const uint8_t*, int> Data(bool enabled, int packetBytes, int maxBytes) const
        {
            if (!enabled || !m_Length || packetBytes + m_Length > maxBytes) return {nullptr, 0};
            return {m_Data.data(), m_Length};
        }

        void Store(const uint8_t* data, int length)
        {
            if (length <= 0 || length > static_cast<int>(m_Data.size()))
            {
                Reset();
                return;
            }
            std::copy_n(data, length, m_Data.begin());
            m_Length = length;
        }

    private:
        std::array<uint8_t, proto::kMaxAudioOpusBytes> m_Data{};
        int m_Length = 0;
    };
}
