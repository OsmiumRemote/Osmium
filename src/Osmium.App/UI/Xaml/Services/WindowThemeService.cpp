module;
#include <windows.h>

module Osmium.UI.Xaml.Services.WindowThemeService;

import std;
import winrt.Windows.Foundation;
import winrt.Windows.UI;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Windowing;
import Osmium.Core.OsmiumSettings;

namespace Osmium::UI::Xaml::Services
{
    namespace
    {
        void ApplyTitleBarTheme(winrt::Microsoft::UI::Xaml::Window const& window,
                                winrt::Microsoft::UI::Xaml::ElementTheme theme)
        {
            if (!window || !winrt::Microsoft::UI::Windowing::AppWindowTitleBar::IsCustomizationSupported()) return;
            try
            {
                const auto titleBar = window.AppWindow().TitleBar();
                if (theme == winrt::Microsoft::UI::Xaml::ElementTheme::Default)
                {
                    // Null restores Windows-managed caption colors so System mode follows later OS theme changes.
                    // `Default` 时清除显式颜色，让 Windows 标题栏继续跟随之后的系统主题变化。
                    const winrt::Windows::Foundation::IReference<winrt::Windows::UI::Color> unset{ nullptr };
                    titleBar.ButtonForegroundColor(unset);
                    titleBar.ButtonBackgroundColor(unset);
                    titleBar.ButtonHoverForegroundColor(unset);
                    titleBar.ButtonHoverBackgroundColor(unset);
                    titleBar.ButtonPressedForegroundColor(unset);
                    titleBar.ButtonPressedBackgroundColor(unset);
                    return;
                }

                const bool dark = theme == winrt::Microsoft::UI::Xaml::ElementTheme::Dark;
                const auto foreground = dark
                    ? winrt::Windows::UI::ColorHelper::FromArgb(255, 255, 255, 255)
                    : winrt::Windows::UI::ColorHelper::FromArgb(255, 0, 0, 0);
                const auto background = dark
                    ? winrt::Windows::UI::ColorHelper::FromArgb(0, 255, 255, 255)
                    : winrt::Windows::UI::ColorHelper::FromArgb(0, 0, 0, 0);
                const auto hover = dark
                    ? winrt::Windows::UI::ColorHelper::FromArgb(20, 255, 255, 255)
                    : winrt::Windows::UI::ColorHelper::FromArgb(20, 0, 0, 0);
                const auto pressed = dark
                    ? winrt::Windows::UI::ColorHelper::FromArgb(30, 255, 255, 255)
                    : winrt::Windows::UI::ColorHelper::FromArgb(30, 0, 0, 0);
                titleBar.ButtonForegroundColor(foreground);
                titleBar.ButtonBackgroundColor(background);
                titleBar.ButtonHoverForegroundColor(foreground);
                titleBar.ButtonHoverBackgroundColor(hover);
                titleBar.ButtonPressedForegroundColor(foreground);
                titleBar.ButtonPressedBackgroundColor(pressed);
            }
            catch (winrt::hresult_error const& error)
            {
                OutputDebugStringW((L"Osmium could not apply window title-bar theme: " +
                                    std::wstring(error.message()) + L"\r\n").c_str());
            }
        }
    }

    winrt::Microsoft::UI::Xaml::ElementTheme WindowThemeService::ResolveTheme(
        ::Osmium::Core::AppThemePreference preference) noexcept
    {
        using winrt::Microsoft::UI::Xaml::ElementTheme;
        switch (preference)
        {
        case ::Osmium::Core::AppThemePreference::Light: return ElementTheme::Light;
        case ::Osmium::Core::AppThemePreference::Dark: return ElementTheme::Dark;
        case ::Osmium::Core::AppThemePreference::System: return ElementTheme::Default;
        default: return ElementTheme::Default;
        }
    }

    void WindowThemeService::Apply(winrt::Microsoft::UI::Xaml::FrameworkElement const& root,
                                   winrt::Microsoft::UI::Xaml::ElementTheme theme)
    {
        if (root) root.RequestedTheme(theme);
    }

    void WindowThemeService::Apply(winrt::Microsoft::UI::Xaml::Window const& window,
                                   winrt::Microsoft::UI::Xaml::ElementTheme theme)
    {
        if (!window) return;
        Apply(window.Content().try_as<winrt::Microsoft::UI::Xaml::FrameworkElement>(), theme);
        ApplyTitleBarTheme(window, theme);
    }
}
