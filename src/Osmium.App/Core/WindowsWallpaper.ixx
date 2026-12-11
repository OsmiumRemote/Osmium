export module Osmium.Core.WindowsWallpaper;

import std;
import winrt.Windows.Graphics.Imaging;
import winrt.Windows.Storage.Streams;

export namespace Osmium::Core
{
    class WindowsWallpaper final
    {
    public:
        static constexpr std::wstring_view PrivacyWallpaperFileName = L"privacy-wallpaper.jpg";
        static std::optional<std::filesystem::path> ResolveCurrentDesktopWallpaperPath() noexcept;
        static std::optional<std::filesystem::path> ResolveDefaultWindowsWallpaperPath(bool dark, bool preferSecondary) noexcept;
        static std::vector<std::uint8_t> ReadHeroWallpaperPng(std::filesystem::path const& sourcePath, bool grayscale, bool blur, int decodeWidth = 1280) noexcept;
        static std::vector<std::uint8_t> TryGetCompressedWallpaperJpeg(
            int maxWidth = 960, int maxHeight = 540, std::size_t maxBytes = 384 * 1024) noexcept;
        static std::vector<std::uint8_t> ReadPrivacyWallpaper(std::filesystem::path const& sourcePath) noexcept;

    private:
        static std::vector<std::uint8_t> EncodeScaledJpeg(
            std::span<std::uint8_t const> sourceBytes, int maxWidth, int maxHeight, float quality);
    };
}
