module;

#include <windows.h>
#include <wincrypt.h>

module Osmium.UI.Xaml.Services.QuickLaunchIconService;

import std;
import winrt_base;
import winrt.Windows.Graphics.Imaging;
import winrt.Windows.Foundation;
import winrt.Windows.Storage.Streams;

namespace Osmium::UI::Xaml::Services
{
    winrt::Windows::Foundation::IAsyncOperation<winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage>
        DecodeQuickLaunchIcon(std::wstring dataUri, bool grayscale)
    {
        const auto comma = dataUri.find(L',');
        if (comma == std::wstring::npos || dataUri.substr(0, comma).find(L";base64") == std::wstring::npos)
            winrt::throw_hresult(E_INVALIDARG);

        const auto encoded = std::wstring_view(dataUri).substr(comma + 1);
        if (encoded.empty() || encoded.size() > std::numeric_limits<DWORD>::max())
            winrt::throw_hresult(E_INVALIDARG);

        // CryptStringToBinary validates the API payload and reports its exact decoded byte count.
        // 先校验 data URI 的 Base64 负载，再按 Win32 返回的长度分配，避免猜测缓冲区大小。
        DWORD decodedLength{};
        if (!CryptStringToBinaryW(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64,
                                  nullptr, &decodedLength, nullptr, nullptr))
            winrt::throw_last_error();

        std::vector<std::uint8_t> decoded(decodedLength);
        if (!CryptStringToBinaryW(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64,
                                  decoded.data(), &decodedLength, nullptr, nullptr))
            winrt::throw_last_error();
        decoded.resize(decodedLength);

        winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
        winrt::Windows::Storage::Streams::DataWriter writer(stream.GetOutputStreamAt(0));
        writer.WriteBytes(decoded);
        co_await writer.StoreAsync();
        writer.DetachStream();
        co_await stream.FlushAsync();
        stream.Seek(0);

        if (grayscale)
        {
            auto decoder = co_await winrt::Windows::Graphics::Imaging::BitmapDecoder::CreateAsync(stream);
            auto pixelData = co_await decoder.GetPixelDataAsync(
                winrt::Windows::Graphics::Imaging::BitmapPixelFormat::Bgra8,
                winrt::Windows::Graphics::Imaging::BitmapAlphaMode::Straight,
                winrt::Windows::Graphics::Imaging::BitmapTransform{},
                winrt::Windows::Graphics::Imaging::ExifOrientationMode::IgnoreExifOrientation,
                winrt::Windows::Graphics::Imaging::ColorManagementMode::DoNotColorManage);
            auto pixels = pixelData.DetachPixelData();

            // Preserve alpha while replacing RGB with Rec. 709 luminance, matching the legacy gray icon cache.
            // 灰度亮度（grayscale luminance）按 Rec. 709 加权，保留透明度，避免图标轮廓出现底色。
            for (std::size_t offset = 0; offset + 3 < pixels.size(); offset += 4)
            {
                const auto blue = pixels[offset];
                const auto green = pixels[offset + 1];
                const auto red = pixels[offset + 2];
                const auto luminance = static_cast<std::uint8_t>(std::clamp(
                    static_cast<int>(std::lround(0.2126 * red + 0.7152 * green + 0.0722 * blue)), 0, 255));
                pixels[offset] = luminance;
                pixels[offset + 1] = luminance;
                pixels[offset + 2] = luminance;
            }

            winrt::Windows::Storage::Streams::InMemoryRandomAccessStream grayscaleStream;
            auto encoder = co_await winrt::Windows::Graphics::Imaging::BitmapEncoder::CreateAsync(
                winrt::Windows::Graphics::Imaging::BitmapEncoder::PngEncoderId(), grayscaleStream);
            encoder.SetPixelData(winrt::Windows::Graphics::Imaging::BitmapPixelFormat::Bgra8,
                                 winrt::Windows::Graphics::Imaging::BitmapAlphaMode::Straight, decoder.PixelWidth(), decoder.PixelHeight(),
                                 96.0, 96.0, pixels);
            co_await encoder.FlushAsync();
            grayscaleStream.Seek(0);

            winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage image;
            co_await image.SetSourceAsync(grayscaleStream);
            co_return image;
        }

        winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage image;
        co_await image.SetSourceAsync(stream);
        co_return image;
    }
}
