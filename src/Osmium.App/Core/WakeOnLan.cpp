module;

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

module Osmium.Core.WakeOnLan;
import std;

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace Osmium::Core
{
    namespace
    {
        bool ParseIpv4(std::wstring_view text, IN_ADDR& address) noexcept
        {
            if (text.empty()) return false;
            const std::wstring value(text);
            return InetPtonW(AF_INET, value.c_str(), &address) == 1;
        }

        bool IsAllowedBroadcast(IN_ADDR address) noexcept
        {
            const auto value = ntohl(address.S_un.S_addr);
            const auto first = static_cast<unsigned char>(value >> 24);
            const auto second = static_cast<unsigned char>(value >> 16);
            return value == 0xffffffff || first == 10 ||
                (first == 172 && second >= 16 && second <= 31) ||
                (first == 192 && second == 168) ||
                (first == 100 && second >= 64 && second <= 127);
        }

        void Append(std::vector<IN_ADDR>& addresses, IN_ADDR value)
        {
            if (std::none_of(addresses.begin(), addresses.end(), [&](IN_ADDR existing)
                { return existing.S_un.S_addr == value.S_un.S_addr; })) addresses.push_back(value);
        }

        SOCKET CreateBroadcastSocket(sockaddr_in const& local)
        {
            SOCKET socketHandle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (socketHandle == INVALID_SOCKET) return INVALID_SOCKET;
            BOOL enabled = TRUE;
            if (setsockopt(socketHandle, SOL_SOCKET, SO_BROADCAST,
                reinterpret_cast<char const*>(&enabled), sizeof(enabled)) == SOCKET_ERROR)
            {
                closesocket(socketHandle);
                return INVALID_SOCKET;
            }
            if (local.sin_addr.S_un.S_addr != INADDR_ANY && bind(socketHandle,
                reinterpret_cast<sockaddr const*>(&local), sizeof(local)) == SOCKET_ERROR)
            {
                closesocket(socketHandle);
                return INVALID_SOCKET;
            }
            return socketHandle;
        }
    }

    bool TryParseMacAddress(std::wstring_view text, std::uint8_t (&mac)[6]) noexcept
    {
        std::array<unsigned char, 12> digits{};
        std::size_t count = 0;
        for (const wchar_t value : text)
        {
            if (value == L':' || value == L'-' || value == L'.' || value == L' ') continue;
            unsigned char digit{};
            if (value >= L'0' && value <= L'9') digit = static_cast<unsigned char>(value - L'0');
            else if (value >= L'a' && value <= L'f') digit = static_cast<unsigned char>(value - L'a' + 10);
            else if (value >= L'A' && value <= L'F') digit = static_cast<unsigned char>(value - L'A' + 10);
            else return false;
            if (count == digits.size()) return false;
            digits[count++] = digit;
        }
        if (count != digits.size()) return false;
        for (std::size_t i = 0; i < 6; ++i) mac[i] = static_cast<unsigned char>(digits[2 * i] << 4 | digits[2 * i + 1]);
        const bool allZero = std::all_of(std::begin(mac), std::end(mac), [](auto byte) { return byte == 0; });
        const bool allOnes = std::all_of(std::begin(mac), std::end(mac), [](auto byte) { return byte == 0xff; });
        return !allZero && !allOnes && (mac[0] & 1) == 0;
    }

    LocalPowerProfile CollectLocalPowerProfile(bool allowRemotePower)
    {
        LocalPowerProfile profile;
        profile.allowRemotePower = allowRemotePower;
        if (!allowRemotePower) return profile;
        ULONG size = 16 * 1024;
        std::vector<std::uint8_t> storage(size);
        auto adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
        ULONG status = GetAdaptersAddresses(AF_INET,
            GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
            nullptr, adapters, &size);
        if (status == ERROR_BUFFER_OVERFLOW)
        {
            storage.resize(size);
            adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
            status = GetAdaptersAddresses(AF_INET,
                GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                nullptr, adapters, &size);
        }
        if (status != NO_ERROR) return profile;
        std::vector<IN_ADDR> broadcasts;
        for (auto adapter = adapters; adapter; adapter = adapter->Next)
        {
            if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK ||
                adapter->PhysicalAddressLength != 6) continue;
            bool allZero = true;
            bool allOnes = true;
            for (ULONG index = 0; index < adapter->PhysicalAddressLength; ++index)
            {
                allZero = allZero && adapter->PhysicalAddress[index] == 0;
                allOnes = allOnes && adapter->PhysicalAddress[index] == 0xff;
            }
            if (allZero || allOnes || (adapter->PhysicalAddress[0] & 1)) continue;
            std::wstring mac;
            wchar_t byteText[3]{};
            for (ULONG index = 0; index < adapter->PhysicalAddressLength; ++index)
            {
                if (index) mac += L":";
                std::swprintf(byteText, std::size(byteText), L"%02X", static_cast<unsigned>(adapter->PhysicalAddress[index]));
                mac += byteText;
            }
            profile.macAddresses.push_back(std::move(mac));
            for (auto unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next)
            {
                if (!unicast->Address.lpSockaddr || unicast->Address.lpSockaddr->sa_family != AF_INET) continue;
                const auto local = reinterpret_cast<sockaddr_in const*>(unicast->Address.lpSockaddr);
                IN_ADDR broadcast{};
                if (unicast->OnLinkPrefixLength > 32) continue;
                const ULONG host = ntohl(local->sin_addr.S_un.S_addr);
                const ULONG hostMask = unicast->OnLinkPrefixLength == 0 ? 0 :
                    0xffffffffu >> unicast->OnLinkPrefixLength;
                broadcast.S_un.S_addr = htonl(host | hostMask);
                if (IsAllowedBroadcast(broadcast)) Append(broadcasts, broadcast);
            }
            if (profile.macAddresses.size() >= 6) break;
        }
        for (const auto address : broadcasts)
        {
            wchar_t text[INET_ADDRSTRLEN]{};
            if (InetNtopW(AF_INET, const_cast<IN_ADDR*>(&address), text, ARRAYSIZE(text)))
                profile.broadcastAddresses.emplace_back(text);
        }
        return profile;
    }

    WakeOnLanResult SendMagicPackets(std::wstring_view macAddress, std::wstring_view broadcastAddress)
    {
        std::uint8_t mac[6]{};
        if (!TryParseMacAddress(macAddress, mac)) return {};

        std::array<unsigned char, 102> packet{};
        std::fill_n(packet.begin(), 6, 0xff);
        for (std::size_t offset = 6; offset < packet.size(); offset += 6)
            std::copy(std::begin(mac), std::end(mac), packet.begin() + offset);

        std::vector<IN_ADDR> destinations;
        const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        ULONG required = 16 * 1024;
        std::vector<unsigned char> storage(required);
        auto adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
        ULONG result = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &required);
        if (result == ERROR_BUFFER_OVERFLOW)
        {
            storage.resize(required);
            adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
            result = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &required);
        }
        if (result == NO_ERROR)
        {
            for (auto adapter = adapters; adapter; adapter = adapter->Next)
            {
                if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
                for (auto unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next)
                {
                    if (!unicast->Address.lpSockaddr || unicast->Address.lpSockaddr->sa_family != AF_INET) continue;
                    auto const& local = *reinterpret_cast<sockaddr_in const*>(unicast->Address.lpSockaddr);
                    IN_ADDR broadcast{};
                    if (unicast->OnLinkPrefixLength <= 32)
                    {
                        const ULONG host = ntohl(local.sin_addr.S_un.S_addr);
                        const ULONG hostMask = unicast->OnLinkPrefixLength == 0 ? 0 :
                            0xffffffffu >> unicast->OnLinkPrefixLength;
                        broadcast.S_un.S_addr = htonl(host | hostMask);
                    }
                    else broadcast.S_un.S_addr = INADDR_BROADCAST;
                    if (IsAllowedBroadcast(broadcast)) Append(destinations, broadcast);
                }
            }
        }
        IN_ADDR globalBroadcast{};
        globalBroadcast.S_un.S_addr = INADDR_BROADCAST;
        Append(destinations, globalBroadcast);
        IN_ADDR supplied{};
        if (ParseIpv4(broadcastAddress, supplied) && IsAllowedBroadcast(supplied)) Append(destinations, supplied);
        if (destinations.empty()) return {0, 1};

        int packetsSent = 0;
        constexpr std::array<unsigned short, 2> ports{9, 7};
        for (IN_ADDR destination : destinations)
        {
            sockaddr_in target{};
            target.sin_family = AF_INET;
            target.sin_addr = destination;
            SOCKET sender = CreateBroadcastSocket({AF_INET, 0, {INADDR_ANY}});
            if (sender == INVALID_SOCKET) continue;
            for (int burst = 0; burst < 3; ++burst)
            {
                for (unsigned short port : ports)
                {
                    target.sin_port = htons(port);
                    if (sendto(sender, reinterpret_cast<char const*>(packet.data()), static_cast<int>(packet.size()), 0,
                        reinterpret_cast<sockaddr const*>(&target), sizeof(target)) == static_cast<int>(packet.size())) ++packetsSent;
                }
            }
            closesocket(sender);
        }
        return {packetsSent, 1};
    }
}
