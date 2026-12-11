export module Osmium.Core.QrCodeBitmap;

import std;
import winrt.Microsoft.UI.Xaml.Media.Imaging;

export namespace Osmium::Core
{
    winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap CreateQrCodeBitmap(
        std::wstring_view content, int targetPixels);
}
