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
            const auto size = std::filesystem::file_size(path);
            if (!size || size > MaxSourceFileBytes) return {};
            std::ifstream input(path, std::ios::binary);
            if (!input) return {};
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
            if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return {};
            return bytes;
        }

        void BlurBgra(std::span<std::uint8_t> pixels, int width, int height)
        {
            if (width <= 1 || height <= 1) return;
            constexpr int radius = 14;
            constexpr int diameter = 2 * radius + 1;
            std::vector<std::uint8_t> temp(pixels.size());
            const auto index = [width](int x, int y) { return (static_cast<std::size_t>(y) * width + x) * 4; };
            for (int pass = 0; pass < 3; ++pass)
            {
                for (int y = 0; y < height; ++y)
                {
                    std::array<int, 4> sums{};
                    for (int k = -radius; k <= radius; ++k)
                    {
                        const auto sample = index(std::clamp(k, 0, width - 1), y);
                        for (int channel = 0; channel < 4; ++channel) sums[channel] += pixels[sample + channel];
                    }
                    for (int x = 0; x < width; ++x)
                    {
                        const auto output = index(x, y);
                        const auto added = index(std::min(x + radius + 1, width - 1), y);
                        const auto removed = index(std::max(x - radius, 0), y);
                        for (int channel = 0; channel < 4; ++channel)
                        {
                            temp[output + channel] = static_cast<std::uint8_t>(sums[channel] / diameter);
                            sums[channel] += pixels[added + channel] - pixels[removed + channel];
                        }
                    }
                }
                for (int x = 0; x < width; ++x)
                {
                    std::array<int, 4> sums{};
                    for (int k = -radius; k <= radius; ++k)
                    {
                        const auto sample = index(x, std::clamp(k, 0, height - 1));
                        for (int channel = 0; channel < 4; ++channel) sums[channel] += temp[sample + channel];
                    }
                    for (int y = 0; y < height; ++y)
                    {
                        const auto output = index(x, y);
                        const auto added = index(x, std::min(y + radius + 1, height - 1));
                        const auto removed = index(x, std::max(y - radius, 0));
                        for (int channel = 0; channel < 4; ++channel)
                        {
                            pixels[output + channel] = static_cast<std::uint8_t>(sums[channel] / diameter);
                            sums[channel] += temp[added + channel] - temp[removed + channel];
                        }
                    }
                }
            }
        }

        std::optional<std::filesystem::path> TranscodedWallpaperPath() noexcept
        {
            PWSTR appData{};
            if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, nullptr, &appData))) return std::nullopt;
            std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> holder(appData, CoTaskMemFree);
            return std::filesystem::path(appData) / L"Microsoft/Windows/Themes/TranscodedWallpaper";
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
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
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

    std::optional<std::filesystem::path> WindowsWallpaper::ResolveDefaultWindowsWallpaperPath(bool dark, bool preferSecondary) noexcept
    {
        try
        {
            std::array<wchar_t, 32768> directory{};
            const auto length = GetWindowsDirectoryW(directory.data(), static_cast<UINT>(directory.size()));
            if (!length || length >= directory.size()) return std::nullopt;
            const std::filesystem::path root(std::wstring_view(directory.data(), length));
            const std::array<std::wstring_view, 5> lightSecondary{L"Web/Wallpaper/ThemeA/img20.jpg", L"Web/Wallpaper/ThemeB/img24.jpg",
                L"Web/Screen/img100.jpg", L"Web/Wallpaper/Windows/img0.jpg", L"Web/4K/Wallpaper/Windows/img0_1920x1200.jpg"};
            const std::array<std::wstring_view, 5> lightPrimary{L"Web/Wallpaper/Windows/img0.jpg", L"Web/4K/Wallpaper/Windows/img0_1920x1200.jpg",
                L"Web/Wallpaper/ThemeA/img20.jpg", L"Web/Screen/img100.jpg", L"Web/Wallpaper/ThemeB/img24.jpg"};
            const std::array<std::wstring_view, 5> darkSecondary{L"Web/Wallpaper/ThemeD/img32.jpg", L"Web/Wallpaper/Windows/img19.jpg",
                L"Web/4K/Wallpaper/Windows/img19_1920x1200.jpg", L"Web/Wallpaper/Windows/img0.jpg", L"Web/Screen/img100.jpg"};
            const std::array<std::wstring_view, 5> darkPrimary{L"Web/Wallpaper/Windows/img19.jpg", L"Web/4K/Wallpaper/Windows/img19_1920x1200.jpg",
                L"Web/Wallpaper/Windows/img0.jpg", L"Web/Screen/img100.jpg", L"Web/Wallpaper/ThemeD/img32.jpg"};
            const auto& candidates = dark ? (preferSecondary ? darkSecondary : darkPrimary) : (preferSecondary ? lightSecondary : lightPrimary);
            for (auto const candidate : candidates)
            {
                const auto path = root / candidate;
                std::error_code error;
                if (std::filesystem::is_regular_file(path, error)) return path;
            }
            std::error_code error;
            for (std::filesystem::recursive_directory_iterator it(root / L"Web/Wallpaper", std::filesystem::directory_options::skip_permission_denied, error), end;
                 !error && it != end; it.increment(error))
            {
                if (it->path().extension() == L".jpg" && it->is_regular_file(error)) return it->path();
            }
        }
        catch (...) {}
        return std::nullopt;
    }

    std::vector<std::uint8_t> WindowsWallpaper::ReadHeroWallpaperPng(std::filesystem::path const& sourcePath, bool grayscale, bool blur, int decodeWidth) noexcept
    {
        using namespace winrt::Windows::Graphics::Imaging;
        using namespace winrt::Windows::Storage::Streams;
        try
        {
            const auto source = ReadFile(sourcePath);
            if (source.empty()) return {};
            InMemoryRandomAccessStream input;
            DataWriter writer(input.GetOutputStreamAt(0));
            writer.WriteBytes(source);
            writer.StoreAsync().get();
            writer.DetachStream();
            input.FlushAsync().get();
            input.Seek(0);
            const auto decoder = BitmapDecoder::CreateAsync(input).get();
            const auto width = decoder.OrientedPixelWidth(), height = decoder.OrientedPixelHeight();
            if (!width || !height) return {};
            const auto limit = std::clamp(decodeWidth, 64, blur ? 640 : 1280);
            const double scale = std::min(1.0, static_cast<double>(limit) / std::max(width, height));
            const auto outWidth = std::max(1u, static_cast<std::uint32_t>(std::round(width * scale)));
            const auto outHeight = std::max(1u, static_cast<std::uint32_t>(std::round(height * scale)));
            const bool swapped = decoder.PixelWidth() != width && decoder.PixelWidth() == height;
            BitmapTransform transform;
            transform.ScaledWidth(swapped ? outHeight : outWidth);
            transform.ScaledHeight(swapped ? outWidth : outHeight);
            transform.InterpolationMode(BitmapInterpolationMode::Linear);
            auto pixelData = decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied, transform,
                ExifOrientationMode::RespectExifOrientation, ColorManagementMode::DoNotColorManage).get().DetachPixelData();
            const std::span pixels(pixelData.data(), pixelData.size());
            const auto count = static_cast<std::size_t>(outWidth) * outHeight;
            if (pixels.size() != count * 4) return {};
            if (grayscale)
            {
                for (std::size_t i = 0; i < count * 4; i += 4)
                {
                    const auto luminance = static_cast<std::uint8_t>(0.114 * pixels[i] + 0.587 * pixels[i + 1] + 0.299 * pixels[i + 2]);
                    pixels[i] = pixels[i + 1] = pixels[i + 2] = luminance;
                }
            }
            if (blur) BlurBgra(pixels, static_cast<int>(outWidth), static_cast<int>(outHeight));
            InMemoryRandomAccessStream output;
            auto encoder = BitmapEncoder::CreateAsync(BitmapEncoder::PngEncoderId(), output).get();
            encoder.SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied, outWidth, outHeight, 96, 96, pixelData);
            encoder.FlushAsync().get();
            if (!output.Size() || output.Size() > MaxSourceFileBytes) return {};
            output.Seek(0);
            DataReader reader(output.GetInputStreamAt(0));
            const auto length = static_cast<std::uint32_t>(output.Size());
            reader.LoadAsync(length).get();
            std::vector<std::uint8_t> result(length);
            reader.ReadBytes(result);
            return result;
        }
        catch (...) { return {}; }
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
        inputWriter.WriteBytes(winrt::array_view<std::uint8_t const>(sourceBytes.data(), sourceBytes.data() + sourceBytes.size()));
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
