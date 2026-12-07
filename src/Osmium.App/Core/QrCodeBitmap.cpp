module;
#include <robuffer.h>
module Osmium.Core.QrCodeBitmap;

import std;
import winrt.Microsoft.UI.Xaml.Media.Imaging;
import winrt.Windows.Storage.Streams;
import Osmium.Core.QrCodeEncoder;

namespace Osmium::Core
{
    winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap CreateQrCodeBitmap(
        std::wstring_view content, int targetPixels)
    {
        const auto encoded = QrCodeEncoder::EncodeUtf8(winrt::to_string(content));
        constexpr int quietZone = 4;
        const int totalModules = encoded.Size + quietZone * 2;
        const int scale = std::max(2, targetPixels / totalModules);
        const int width = totalModules * scale;
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * width * 4, 0xFF);
        for (int my = 0; my < encoded.Size; ++my)
            for (int mx = 0; mx < encoded.Size; ++mx)
            {
                if (!encoded.Dark(mx, my)) continue;
                const int y0 = (my + quietZone) * scale;
                const int x0 = (mx + quietZone) * scale;
                for (int dy = 0; dy < scale; ++dy)
                    for (int dx = 0; dx < scale; ++dx)
                    {
                        const auto offset = (static_cast<std::size_t>(y0 + dy) * width + x0 + dx) * 4;
                        pixels[offset] = pixels[offset + 1] = pixels[offset + 2] = 0x11;
                        pixels[offset + 3] = 0xFF;
                    }
            }
        winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap bitmap(width, width);
        auto buffer = bitmap.PixelBuffer();
        auto access = reinterpret_cast<IBufferByteAccess*>(winrt::get_abi(buffer));
        BYTE* destination{};
        winrt::check_hresult(access->Buffer(&destination));
        std::memcpy(destination, pixels.data(), pixels.size());
        bitmap.Invalidate();
        return bitmap;
    }
}
