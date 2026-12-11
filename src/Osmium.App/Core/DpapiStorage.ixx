export module Osmium.Core.DpapiStorage;

import std;
import winrt_base;

export namespace Osmium::Core
{
    class DpapiStorage final
    {
    public:
        static std::optional<std::vector<std::byte>> Protect(
            std::span<std::byte const> plain, std::span<std::byte const> entropy,
            std::wstring_view description = {}, bool localMachineScope = false);
        static std::optional<std::vector<std::byte>> Unprotect(
            std::span<std::byte const> cipher, std::span<std::byte const> entropy);
        static void WriteBytesAtomic(std::filesystem::path const& target, std::span<std::byte const> bytes);
        static void SecureDeleteFile(std::filesystem::path const& path) noexcept;
    };
}
