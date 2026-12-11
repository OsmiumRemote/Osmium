export module Osmium.Core.LanDiscovery;

import std;

export namespace Osmium::Core
{
    struct LanPeer final
    {
        std::wstring Fingerprint;
        std::wstring Name;
        std::wstring Address;
        std::uint16_t Port{};
        bool IsPaired{};
        bool IsOnline{};
    };

    std::vector<LanPeer> SearchLanPeers(std::stop_token cancellation = {});
    void RunLanDiscoveryResponder(std::uintptr_t socketHandle, std::uint16_t tcpPort,
        std::wstring fingerprint, std::wstring localName, std::stop_token cancellation);
}
