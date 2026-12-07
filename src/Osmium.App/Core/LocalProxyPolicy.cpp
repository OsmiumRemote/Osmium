module;
#include <winsock2.h>
#include <ws2tcpip.h>
module Osmium.Core.LocalProxyPolicy;

import std;
import winrt.Windows.Foundation;

namespace Osmium::Core
{
    namespace { std::atomic_bool bypassProxy{ true }; }

    void LocalProxyPolicy::Bypass(bool enabled) noexcept { bypassProxy.store(enabled, std::memory_order_relaxed); }
    bool LocalProxyPolicy::Bypass() noexcept { return bypassProxy.load(std::memory_order_relaxed); }

    bool LocalProxyPolicy::IsBypassed(winrt::Windows::Foundation::Uri const& destination) noexcept
    {
        if (Bypass()) return true;
        auto host = destination.HostName();
        std::wstring value(host);
        std::transform(value.begin(), value.end(), value.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        if (value == L"localhost" || value == L"::1" || value.ends_with(L".local")) return true;
        IN_ADDR ipv4{};
        if (InetPtonW(AF_INET, value.c_str(), &ipv4) == 1)
        {
            const auto octet = reinterpret_cast<std::uint8_t*>(&ipv4.S_un.S_addr);
            return octet[0] == 10 || octet[0] == 127 || (octet[0] == 172 && octet[1] >= 16 && octet[1] <= 31) ||
                (octet[0] == 192 && octet[1] == 168) || (octet[0] == 169 && octet[1] == 254);
        }
        return false;
    }

    winrt::Windows::Foundation::Uri LocalProxyPolicy::GetProxy(winrt::Windows::Foundation::Uri const& destination)
    {
        return destination;
    }
}
