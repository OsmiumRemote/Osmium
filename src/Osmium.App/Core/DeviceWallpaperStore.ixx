export module Osmium.Core.DeviceWallpaperStore;

import std;
import Osmium.Core.LoggingService;

export namespace Osmium::Core
{
    class DeviceWallpaperStore final
    {
    public:
        static constexpr std::size_t MaxWallpaperBytes = 4 * 1024 * 1024;

        explicit DeviceWallpaperStore(std::filesystem::path const& dataDirectory, LoggingService* logging = nullptr);
        std::filesystem::path DirectoryPath() const;
        std::filesystem::path GetWallpaperPath(std::wstring_view deviceId);
        std::filesystem::path SaveWallpaper(std::wstring_view deviceId, std::span<std::uint8_t const> imageBytes);
        void RemoveWallpaper(std::wstring_view deviceId);

    private:
        void EnsureLoaded();
        bool DeleteOtherDeviceFilesLocked(std::wstring const& deviceId, std::filesystem::path const& keepPath);
        static std::wstring NormalizeKey(std::wstring_view deviceId);
        static std::wstring ExtractDeviceKey(std::wstring_view fileName);
        static std::wstring DetectImageExtension(std::span<std::uint8_t const> imageBytes);

        std::filesystem::path directory_;
        LoggingService* logging_{};
        std::mutex mutex_;
        std::map<std::wstring, std::filesystem::path, std::less<>> paths_;
        bool loaded_{};
    };
}
