export module Osmium.Core.LanDiscovery;

import std;

namespace Osmium::Core
{
    std::wstring SanitizeLanName(std::wstring_view name);
    std::optional<std::wstring> DecodeLanName(std::span<std::byte const> bytes);
}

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
}
