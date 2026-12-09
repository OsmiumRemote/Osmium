module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>

module Osmium.Core.LanNetwork;

import std;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::size_t MaxAddresses = 16;

        bool IsUnicodeWhitespace(wchar_t value) noexcept
        {
            const auto codePoint = static_cast<std::uint16_t>(value);
            return (codePoint >= 0x0009 && codePoint <= 0x000D) || codePoint == 0x0020 || codePoint == 0x0085 ||
                codePoint == 0x00A0 || codePoint == 0x1680 || (codePoint >= 0x2000 && codePoint <= 0x200A) ||
                codePoint == 0x2028 || codePoint == 0x2029 || codePoint == 0x202F || codePoint == 0x205F || codePoint == 0x3000;
        }

        LanIPv4Address FromNumber(std::uint32_t value) noexcept
        {
            return {
                static_cast<std::uint8_t>(value >> 24),
                static_cast<std::uint8_t>(value >> 16),
                static_cast<std::uint8_t>(value >> 8),
                static_cast<std::uint8_t>(value)
            };
        }
    }

    std::uint32_t LanIPv4Number(LanIPv4Address const& address) noexcept
    {
        return (static_cast<std::uint32_t>(address[0]) << 24) |
            (static_cast<std::uint32_t>(address[1]) << 16) |
            (static_cast<std::uint32_t>(address[2]) << 8) |
            static_cast<std::uint32_t>(address[3]);
    }

    bool IsPrivateLanAddress(LanIPv4Address const& address) noexcept
    {
        const auto ip = LanIPv4Number(address);
        return (ip >> 24) == 10 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8;
    }

    bool LanNetworkInterface::Reaches(LanIPv4Address const& peer) const noexcept
    {
        if (!IsPrivateLanAddress(peer) || peer == Address || (Broadcast && peer == *Broadcast)) return false;
        const auto value = LanIPv4Number(peer);
        return (value & Mask) == Network && (value != Network || Mask == 0xFFFFFFFE);
    }

    bool TryParseLanAddress(std::wstring_view text, LanIPv4Address& address) noexcept
    {
        address = {};
        while (!text.empty() && IsUnicodeWhitespace(text.front())) text.remove_prefix(1);
        while (!text.empty() && IsUnicodeWhitespace(text.back())) text.remove_suffix(1);
        if (text.empty() || text.size() > 15) return false;

        std::array<wchar_t, 16> input{};
        std::ranges::copy(text, input.begin());
        IN_ADDR parsed{};
        if (InetPtonW(AF_INET, input.data(), &parsed) != 1) return false;

        const auto hostOrder = ntohl(parsed.S_un.S_addr);
        const auto candidate = FromNumber(hostOrder);
        if (!IsPrivateLanAddress(candidate)) return false;

        std::array<wchar_t, 16> canonical{};
        if (!InetNtopW(AF_INET, &parsed, canonical.data(), static_cast<DWORD>(canonical.size())) ||
            text != canonical.data()) return false;
        address = candidate;
        return true;
    }

    bool TryParseLanPort(std::wstring_view text, std::uint16_t& port) noexcept
    {
        port = 0;
        while (!text.empty() && IsUnicodeWhitespace(text.front())) text.remove_prefix(1);
        while (!text.empty() && IsUnicodeWhitespace(text.back())) text.remove_suffix(1);
        if (text.empty() || text.size() > 5) return false;

        std::uint32_t value{};
        for (const wchar_t digit : text)
        {
            if (digit < L'0' || digit > L'9') return false;
            value = value * 10 + static_cast<std::uint32_t>(digit - L'0');
            if (value > std::numeric_limits<std::uint16_t>::max()) return false;
        }
        if (value == 0) return false;
        port = static_cast<std::uint16_t>(value);
        return true;
    }

    std::vector<LanNetworkInterface> GetLanNetworkInterfaces()
    {
        constexpr ULONG Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        ULONG size = 16 * 1024;
        std::vector<std::byte> storage(size);
        ULONG result{};
        for (;;)
        {
            auto* adapters = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(storage.data());
            result = GetAdaptersAddresses(AF_INET, Flags, nullptr, adapters, &size);
            if (result != ERROR_BUFFER_OVERFLOW) break;
            storage.resize(size);
        }
        if (result != NO_ERROR) return {};

        std::vector<LanNetworkInterface> networks;
        networks.reserve(MaxAddresses);
        for (auto* adapter = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(storage.data()); adapter; adapter = adapter->Next)
        {
            if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK ||
                adapter->IfType == IF_TYPE_TUNNEL) continue;

            for (auto* unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next)
            {
                if (!unicast->Address.lpSockaddr || unicast->Address.lpSockaddr->sa_family != AF_INET ||
                    unicast->OnLinkPrefixLength < 1 || unicast->OnLinkPrefixLength > 31) continue;

                const auto* address = reinterpret_cast<sockaddr_in const*>(unicast->Address.lpSockaddr);
                const auto ip = FromNumber(ntohl(address->sin_addr.s_addr));
                if (!IsPrivateLanAddress(ip)) continue;

                const auto mask = std::numeric_limits<std::uint32_t>::max() << (32 - unicast->OnLinkPrefixLength);
                const auto network = LanIPv4Number(ip) & mask;
                const auto broadcast = unicast->OnLinkPrefixLength == 31
                    ? std::optional<LanIPv4Address>{} : std::optional{FromNumber(network | ~mask)};
                networks.push_back({ip, broadcast, network, mask});
                if (networks.size() == MaxAddresses) return networks;
            }
        }
        return networks;
    }
}
