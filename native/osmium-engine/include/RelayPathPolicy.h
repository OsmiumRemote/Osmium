#pragma once

#include "OsmiumProtocol.h"

#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace osmium::relaypath
{
    constexpr uint64_t kProbeSpacingMs = 8;
    constexpr int kProbeTimeoutMs = 3200;
    constexpr uint16_t kSamplesPerWindow = 100;
    constexpr uint16_t kProbeSamples = 2 * kSamplesPerWindow;
    constexpr uint64_t kReadyHoldMs = 180;
    constexpr uint64_t kStandbyKeepaliveMs = 600;
    constexpr uint64_t kStandbyFreshMs = 3000;
    constexpr uint64_t kDirectStandbyKeepaliveMs = 900;
    constexpr uint64_t kIdleDirectKeepaliveMs = 1000;
    constexpr uint64_t kDirectUnreachableMs = 5500;
    constexpr uint64_t kDirectVideoLossMs = 10000;
    constexpr uint64_t kVideoRecoverySilenceMs = 2500;
    constexpr uint64_t kVideoRecoveryLossMs = 2000;
    constexpr uint64_t kVerifiedIpv4StandbyGraceMs = 750;
    constexpr unsigned kMaxRelayCycles = 6;

    inline bool DirectUnreachable(uint64_t now, uint64_t lastRx, uint64_t timeoutMs = kDirectUnreachableMs)
    {
        return lastRx != 0 && now >= lastRx && now - lastRx >= timeoutMs;
    }

    inline bool StandbyFresh(uint64_t now, uint64_t lastRx)
    {
        return lastRx != 0 && now >= lastRx && now - lastRx < kStandbyFreshMs;
    }

    inline bool HasFreshLossSample(uint64_t now, uint64_t lastSample, uint64_t receivedSamples,
                                   uint64_t minimumSamples = 24)
    {
        return lastSample != 0 && now >= lastSample && now - lastSample < 1800 && receivedSamples >= minimumSamples;
    }

    inline bool SevereDirectLoss(uint64_t now, uint64_t lastSample, uint32_t lossX100,
                                 uint64_t receivedSamples, bool ipv6, bool videoAssemblyStalled)
    {
        return lossX100 >= (ipv6 ? 1500U : 2500U) &&
            HasFreshLossSample(now, lastSample, receivedSamples, videoAssemblyStalled ? 6 : 24);
    }

    inline bool IdleDirectKeepaliveDue(uint64_t now, uint64_t lastSend, uint64_t lastAttempt)
    {
        const auto last = (std::max)(lastSend, lastAttempt);
        return last != 0 && now >= last && now - last >= kIdleDirectKeepaliveMs;
    }

    struct RelayCycleBudget
    {
        bool RecordReturn(bool persistent)
        {
            return !persistent || ++completed >= kMaxRelayCycles;
        }

        unsigned completed = 0;
    };

    inline int RetryDelayMs(int intervalMs, unsigned failures)
    {
        const int base = std::clamp(intervalMs, 10000, 180000);
        return (std::min)((std::max)(base, 90000), base * (1 << (std::min)(failures, 3U)));
    }

    inline uint16_t NextProbeRound(uint16_t previous)
    {
        return previous == UINT16_MAX ? 1 : static_cast<uint16_t>(previous + 1);
    }

    inline bool IsNewProbeRound(uint16_t received, uint16_t current)
    {
        return received != 0 && (current == 0 ||
            (received != current && static_cast<uint16_t>(received - current) < 0x8000));
    }

    inline std::mutex& BackgroundPunchMutex(proto::PeerRole role)
    {
        static std::mutex client;
        static std::mutex host;
        return role == proto::PeerRole::Host ? host : client;
    }

    static_assert(sizeof(proto::P2pPathProbePayload) + sizeof(proto::EncryptedFrameHeader) + 48 <= 1200);

    struct ProbeResult
    {
        explicit ProbeResult(bool paced = false)
            : windowSize(paced ? 20 : kSamplesPerWindow), windows(paced ? 3 : 2) {}

        void Record(uint16_t sample, bool peerReady)
        {
            const uint16_t total = windowSize * windows;
            if (sample < total && !received[sample])
            {
                received[sample] = true;
                ++counts[sample / windowSize];
            }
            endSeen |= sample >= total;
            peerPassed |= peerReady;
        }

        bool Passed() const
        {
            return endSeen && std::all_of(counts.begin(), counts.begin() + windows,
                [&](uint16_t count) { return count * 100 >= windowSize * 95; });
        }

        const uint16_t windowSize;
        const uint16_t windows;
        std::array<bool, kProbeSamples> received{};
        std::array<uint16_t, 3> counts{};
        bool endSeen = false;
        bool peerPassed = false;
    };

    template <typename Clock, typename Send, typename Receive, typename Cancelled>
    bool VerifyProbe(Clock nowMs, Send send, Receive receive, Cancelled cancelled, bool paced = false)
    {
        const uint64_t deadline = nowMs() + (paced ? 5200 : kProbeTimeoutMs);
        ProbeResult result(paced);
        uint64_t nextSend = 0;
        uint64_t bothReadyAt = 0;
        proto::P2pPathProbePayload packet{};
        std::vector<uint8_t> received;

        while (!cancelled())
        {
            const uint64_t now = nowMs();
            if (now >= deadline) return false;
            if (result.Passed() && result.peerPassed)
            {
                if (bothReadyAt == 0) bothReadyAt = now;
                if (now - bothReadyAt >= kReadyHoldMs) return true;
            }
            if (now >= nextSend)
            {
                packet.ready = result.Passed();
                send(packet);
                ++packet.sample;
                nextSend = now + (paced ? 50 : kProbeSpacingMs);
            }
            const int n = receive(received);
            if (n < 0) return false;
            if (n > 0 && received.size() == sizeof(packet) &&
                received[0] == static_cast<uint8_t>(proto::AppPacketType::P2pPathProbe))
            {
                proto::P2pPathProbePayload sample;
                std::memcpy(&sample, received.data(), sizeof(sample));
                result.Record(sample.sample, sample.ready != 0);
            }
        }
        return false;
    }

    template <typename Clock, typename Send, typename Receive, typename WantsSwitch, typename Active, typename Report>
    bool HoldDirectStandby(Clock nowMs, Send send, Receive receive, WantsSwitch wantsSwitch, Active active,
                           Report reportFresh)
    {
        uint64_t lastRx = nowMs(), nextSend = 0, bothReadyAt = 0, peerReadyAt = 0;
        bool ready = false;
        std::vector<uint8_t> received;
        while (active())
        {
            const uint64_t now = nowMs();
            if (now - lastRx >= kStandbyFreshMs) return false;
            if (!ready && (wantsSwitch() || peerReadyAt != 0))
            {
                ready = true;
                nextSend = 0;
            }
            if (ready && peerReadyAt != 0 && now - peerReadyAt < 250)
            {
                if (bothReadyAt == 0) bothReadyAt = now;
                if (now - bothReadyAt >= 300) return true;
            }
            else bothReadyAt = 0;
            if (now >= nextSend)
            {
                send(ready);
                nextSend = now + (ready ? 60 : kDirectStandbyKeepaliveMs);
            }
            const int size = receive(received);
            if (size < 0) return false;
            if (received.size() != sizeof(proto::P2pStandbyPayload) || size == 0 ||
                received[0] != static_cast<uint8_t>(proto::AppPacketType::P2pPathProbe)) continue;
            proto::P2pStandbyPayload packet{};
            std::memcpy(&packet, received.data(), sizeof(packet));
            lastRx = nowMs();
            reportFresh(lastRx);
            peerReadyAt = packet.ready ? lastRx : 0;
        }
        return false;
    }

    struct DirectHealth
    {
        bool ShouldReturn(uint64_t now, uint64_t promotedAt, uint64_t directRx, uint64_t relayRx,
                          uint32_t lossX100, bool videoStalled)
        {
            if (now < promotedAt || now - promotedAt < 1600) return false;
            const auto lastDirect = (std::max)(directRx, promotedAt);
            const bool silent = DirectUnreachable(now, lastDirect);
            if (lossX100 < 1500 || !videoStalled) badSince = 0;
            else if (badSince == 0 || badSince < promotedAt) badSince = now;
            const bool poor = badSince != 0 && now >= badSince && now - badSince >= kDirectVideoLossMs;
            return StandbyFresh(now, relayRx) && (silent || poor);
        }

        uint64_t badSince = 0;
    };

    struct MediaPathHealth
    {
        uint64_t Update(uint64_t now, uint64_t lastRx, uint32_t lossX100, uint32_t rttMs)
        {
            const bool silent = lastRx != 0 && now >= lastRx && now - lastRx >= 1700;
            const bool poor = silent || lossX100 >= 1200 || (rttMs >= 240 && lossX100 >= 300);
            if (!poor) badSince = 0;
            else if (badSince == 0) badSince = now;
            return silent ? lastRx : badSince;
        }

        uint64_t badSince = 0;
    };
}
