module Osmium.Core.RelaySendWindow;

import std;

namespace Osmium::Core
{
    RelaySendWindow::RelaySendWindow(int maxBytes) noexcept
        : maxBytes_(std::clamp(maxBytes, 256 * 1024, 4096 * 1024)) { }

    void RelaySendWindow::Reset() noexcept
    {
        Reset(maxBytes_);
    }

    void RelaySendWindow::Reset(int maxBytes) noexcept
    {
        maxBytes_ = std::clamp(maxBytes, 256 * 1024, 4096 * 1024);
        sent_ = 0;
        received_ = 0;
        sampleBytes_ = sampleMs_ = 0;
        limit_ = 256 * 1024;
    }

    std::int64_t RelaySendWindow::InFlight() const noexcept
    {
        return std::max<std::int64_t>(0, sent_.load(std::memory_order_relaxed) - received_.load(std::memory_order_acquire));
    }

    int RelaySendWindow::Available() const noexcept
    {
        return static_cast<int>(std::max<std::int64_t>(0, limit_.load(std::memory_order_relaxed) - InFlight()));
    }

    void RelaySendWindow::Sent(int bytes) noexcept
    {
        if (bytes > 0) sent_.fetch_add(bytes, std::memory_order_release);
    }

    bool RelaySendWindow::Acknowledge(std::int64_t received, std::int64_t nowMs) noexcept
    {
        const auto sent = sent_.load(std::memory_order_acquire);
        if (received <= received_.load(std::memory_order_relaxed) || received > sent) return false;
        const auto elapsed = nowMs - sampleMs_;
        if (!sampleMs_ || elapsed >= SampleIntervalMs)
        {
            if (sampleMs_ && elapsed > 0)
            {
                const double halfSecondBytes = static_cast<double>(received - sampleBytes_) * 500.0 / elapsed;
                limit_.store(static_cast<int>(std::clamp(halfSecondBytes, static_cast<double>(MinBytes), static_cast<double>(maxBytes_))),
                    std::memory_order_release);
            }
            sampleMs_ = nowMs;
            sampleBytes_ = received;
        }
        received_.store(received, std::memory_order_release);
        return true;
    }
}
