#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace osmium::audio
{
    constexpr uint64_t kFrameUs = 20'000;
    constexpr int kFrameMs = static_cast<int>(kFrameUs / 1000);
    constexpr uint64_t kUnsignaledIdleUs = 350'000;

    class PlaybackReserve
    {
    public:
        int TargetMs(double jitterUs, double lateBurstUs, int deviceMinimumMs = 0) const
        {
            const auto networkMs = static_cast<int>(std::clamp(std::ceil(std::max(jitterUs * 0.003 + 20.0,
                lateBurstUs * 0.00075 + 22.0)), 24.0, 118.0));
            return std::max({40, networkMs, deviceMinimumMs}) + m_UnderrunMs;
        }

        bool OnUnderrun(uint64_t nowUs)
        {
            m_LastAdjustmentUs = nowUs;
            if (m_UnderrunMs >= 3 * kFrameMs) return false;
            m_UnderrunMs += kFrameMs;
            return true;
        }

        bool Recover(uint64_t nowUs)
        {
            if (m_UnderrunMs == 0 || nowUs - m_LastAdjustmentUs < 10'000'000) return false;
            m_UnderrunMs -= kFrameMs;
            m_LastAdjustmentUs = nowUs;
            return true;
        }

    private:
        int m_UnderrunMs = 0;
        uint64_t m_LastAdjustmentUs = 0;
    };

    inline uint64_t FrameDurationUs(uint32_t samples, uint32_t rate)
    {
        return rate && samples ? std::clamp(samples * 1'000'000ULL / rate, 2'500ULL, 120'000ULL) : kFrameUs;
    }

    inline uint64_t GapWaitUs(double jitterUs, double lateBurstUs)
    {
        return static_cast<uint64_t>(std::clamp(
            std::max(jitterUs * 2.5 + 17'000.0, lateBurstUs * 0.7 + 20'000.0),
            27'000.0, 86'000.0));
    }

    inline int BacklogWindowMs(int targetBufferMs)
    {
        return targetBufferMs + 60;
    }

    template<typename Queue>
    bool TrimBacklog(Queue& queue, int targetBufferMs, uint32_t& expected)
    {
        const uint64_t windowUs = static_cast<uint64_t>(BacklogWindowMs(targetBufferMs)) * 1000;
        const auto slotLimit = std::max<std::size_t>(6, (windowUs + kFrameUs - 1) / kFrameUs);
        if (queue.size() <= slotLimit) return false;
        while (queue.size() > slotLimit) queue.erase(queue.begin());
        expected = queue.begin()->first;
        return true;
    }

    inline double PlaybackRate(int64_t bufferedUs, int64_t targetBufferUs, bool synchronized, int64_t avErrorUs)
    {
        const int64_t syncAdjustmentUs = synchronized ? std::clamp<int64_t>(avErrorUs / 8, -6'000, 6'000) : 0;
        const int64_t bufferErrorUs = bufferedUs - targetBufferUs + syncAdjustmentUs;
        return std::abs(bufferErrorUs) <= 4'000 ? 1.0
            : std::clamp(1.0 + bufferErrorUs / 3'000'000.0, 0.996, 1.004);
    }

    inline int64_t TrackVideoOffset(int64_t offsetUs, int64_t sampleUs, bool hasOffset)
    {
        if (!hasOffset || std::abs(sampleUs - offsetUs) > 400'000) return sampleUs;
        return offsetUs + (sampleUs - offsetUs) / (sampleUs < offsetUs - 20'000 ? 4 : 12);
    }
}
