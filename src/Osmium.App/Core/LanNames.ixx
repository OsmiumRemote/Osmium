export module Osmium.Core.LanNames;

import std;

export namespace Osmium::Core
{
    inline constexpr std::size_t MaxLanNameBytes = 64;

    std::wstring SanitizeLanName(std::wstring_view name);
    std::vector<std::byte> EncodeLanName(std::wstring_view name);
    std::optional<std::wstring> DecodeLanName(std::span<std::byte const> bytes);
}
