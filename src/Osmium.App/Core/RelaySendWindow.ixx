export module Osmium.Core.RelaySendWindow;

import std;

export namespace Osmium::Core
{
    class RelaySendWindow final
    {
    public:
        explicit RelaySendWindow(int maxBytes = 1024 * 1024) noexcept;
        void Reset() noexcept;
        void Reset(int maxBytes) noexcept;
        std::int64_t InFlight() const noexcept;
        int Available() const noexcept;
        void Sent(int bytes) noexcept;
        bool Acknowledge(std::int64_t received, std::int64_t nowMs) noexcept;

    private:
        static constexpr int MinBytes = 64 * 1024;
        static constexpr std::int64_t SampleIntervalMs = 250;
        int maxBytes_;
        std::atomic<std::int64_t> sent_{};
        std::atomic<std::int64_t> received_{};
        std::int64_t sampleBytes_{};
        std::int64_t sampleMs_{};
        std::atomic<int> limit_{ 256 * 1024 };
    };
}
