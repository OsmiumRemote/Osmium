module;
#include <windows.h>
module Osmium.Core.WindowManagerService;

import std;
import winrtplus.Microsoft.UI.Interop;
import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Windowing;
import winrt.Microsoft.UI.Xaml;
import winrt.Windows.Graphics;

namespace Osmium::Core
{
    int WindowRefreshRate(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow) noexcept
    {
        try
        {
            const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(appWindow.Id());
            if (!hwnd) return 0;
            const auto monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            if (!monitor || !GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO*>(&info))) return 0;
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) return 0;
            return mode.dmDisplayFrequency > 1 ? static_cast<int>(mode.dmDisplayFrequency) : 0;
        }
        catch (...) { return 0; }
    }

    double WindowDpiScale(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow) noexcept
    {
        try
        {
            const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(appWindow.Id());
            const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 96u;
            return dpi ? static_cast<double>(dpi) / 96.0 : 1.0;
        }
        catch (...) { return 1.0; }
    }

    void ResizeWindowWithDpi(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow,
        winrt::Microsoft::UI::Xaml::Window const& window, int logicalWidth, int logicalHeight) noexcept
    {
        try
        {
            const double scale = WindowDpiScale(appWindow);
            const int width = static_cast<int>(std::nearbyint(logicalWidth * scale));
            const int height = static_cast<int>(std::nearbyint(logicalHeight * scale));
            appWindow.Resize(winrt::Windows::Graphics::SizeInt32{width, height});
            (void)window;
        }
        catch (...) { }
    }

    void CenterWindowOnScreen(winrt::Microsoft::UI::Windowing::AppWindow const& appWindow,
        int fallbackWidth, int fallbackHeight) noexcept
    {
        try
        {
            const auto display = winrt::Microsoft::UI::Windowing::DisplayArea::GetFromWindowId(
                appWindow.Id(), winrt::Microsoft::UI::Windowing::DisplayAreaFallback::Primary);
            if (!display) return;
            const auto area = display.WorkArea();
            const auto size = appWindow.Size();
            const int width = size.Width > 0 ? size.Width : fallbackWidth;
            const int height = size.Height > 0 ? size.Height : fallbackHeight;
            appWindow.Move(winrt::Windows::Graphics::PointInt32{
                area.X + std::max(0, (area.Width - width) / 2),
                area.Y + std::max(0, (area.Height - height) / 2)});
        }
        catch (...) { }
    }
}
