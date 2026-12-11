export module Osmium.UI.Xaml.Services.QuickLaunchIconService;

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml.Media.Imaging;

export namespace Osmium::UI::Xaml::Services
{
    // Decodes an API data URI on the calling apartment and returns a WinUI image source.
    // The caller should invoke this from the UI apartment because BitmapImage is a XAML object.
    // 在 UI Apartment（单元）调用：BitmapImage 属于 XAML 对象，需遵守 UI 线程亲和性。
    winrt::Windows::Foundation::IAsyncOperation<winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage>
        DecodeQuickLaunchIcon(std::wstring dataUri, bool grayscale);
}
