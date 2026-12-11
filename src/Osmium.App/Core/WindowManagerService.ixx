export module Osmium.Core.WindowManagerService;

import std;
import winrt.Microsoft.UI.Windowing;
import winrt.Microsoft.UI.Xaml;

export namespace Osmium::Core
{
    int WindowRefreshRate(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow) noexcept;
    double WindowDpiScale(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow) noexcept;
    void ResizeWindowWithDpi(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow,
        winrt::Microsoft::UI::Xaml::Window const& window, int logicalWidth, int logicalHeight) noexcept;
    void CenterWindowOnScreen(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow,
        int fallbackWidth = 1360, int fallbackHeight = 768) noexcept;
}
