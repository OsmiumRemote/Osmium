module;
#include <windows.h>
#include <shlobj.h>
module Osmium.Core.WindowsWallpaper;

import std;
import winrt.Windows.Foundation;
import winrt.Windows.Graphics.Imaging;
import winrt.Windows.Storage.Streams;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::uintmax_t MaxSourceFileBytes = 64ull * 1024 * 1024;
        std::mutex cacheMutex;
        std::filesystem::path cachePath;
        std::filesystem::file_time_type cacheWriteTime{};
        std::uintmax_t cacheFileLength{};
        std::vector<std::uint8_t> cacheJpeg;

        std::vector<std::uint8_t> ReadFile(std::filesystem::path const& path)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) return {};
            std::vector<std::uint8_t> bytes;
            for (char value; input.get(value);) bytes.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
            return bytes;
        }

        std::optional<std::filesystem::path> TranscodedWallpaperPath() noexcept
        {
            PWSTR appData{};
            if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, nullptr, &appData))) return std::nullopt;
            std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> holder(appData, CoTaskMemFree);
            return std::filesystem::path(appData) / L"Microsoft\Windows\Themes\TranscodedWallpaper";
        }
    }

    std::optional<std::filesystem::path> WindowsWallpaper::ResolveCurrentDesktopWallpaperPath() noexcept
    {
        try
        {
            std::array<wchar_t, 1024> buffer{};
            if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(buffer.size()), buffer.data(), 0))
            {
                std::filesystem::path path(buffer.data());
                if (!path.empty() && std::filesystem::is_regular_file(path)) return path;
            }
            if (auto transcoded = TranscodedWallpaperPath(); transcoded && std::filesystem::is_regular_file(*transcoded)) return transcoded;
            HKEY key{};
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\Desktop", 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
            {
                std::array<wchar_t, 32768> value{};
                DWORD type{}, bytes = static_cast<DWORD>(value.size() * sizeof(wchar_t));
                const auto status = RegQueryValueExW(key, L"WallPaper", nullptr, &type, reinterpret_cast<BYTE*>(value.data()), &bytes);
                RegCloseKey(key);
                if (status == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ))
                {
                    std::filesystem::path path(value.data());
                    if (std::filesystem::is_regular_file(path)) return path;
                }
            }
        }
        catch (...) { }
        return std::nullopt;
    }

    std::vector<std::uint8_t> WindowsWallpaper::TryGetCompressedWallpaperJpeg(int maxWidth, int maxHeight, std::size_t maxBytes) noexcept
    {
        try
        {
            const auto path = ResolveCurrentDesktopWallpaperPath();
            if (!path) return {};
            const auto size = std::filesystem::file_size(*path);
            if (size == 0 || size > MaxSourceFileBytes) return {};
            const auto timestamp = std::filesystem::last_write_time(*path);
            {
                std::scoped_lock lock(cacheMutex);
                if (cachePath == *path && cacheWriteTime == timestamp && cacheFileLength == size && cacheJpeg.size() <= maxBytes) return cacheJpeg;
            }
            auto source = ReadFile(*path);
            auto result = EncodeScaledJpeg(source, maxWidth, maxHeight, 0.82f);
            if (result.size() > maxBytes) result = EncodeScaledJpeg(source, std::min(maxWidth, 720), std::min(maxHeight, 405), 0.68f);
            if (result.empty() || result.size() > maxBytes) return {};
            {
                std::scoped_lock lock(cacheMutex);
                cachePath = *path; cacheWriteTime = timestamp; cacheFileLength = size; cacheJpeg = result;
            }
            return result;
        }
        catch (...) { return {}; }
    }

    std::vector<std::uint8_t> WindowsWallpaper::ReadPrivacyWallpaper(std::filesystem::path const& sourcePath) noexcept
    {
        try
        {
            const auto size = std::filesystem::file_size(sourcePath);
            if (!size || size > MaxSourceFileBytes) return {};
            return EncodeScaledJpeg(ReadFile(sourcePath), 4096, 4096, 0.92f);
        }
        catch (...) { return {}; }
    }

    std::vector<std::uint8_t> WindowsWallpaper::EncodeScaledJpeg(
        std::span<std::uint8_t const> sourceBytes, int maxWidth, int maxHeight, float quality)
    {
        using namespace winrt::Windows::Graphics::Imaging;
        using namespace winrt::Windows::Storage::Streams;
        if (sourceBytes.empty() || maxWidth <= 0 || maxHeight <= 0) return {};
        auto input = InMemoryRandomAccessStream();
        auto inputWriter = DataWriter(input.GetOutputStreamAt(0));
        inputWriter.WriteBytes(winrt::array_view<std::uint8_t const>(sourceBytes.data(), sourceBytes.size()));
        inputWriter.StoreAsync().get();
        inputWriter.DetachStream();
        input.FlushAsync().get();
        input.Seek(0);
        auto decoder = BitmapDecoder::CreateAsync(input).get();
        const auto rawWidth = decoder.PixelWidth();
        const auto rawHeight = decoder.PixelHeight();
        const auto orientedWidth = decoder.OrientedPixelWidth();
        const auto orientedHeight = decoder.OrientedPixelHeight();
        if (!rawWidth || !rawHeight || !orientedWidth || !orientedHeight) return {};
        const bool swapped = orientedWidth != rawWidth && orientedWidth == rawHeight;
        const double scale = std::min(1.0, std::min(static_cast<double>(maxWidth) / orientedWidth, static_cast<double>(maxHeight) / orientedHeight));
        const auto outWidth = std::max(1u, static_cast<std::uint32_t>(std::round(orientedWidth * scale)));
        const auto outHeight = std::max(1u, static_cast<std::uint32_t>(std::round(orientedHeight * scale)));
        BitmapTransform transform;
        transform.ScaledWidth(swapped ? outHeight : outWidth);
        transform.ScaledHeight(swapped ? outWidth : outHeight);
        transform.InterpolationMode(BitmapInterpolationMode::Fant);
        auto data = decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied, transform,
            ExifOrientationMode::RespectExifOrientation, ColorManagementMode::DoNotColorManage).get().DetachPixelData();
        if (data.size() < static_cast<std::size_t>(outWidth) * outHeight * 4) return {};
        auto output = InMemoryRandomAccessStream();
        BitmapPropertySet properties;
        properties.Insert(L"ImageQuality", BitmapTypedValue(winrt::box_value(quality), winrt::Windows::Foundation::PropertyType::Single));
        auto encoder = BitmapEncoder::CreateAsync(BitmapEncoder::JpegEncoderId(), output, properties).get();
        encoder.SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied, outWidth, outHeight, 96, 96, data);
        encoder.FlushAsync().get();
        output.Seek(0);
        DataReader reader(output.GetInputStreamAt(0));
        const auto length = static_cast<std::uint32_t>(output.Size());
        if (!length) return {};
        reader.LoadAsync(length).get();
        std::vector<std::uint8_t> result(length);
        reader.ReadBytes(result);
        return result;
    }
}
