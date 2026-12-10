module;

#include <windows.h>
#include <ws2tcpip.h>

module Osmium.Core.PortMappingProtocol;

import std;

namespace Osmium::Core
{
    bool IsValidPortMappingAddress(std::wstring_view address) noexcept
    {
        if (address.empty() || address.size() > 253) return false;
        std::wstring value(address);
        in6_addr address6{};
        in_addr address4{};
        if (InetPtonW(AF_INET, value.c_str(), &address4) == 1 || InetPtonW(AF_INET6, value.c_str(), &address6) == 1) return true;
        if (value.back() == L'.') value.pop_back();
        if (value.empty()) return false;
        std::size_t begin{};
        while (begin < value.size())
        {
            const auto end = value.find(L'.', begin);
            const auto label = value.substr(begin, end == std::wstring::npos ? value.size() - begin : end - begin);
            if (label.empty() || label.size() > 63 || label.front() == L'-' || label.back() == L'-') return false;
            if (!std::ranges::all_of(label, [](wchar_t ch)
            {
                return (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
                    (ch >= L'0' && ch <= L'9') || ch == L'-';
            })) return false;
            if (end == std::wstring::npos) break;
            begin = end + 1;
        }
        return true;
    }

    std::vector<std::byte> EncodePortMappingPacket(PortMappingCommand command, std::uint32_t id,
        std::span<std::byte const> payload)
    {
        if (!id || payload.size() > MaxPortPacketBytes - 5) throw std::invalid_argument("Invalid port mapping packet size or ID");
        std::vector<std::byte> packet(5 + payload.size());
        packet[0] = static_cast<std::byte>(command);
        for (unsigned shift = 0; shift < 32; shift += 8) packet[1 + shift / 8] = static_cast<std::byte>((id >> shift) & 0xff);
        std::ranges::copy(payload, packet.begin() + 5);
        return packet;
    }

    std::optional<PortMappingPacket> DecodePortMappingPacket(std::span<std::byte const> packet)
    {
        if (packet.size() < 5 || packet.size() > MaxPortPacketBytes) return std::nullopt;
        const auto command = std::to_integer<std::uint8_t>(packet[0]);
        if (command < static_cast<std::uint8_t>(PortMappingCommand::Allow) ||
            command > static_cast<std::uint8_t>(PortMappingCommand::TerminalClosed)) return std::nullopt;
        const std::uint32_t id = std::to_integer<std::uint32_t>(packet[1]) |
            (std::to_integer<std::uint32_t>(packet[2]) << 8) |
            (std::to_integer<std::uint32_t>(packet[3]) << 16) |
            (std::to_integer<std::uint32_t>(packet[4]) << 24);
        if (!id) return std::nullopt;
        PortMappingPacket result;
        result.Command = static_cast<PortMappingCommand>(command);
        result.Id = id;
        result.Payload.assign(packet.begin() + 5, packet.end());
        return result;
    }
}
