export module Osmium.Update.ReleaseIndex;

import std;
import Osmium.Update.Models;

export namespace Osmium::Update
{
    constexpr std::size_t IndexLimit = 3 * 1024 * 1024;
    constexpr int BlockMinimum = 64 * 1024;
    constexpr int BlockMaximum = 1024 * 1024;
    constexpr int BlockMask = 0x3ffff;
    constexpr std::wstring_view InventoryName = L"osmium-update-files.json";

    std::wstring Digest(std::span<std::byte const> data);
    std::optional<std::wstring> LoadEmbeddedUpdatePublicKey() noexcept;
    WindowsRelease VerifyEnvelope(UpdateEnvelope const& envelope, std::wstring_view architecture, bool checkExpiry = true);
    bool IsHash(std::wstring_view value) noexcept;
    bool IsValidHttpsUrls(std::span<std::wstring const> urls) noexcept;
    bool IsValidDownload(UpdateDownload const& download, std::int64_t limit) noexcept;
    std::vector<std::byte> DecodeBase64Url(std::wstring_view encoded);
    WindowsRelease VerifyEnvelope(UpdateEnvelope const& envelope, std::wstring_view publicKeyPem,
        std::wstring_view architecture, bool checkExpiry = true);
    UpdateIndex DecodeIndex(std::span<std::uint8_t const> data, WindowsRelease const& release);
    void WriteAtomicFile(std::filesystem::path const& path, std::span<std::byte const> data);
}
