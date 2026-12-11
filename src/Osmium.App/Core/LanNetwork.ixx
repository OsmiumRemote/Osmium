export module Osmium.Core.LanNetwork;

import std;

export namespace Osmium::Core
{
    using LanIPv4Address = std::array<std::uint8_t, 4>;

    struct LanNetworkInterface final
    {
        LanIPv4Address Address{};
        std::optional<LanIPv4Address> Broadcast;
        std::uint32_t Network{};
        std::uint32_t Mask{};

        bool Reaches(LanIPv4Address const& peer) const noexcept;
    };

    bool TryParseLanAddress(std::wstring_view text, LanIPv4Address& address) noexcept;
    bool TryParseLanPort(std::wstring_view text, std::uint16_t& port) noexcept;
    std::vector<LanNetworkInterface> GetLanNetworkInterfaces();
    bool IsPrivateLanAddress(LanIPv4Address const& address) noexcept;
    std::uint32_t LanIPv4Number(LanIPv4Address const& address) noexcept;
}
