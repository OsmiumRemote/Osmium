export module Osmium.Core.LanMediaOffer;

import std;
export import Osmium.Core.LanProtocol;

export namespace Osmium::Core
{
    class LanMediaOffer final
    {
    public:
        static constexpr std::size_t Size = 34;

        LanMediaOffer(LanMediaOffer const&) = delete;
        LanMediaOffer& operator=(LanMediaOffer const&) = delete;
        LanMediaOffer(LanMediaOffer&& other) noexcept;
        LanMediaOffer& operator=(LanMediaOffer&& other) noexcept;
        ~LanMediaOffer();

        static LanMediaOffer Create(std::uint16_t port);
        static LanMediaOffer Decode(std::vector<std::byte> payload);

        std::uint16_t Port() const noexcept
        {
            return port_;
        }
        std::span<std::uint8_t const, 32> Key() const noexcept
        {
            return key_;
        }
        std::span<std::uint8_t const, 32> AuthTag() const noexcept
        {
            return authTag_;
        }
        void Send(LanChannel& channel, std::stop_token cancellation, LanDeadline deadline) const;

    private:
        LanMediaOffer() = default;
        std::uint16_t port_{};
        std::array<std::uint8_t, 32> key_{};
        std::array<std::uint8_t, 32> authTag_{};
    };
}
