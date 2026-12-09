module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>

module Osmium.Core.LanDiscovery;

import std;
import Osmium.Core.LanNetwork;
import Osmium.Core.OsmiumSettings;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::size_t MaxResults = 32;
        constexpr std::size_t MaxPacketsPerSearch = 128;
        constexpr std::chrono::milliseconds ScanTimeout{1800};
        constexpr std::chrono::milliseconds PollInterval{50};
        constexpr std::size_t KindOffset = 8;
        constexpr std::size_t NonceOffset = 9;
        constexpr std::size_t NonceBytes = 16;
        constexpr std::size_t FingerprintOffset = NonceOffset + NonceBytes;
        constexpr std::size_t PortOffset = FingerprintOffset + 32;
        constexpr std::size_t NameLengthOffset = PortOffset + 2;
        constexpr std::size_t NameOffset = NameLengthOffset + 1;
        constexpr std::size_t PacketBytes = NameOffset + 64;
        constexpr std::uint16_t Port = static_cast<std::uint16_t>(OsmiumSettings::DefaultLanPort);
        constexpr std::uint8_t Query = 1;
        constexpr std::uint8_t Reply = 2;
        constexpr std::array<char, 8> Magic{'O', 'S', 'M', 'L', 'A', 'N', '0', '1'};

        class WinsockSession final
        {
        public:
            WinsockSession()
            {
                WSADATA data{};
                const int result = WSAStartup(MAKEWORD(2, 2), &data);
                if (result != 0) throw std::system_error(result, std::system_category(), "WSAStartup");
            }
            ~WinsockSession() { WSACleanup(); }
            WinsockSession(WinsockSession const&) = delete;
            WinsockSession& operator=(WinsockSession const&) = delete;
        };

        class UniqueSocket final
        {
        public:
            explicit UniqueSocket(SOCKET socket = INVALID_SOCKET) noexcept : socket_(socket) { }
            ~UniqueSocket() { if (socket_ != INVALID_SOCKET) closesocket(socket_); }
            UniqueSocket(UniqueSocket const&) = delete;
            UniqueSocket& operator=(UniqueSocket const&) = delete;
            SOCKET get() const noexcept { return socket_; }
        private:
            SOCKET socket_;
        };

        void ThrowSocketError(char const* operation)
        {
            throw std::system_error(WSAGetLastError(), std::system_category(), operation);
        }

        void ThrowLanCancellation()
        {
            throw std::system_error(std::make_error_code(std::errc::operation_canceled), "LAN discovery cancelled");
        }

        std::uint32_t ReadIPv4(sockaddr_in const& address) noexcept
        {
            return ntohl(address.sin_addr.s_addr);
        }

        std::wstring FormatIPv4(LanIPv4Address const& address)
        {
            IN_ADDR value{};
            value.S_un.S_addr = htonl(LanIPv4Number(address));
            std::array<wchar_t, 16> text{};
            if (!InetNtopW(AF_INET, &value, text.data(), static_cast<DWORD>(text.size()))) return {};
            return text.data();
        }

        bool IsFormatCharacter(std::uint32_t value) noexcept
        {
            return value == 0x00AD || (value >= 0x0600 && value <= 0x0605) || value == 0x061C ||
                value == 0x06DD || value == 0x070F || (value >= 0x0890 && value <= 0x0891) ||
                value == 0x08E2 || value == 0x180E || (value >= 0x200B && value <= 0x200F) ||
                (value >= 0x202A && value <= 0x202E) || (value >= 0x2060 && value <= 0x2064) ||
                (value >= 0x2066 && value <= 0x206F) || value == 0xFEFF ||
                (value >= 0xFFF9 && value <= 0xFFFB) || value == 0x110BD || value == 0x110CD ||
                (value >= 0x13430 && value <= 0x1343F) || (value >= 0x1BCA0 && value <= 0x1BCA3) ||
                (value >= 0x1D173 && value <= 0x1D17A) || value == 0xE0001 ||
                (value >= 0xE0020 && value <= 0xE007F);
        }

        bool IsWhitespace(std::uint32_t value) noexcept
        {
            return (value >= 0x0009 && value <= 0x000D) || value == 0x0020 || value == 0x0085 ||
                value == 0x00A0 || value == 0x1680 || (value >= 0x2000 && value <= 0x200A) ||
                value == 0x2028 || value == 0x2029 || value == 0x202F || value == 0x205F || value == 0x3000;
        }

        std::uint32_t NextCodePoint(std::wstring_view text, std::size_t& offset) noexcept
        {
            const auto first = static_cast<std::uint16_t>(text[offset++]);
            if (first >= 0xD800 && first <= 0xDBFF)
            {
                if (offset == text.size()) return 0xFFFD;
                const auto second = static_cast<std::uint16_t>(text[offset]);
                if (second < 0xDC00 || second > 0xDFFF) return 0xFFFD;
                ++offset;
                return 0x10000 + ((first - 0xD800) << 10) + (second - 0xDC00);
            }
            if (first >= 0xDC00 && first <= 0xDFFF) return 0xFFFD;
            return first;
        }

        std::optional<LanIPv4Address> ReceiveAddress(sockaddr_in const& source)
        {
            const auto number = ReadIPv4(source);
            return LanIPv4Address{
                static_cast<std::uint8_t>(number >> 24),
                static_cast<std::uint8_t>(number >> 16),
                static_cast<std::uint8_t>(number >> 8),
                static_cast<std::uint8_t>(number)
            };
        }

        bool IsPacket(std::span<std::byte const> packet, std::uint8_t kind) noexcept
        {
            if (packet.size() < PacketBytes || std::to_integer<std::uint8_t>(packet[KindOffset]) != kind) return false;
            for (std::size_t i = 0; i < Magic.size(); ++i)
                if (std::to_integer<std::uint8_t>(packet[i]) != static_cast<std::uint8_t>(Magic[i])) return false;
            return true;
        }

        std::optional<LanPeer> ParseReply(std::span<std::byte const> packet, LanIPv4Address const& address)
        {
            const auto length = std::to_integer<std::uint8_t>(packet[NameLengthOffset]);
            const auto port = static_cast<std::uint16_t>(
                (std::to_integer<std::uint8_t>(packet[PortOffset]) << 8) |
                std::to_integer<std::uint8_t>(packet[PortOffset + 1]));
            if (length == 0 || length > 64 || port == 0) return std::nullopt;

            LanPeer peer;
            constexpr wchar_t Hex[] = L"0123456789ABCDEF";
            peer.Fingerprint.reserve(64);
            for (std::size_t i = 0; i < 32; ++i)
            {
                const auto value = std::to_integer<std::uint8_t>(packet[FingerprintOffset + i]);
                peer.Fingerprint.push_back(Hex[value >> 4]);
                peer.Fingerprint.push_back(Hex[value & 0x0F]);
            }
            auto name = DecodeLanName(packet.subspan(NameOffset, length));
            if (!name) return std::nullopt;
            peer.Name = std::move(*name);
            peer.Address = FormatIPv4(address);
            peer.Port = port;
            peer.IsOnline = true;
            return peer;
        }

        bool WaitReadable(SOCKET socket, std::stop_token cancellation,
            std::chrono::steady_clock::time_point deadline)
        {
            while (!cancellation.stop_requested())
            {
                const auto now = std::chrono::steady_clock::now();
                if (now >= deadline) return false;
                const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
                const int timeout = static_cast<int>(std::min(remaining, PollInterval).count());
                WSAPOLLFD descriptor{socket, POLLRDNORM, 0};
                const int result = WSAPoll(&descriptor, 1, timeout);
                if (result > 0)
                    return (descriptor.revents & (POLLRDNORM | POLLERR)) != 0;
                if (result == SOCKET_ERROR && WSAGetLastError() != WSAEINTR) ThrowSocketError("WSAPoll");
            }
            return false;
        }
    }

    std::wstring SanitizeLanName(std::wstring_view name)
    {
        std::vector<std::uint32_t> codePoints;
        codePoints.reserve(name.size());
        for (std::size_t offset = 0; offset < name.size();)
        {
            const auto value = NextCodePoint(name, offset);
            if (value <= 0x1F || (value >= 0x7F && value <= 0x9F) || value == 0x2028 || value == 0x2029 ||
                IsFormatCharacter(value)) continue;
            codePoints.push_back(value);
        }
        while (!codePoints.empty() && IsWhitespace(codePoints.front())) codePoints.erase(codePoints.begin());
        while (!codePoints.empty() && IsWhitespace(codePoints.back())) codePoints.pop_back();

        std::wstring result;
        for (const auto value : codePoints)
        {
            if (value <= 0xFFFF) result.push_back(static_cast<wchar_t>(value));
            else
            {
                const auto adjusted = value - 0x10000;
                result.push_back(static_cast<wchar_t>(0xD800 + (adjusted >> 10)));
                result.push_back(static_cast<wchar_t>(0xDC00 + (adjusted & 0x3FF)));
            }
        }
        return result.empty() ? L"Osmium" : result;
    }

    std::optional<std::wstring> DecodeLanName(std::span<std::byte const> bytes)
    {
        if (bytes.empty() || bytes.size() > 64) return std::nullopt;
        const auto* input = reinterpret_cast<char const*>(bytes.data());
        const int inputLength = static_cast<int>(bytes.size());
        const int wideLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input, inputLength, nullptr, 0);
        if (wideLength <= 0) return std::nullopt;
        std::wstring decoded(static_cast<std::size_t>(wideLength), L'\0');
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input, inputLength, decoded.data(), wideLength) != wideLength)
            return std::nullopt;
        return SanitizeLanName(decoded);
    }

    std::vector<LanPeer> SearchLanPeers(std::stop_token cancellation)
    {
        if (cancellation.stop_requested()) ThrowLanCancellation();
        WinsockSession winsock;
        const auto networks = GetLanNetworkInterfaces();
        if (networks.empty()) return {};

        UniqueSocket socket(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        if (socket.get() == INVALID_SOCKET) ThrowSocketError("socket");
        const BOOL broadcastEnabled = TRUE;
        if (setsockopt(socket.get(), SOL_SOCKET, SO_BROADCAST,
            reinterpret_cast<char const*>(&broadcastEnabled), sizeof(broadcastEnabled)) == SOCKET_ERROR)
            ThrowSocketError("setsockopt(SO_BROADCAST)");

        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_ANY);
        local.sin_port = 0;
        if (bind(socket.get(), reinterpret_cast<sockaddr const*>(&local), sizeof(local)) == SOCKET_ERROR)
            ThrowSocketError("bind");

        std::array<std::byte, PacketBytes> request{};
        for (std::size_t i = 0; i < Magic.size(); ++i) request[i] = static_cast<std::byte>(Magic[i]);
        request[KindOffset] = static_cast<std::byte>(Query);
        if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(request.data() + NonceOffset), NonceBytes,
            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) throw std::system_error(ERROR_GEN_FAILURE, std::system_category(), "BCryptGenRandom");

        std::set<std::uint32_t> sentBroadcasts;
        for (auto const& network : networks)
        {
            if (!network.Broadcast) continue;
            const auto broadcast = LanIPv4Number(*network.Broadcast);
            if (!sentBroadcasts.insert(broadcast).second) continue;
            sockaddr_in target{};
            target.sin_family = AF_INET;
            target.sin_addr.s_addr = htonl(broadcast);
            target.sin_port = htons(Port);
            if (sendto(socket.get(), reinterpret_cast<char const*>(request.data()),
                static_cast<int>(request.size()), 0, reinterpret_cast<sockaddr const*>(&target), sizeof(target)) == SOCKET_ERROR &&
                cancellation.stop_requested()) ThrowLanCancellation();
        }

        std::vector<LanPeer> peers;
        peers.reserve(MaxResults);
        std::set<std::wstring, std::less<>> fingerprints;
        std::array<std::byte, PacketBytes + 1> buffer{};
        const auto deadline = std::chrono::steady_clock::now() + ScanTimeout;
        for (std::size_t packets = 0; packets < MaxPacketsPerSearch && peers.size() < MaxResults &&
            !cancellation.stop_requested(); ++packets)
        {
            if (!WaitReadable(socket.get(), cancellation, deadline))
            {
                if (cancellation.stop_requested()) ThrowLanCancellation();
                break;
            }
            sockaddr_in source{};
            int sourceLength = sizeof(source);
            const int received = recvfrom(socket.get(), reinterpret_cast<char*>(buffer.data()),
                static_cast<int>(buffer.size()), 0, reinterpret_cast<sockaddr*>(&source), &sourceLength);
            if (received == SOCKET_ERROR)
            {
                const int error = WSAGetLastError();
                if (error == WSAEMSGSIZE || error == WSAECONNRESET) continue;
                if (cancellation.stop_requested()) ThrowLanCancellation();
                throw std::system_error(error, std::system_category(), "recvfrom(LAN discovery)");
            }
            if (received != static_cast<int>(PacketBytes) || source.sin_port != htons(Port)) continue;
            const auto address = ReceiveAddress(source);
            if (!address || std::ranges::any_of(networks, [&](auto const& item) { return item.Address == *address; }) ||
                !std::ranges::any_of(networks, [&](auto const& item) { return item.Reaches(*address); }) ||
                !IsPacket(std::span<std::byte const>(buffer.data(), PacketBytes), Reply) ||
                !std::ranges::equal(std::span<std::byte const>(buffer.data() + NonceOffset, NonceBytes),
                    std::span<std::byte const>(request.data() + NonceOffset, NonceBytes))) continue;
            if (auto peer = ParseReply(std::span<std::byte const>(buffer.data(), PacketBytes), *address);
                peer && fingerprints.insert(peer->Fingerprint).second)
                peers.push_back(std::move(*peer));
        }
        if (cancellation.stop_requested()) ThrowLanCancellation();
        return peers;
    }

}
