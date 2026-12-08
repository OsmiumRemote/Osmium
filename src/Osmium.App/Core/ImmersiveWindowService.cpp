module;

#include <windows.h>
#include <dwmapi.h>

module Osmium.Core.ImmersiveWindowService;

import std;
import winrtplus.Microsoft.UI.Interop;
import winrt_base;
import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Windowing;
import winrt.Microsoft.UI.Xaml;
import winrt.Windows.Foundation;
import winrt.Windows.UI;

namespace Osmium::Core
{
    namespace
    {
        std::mutex WindowProcedureMutex;
        std::unordered_map<HWND, WNDPROC> PreviousWindowProcedures;
        std::unordered_map<HWND, bool> WindowDarkModes;
        std::unordered_map<HWND, bool> BlockedWindowCommands;
        std::unordered_map<HWND, WNDPROC> PreviousBridgeProcedures;
        LRESULT CALLBACK BridgeWindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

        winrt::Windows::Foundation::IReference<winrt::Windows::UI::Color> NullableColor(winrt::Windows::UI::Color color)
        {
            return winrt::box_value(color).as<winrt::Windows::Foundation::IReference<winrt::Windows::UI::Color>>();
        }

        void AttachBridgeProcedure(HWND bridge)
        {
            std::scoped_lock lock(WindowProcedureMutex);
            if (PreviousBridgeProcedures.contains(bridge)) return;
            SetLastError(0);
            const auto previous = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(bridge, GWLP_WNDPROC,
                reinterpret_cast<LONG_PTR>(&BridgeWindowProcedure)));
            if (!previous && GetLastError()) return;
            PreviousBridgeProcedures[bridge] = previous;
        }

        LRESULT CALLBACK ImmersiveWindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            WNDPROC previous{};
            bool dark{};
            bool blocked{};
            {
                std::scoped_lock lock(WindowProcedureMutex);
                if (const auto found = PreviousWindowProcedures.find(window); found != PreviousWindowProcedures.end()) previous = found->second;
                if (const auto found = WindowDarkModes.find(window); found != WindowDarkModes.end()) dark = found->second;
                if (const auto found = BlockedWindowCommands.find(window); found != BlockedWindowCommands.end()) blocked = found->second;
            }
            if (!previous) return DefWindowProcW(window, message, wParam, lParam);
            if (message == WM_NCDESTROY)
            {
                {
                    std::scoped_lock lock(WindowProcedureMutex);
                    PreviousWindowProcedures.erase(window);
                    WindowDarkModes.erase(window);
                    BlockedWindowCommands.erase(window);
                }
                SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(previous));
                return CallWindowProcW(previous, window, message, wParam, lParam);
            }
            if (blocked && message == WM_CLOSE) return 0;
            if (blocked && message == WM_SYSCOMMAND)
            {
                const auto command = static_cast<UINT>(wParam) & 0xFFF0u;
                if (command == SC_CLOSE || command == SC_MINIMIZE) return 0;
            }
            if (message == WM_PARENTNOTIFY && (LOWORD(wParam) == WM_CREATE) && lParam)
            {
                const HWND child = reinterpret_cast<HWND>(lParam);
                wchar_t className[128]{};
                const int count = GetClassNameW(child, className, static_cast<int>(std::size(className)));
                if (count > 0)
                {
                    const std::wstring_view name(className, static_cast<std::size_t>(count));
                    if (name.find(L"DesktopChildSiteBridge") != std::wstring_view::npos ||
                        name.find(L"ContentBridge") != std::wstring_view::npos) AttachBridgeProcedure(child);
                }
            }
            if (message == WM_ERASEBKGND && wParam)
            {
                RECT rect{};
                if (GetClientRect(window, &rect))
                {
                    const HBRUSH brush = CreateSolidBrush(dark ? RGB(32, 32, 32) : RGB(243, 243, 243));
                    if (brush)
                    {
                        FillRect(reinterpret_cast<HDC>(wParam), &rect, brush);
                        DeleteObject(brush);
                        return 1;
                    }
                }
            }
            if (message == WM_SIZE || message == WM_SHOWWINDOW || message == WM_WINDOWPOSCHANGED)
            {
                const auto result = CallWindowProcW(previous, window, message, wParam, lParam);
                SyncContentBridges(window);
                return result;
            }
            if (message == WM_NCCALCSIZE && wParam && lParam)
            {
                const int originalTop = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0].top;
                const auto result = CallWindowProcW(previous, window, message, wParam, lParam);
                auto& adjusted = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0].top;
                if (!IsZoomed(window) && adjusted > originalTop && adjusted - originalTop <= 4) adjusted = originalTop;
                return result;
            }
            return CallWindowProcW(previous, window, message, wParam, lParam);
        }

        LRESULT CALLBACK BridgeWindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            WNDPROC previous{};
            {
                std::scoped_lock lock(WindowProcedureMutex);
                if (const auto found = PreviousBridgeProcedures.find(window); found != PreviousBridgeProcedures.end()) previous = found->second;
            }
            if (!previous) return DefWindowProcW(window, message, wParam, lParam);
            if (message == WM_NCDESTROY)
            {
                {
                    std::scoped_lock lock(WindowProcedureMutex);
                    PreviousBridgeProcedures.erase(window);
                }
                SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(previous));
                return CallWindowProcW(previous, window, message, wParam, lParam);
            }
            if (message == WM_WINDOWPOSCHANGING && lParam)
            {
                const HWND parent = GetParent(window);
                RECT parentRect{};
                auto* position = reinterpret_cast<WINDOWPOS*>(lParam);
                if (parent && !IsZoomed(parent) && GetClientRect(parent, &parentRect))
                {
                    const int parentWidth = parentRect.right - parentRect.left;
                    const int parentHeight = parentRect.bottom - parentRect.top;
                    const bool moving = (position->flags & SWP_NOMOVE) == 0;
                    const bool sizing = (position->flags & SWP_NOSIZE) == 0;
                    if (moving && position->x == 0 && position->y >= 1 && position->y <= 4)
                    {
                        const int inset = position->y;
                        position->y = 0;
                        if (sizing && parentHeight > inset && position->cx == parentWidth && position->cy == parentHeight - inset)
                            position->cy = parentHeight;
                    }
                    else if (sizing && parentHeight > 1 && position->cx == parentWidth && position->cy < parentHeight && parentHeight - position->cy <= 4)
                    {
                        RECT childRect{};
                        POINT origin{};
                        if (GetWindowRect(window, &childRect))
                        {
                            origin = {childRect.left, childRect.top};
                            if (ScreenToClient(parent, &origin) && origin.x == 0 && (origin.y == 0 || (origin.y >= 1 && origin.y <= 4)))
                                position->cy = parentHeight;
                        }
                    }
                }
            }
            return CallWindowProcW(previous, window, message, wParam, lParam);
        }
    }

    void InstallImmersiveWindowMessageBridge(void* windowHandle, bool darkTheme) noexcept
    {
        const auto window = static_cast<HWND>(windowHandle);
        if (!window || !IsWindow(window)) return;
        {
            std::scoped_lock lock(WindowProcedureMutex);
            if (PreviousWindowProcedures.contains(window))
            {
                WindowDarkModes[window] = darkTheme;
                return;
            }
            SetLastError(0);
            const auto previous = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window, GWLP_WNDPROC,
                reinterpret_cast<LONG_PTR>(&ImmersiveWindowProcedure)));
            if (!previous && GetLastError()) return;
            PreviousWindowProcedures[window] = previous;
            WindowDarkModes[window] = darkTheme;
        }
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    void SetCloseAndMinimizeBlocked(void* windowHandle, bool blocked) noexcept
    {
        const auto window = static_cast<HWND>(windowHandle);
        if (!window || !IsWindow(window)) return;
        {
            std::scoped_lock lock(WindowProcedureMutex);
            BlockedWindowCommands[window] = blocked;
        }
        if (!blocked)
        {
            GetSystemMenu(window, TRUE);
            return;
        }

        const HMENU menu = GetSystemMenu(window, FALSE);
        if (!menu) return;
        constexpr UINT ByCommand = 0;
        constexpr UINT Grayed = 1;
        constexpr UINT Disabled = 2;
        EnableMenuItem(menu, SC_CLOSE, ByCommand | Grayed | Disabled);
        EnableMenuItem(menu, SC_MINIMIZE, ByCommand | Grayed | Disabled);
    }

    void SyncContentBridges(void* parentHandle) noexcept
    {
        const auto parent = static_cast<HWND>(parentHandle);
        if (!parent || !IsWindow(parent)) return;
        const bool zoomed = IsZoomed(parent) != FALSE;
        RECT parentRect{};
        const bool hasClientRect = !zoomed && GetClientRect(parent, &parentRect);
        const int parentWidth = hasClientRect ? parentRect.right - parentRect.left : 0;
        const int parentHeight = hasClientRect ? parentRect.bottom - parentRect.top : 0;

        for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        {
            wchar_t className[128]{};
            const int classLength = GetClassNameW(child, className, static_cast<int>(std::size(className)));
            if (classLength <= 0) continue;
            const std::wstring_view name(className, static_cast<std::size_t>(classLength));
            const bool bridge = name.find(L"DesktopChildSiteBridge") != std::wstring_view::npos ||
                name.find(L"ContentBridge") != std::wstring_view::npos;
            if (!bridge) continue;
            AttachBridgeProcedure(child);
            if (zoomed || parentWidth <= 0 || parentHeight <= 1) continue;

            RECT childRect{};
            if (!GetWindowRect(child, &childRect)) continue;
            POINT origin{childRect.left, childRect.top};
            if (!ScreenToClient(parent, &origin)) continue;
            const int childWidth = childRect.right - childRect.left;
            const int childHeight = childRect.bottom - childRect.top;
            const bool shiftedDown = origin.x == 0 && origin.y >= 1 && origin.y <= 4;
            const bool shortHeight = origin.x == 0 && origin.y == 0 && childWidth == parentWidth &&
                childHeight < parentHeight && parentHeight - childHeight <= 4;
            if (shiftedDown || shortHeight)
                SetWindowPos(child, nullptr, 0, 0, parentWidth, parentHeight, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    void ApplyImmersiveWindowFrame(void* windowHandle, bool darkTheme, bool transparentBorder) noexcept
    {
        const auto window = static_cast<HWND>(windowHandle);
        if (!window || !IsWindow(window)) return;

        const int darkMode = darkTheme ? 1 : 0;
        const int roundedCorners = 2;
        const int borderColor = transparentBorder ? static_cast<int>(0xFFFFFFFEu) : static_cast<int>(0xFFFFFFFFu);
        constexpr DWORD UseImmersiveDarkMode = 20;
        constexpr DWORD WindowCornerPreference = 33;
        constexpr DWORD BorderColor = 34;
        DwmSetWindowAttribute(window, UseImmersiveDarkMode, &darkMode, sizeof(darkMode));
        DwmSetWindowAttribute(window, WindowCornerPreference, &roundedCorners, sizeof(roundedCorners));
        DwmSetWindowAttribute(window, BorderColor, &borderColor, sizeof(borderColor));

        try
        {
            const auto windowId = winrt::Microsoft::UI::GetWindowIdFromWindow(window);
            const auto titleBar = winrt::Microsoft::UI::Windowing::AppWindow::GetFromWindowId(windowId).TitleBar();
            if (titleBar && winrt::Microsoft::UI::Windowing::AppWindowTitleBar::IsCustomizationSupported())
            {
                const winrt::Windows::UI::Color transparent{0, 0, 0, 0};
                titleBar.BackgroundColor(transparent);
                titleBar.InactiveBackgroundColor(transparent);
                titleBar.ButtonBackgroundColor(transparent);
                titleBar.ButtonInactiveBackgroundColor(transparent);
                if (darkTheme)
                {
                    titleBar.ButtonForegroundColor(NullableColor({255, 240, 244, 248}));
                    titleBar.ButtonHoverForegroundColor(NullableColor({255, 255, 255, 255}));
                    titleBar.ButtonHoverBackgroundColor(NullableColor({24, 255, 255, 255}));
                    titleBar.ButtonPressedBackgroundColor(NullableColor({36, 255, 255, 255}));
                    titleBar.ButtonInactiveForegroundColor(NullableColor({140, 240, 244, 248}));
                }
                else
                {
                    titleBar.ButtonForegroundColor(NullableColor({255, 32, 36, 44}));
                    titleBar.ButtonHoverForegroundColor(NullableColor({255, 0, 0, 0}));
                    titleBar.ButtonHoverBackgroundColor(NullableColor({14, 0, 0, 0}));
                    titleBar.ButtonPressedBackgroundColor(NullableColor({24, 0, 0, 0}));
                    titleBar.ButtonInactiveForegroundColor(NullableColor({140, 32, 36, 44}));
                }
            }
        }
        catch (...) { }

        if (window == GetActiveWindow())
        {
            SendMessageW(window, WM_ACTIVATE, WA_INACTIVE, 0);
            SendMessageW(window, WM_ACTIVATE, WA_ACTIVE, 0);
        }
    }

    void SetCustomTitleBar(winrt::Microsoft::UI::Xaml::Window const& window,
        winrt::Microsoft::UI::Xaml::UIElement const& titleBar) noexcept
    {
        if (!window || !titleBar) return;
        try
        {
            const bool supported = winrt::Microsoft::UI::Windowing::AppWindowTitleBar::IsCustomizationSupported();
            window.ExtendsContentIntoTitleBar(supported);
            if (supported) window.SetTitleBar(titleBar);
        }
        catch (...) { }
    }
}
