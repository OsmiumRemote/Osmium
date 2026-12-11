module Osmium.Helpers.ThemeHelper;

import Osmium.Core.Engine;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.SettingsService;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Windows.UI;
import winrt.Windows.Foundation;
import winrt.Windows.UI.ViewManagement;
import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Composition.SystemBackdrops;
import winrt.Microsoft.UI.Windowing;

using namespace winrt;
using namespace winrt::Microsoft::UI;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Windows::UI::ViewManagement;

namespace Osmium::Helpers
{
    // Static member initialization
    ElementTheme ThemeHelper::s_rootTheme = ElementTheme::Default;

    WindowAppearanceSettings ThemeHelper::ReadWindowAppearanceSettings()
    {
        const auto settings = ::Osmium::Core::SettingsService(::Osmium::Core::ExecutableDirectory()).ReadSettings();
        return {
            settings.BackgroundType,
            settings.MicaType,
            settings.AcrylicType,
            settings.BackdropUseFallback,
            settings.BackdropFallbackColor,
            settings.BackdropTintColor,
            settings.BackdropLuminosityOpacity,
            settings.BackdropTintOpacity,
            settings.BackdropEnableWhenInactive,
            settings.ApplyBackgroundToSecondaryWindows
        };
    }

    ElementTheme ThemeHelper::RootTheme()
    {
        return s_rootTheme;
    }

    void ThemeHelper::RootTheme(ElementTheme value)
    {
        if (s_rootTheme == value) return;
        ::Osmium::Core::SettingsService(::Osmium::Core::ExecutableDirectory()).SaveThemePreference(ThemeToString(value));
        s_rootTheme = value;
    }

    ElementTheme ThemeHelper::ActualTheme()
    {
        if (s_rootTheme == ElementTheme::Default)
        {
            return GetSystemTheme();
        }
        return s_rootTheme;
    }

    bool ThemeHelper::IsDarkTheme()
    {
        return ActualTheme() == ElementTheme::Dark;
    }

    void ThemeHelper::Initialize(ElementTheme theme)
    {
        s_rootTheme = theme;
    }

    void ThemeHelper::UpdateThemeForWindow(Window const& window)
    {
        if (!window) return;

        try
        {
            auto content = window.Content();
            if (!content) return;

            auto rootElement = content.try_as<FrameworkElement>();
            if (!rootElement) return;

            rootElement.RequestedTheme(s_rootTheme);
            UpdateTitleBarTheme(window);
        }
        catch (...)
        {
        }
    }

    void ThemeHelper::UpdateThemeForWindow(winrt::WinUI3Package::WindowEx const& window)
    {
        if (!window)
            return;
        // TODO: Remove code-behind to the xaml bind https://learn.microsoft.com/windows/windows-app-sdk/api/winrt/microsoft.ui.xaml.frameworkelement.requestedtheme
        try
        {
            if (auto rootElement = window.Content().try_as<FrameworkElement>())
            {
                rootElement.RequestedTheme(s_rootTheme);
            }
        }
        catch (...)
        {
        }
    }

    hstring ThemeHelper::ThemeToString(ElementTheme theme)
    {
        switch (theme)
        {
            case ElementTheme::Light: return L"Light";
            case ElementTheme::Dark: return L"Dark";
            case ElementTheme::Default:
            default: return L"System";
        }
    }

    ElementTheme ThemeHelper::StringToTheme(hstring const& themeString)
    {
        if (themeString == L"Light") return ElementTheme::Light;
        else if (themeString == L"Dark") return ElementTheme::Dark;
        else if (themeString == L"System") return ElementTheme::Default;
        else return ElementTheme::Default;
    }


    ElementTheme ThemeHelper::GetSystemTheme()
    {
        try
        {
            UISettings uiSettings;
            auto background = uiSettings.GetColorValue(UIColorType::Background);
            int luminance = background.R + background.G + background.B;
            return (luminance < 384) ? ElementTheme::Dark : ElementTheme::Light;
        }
        catch (...)
        {
            return ElementTheme::Light;
        }
    }

    void ThemeHelper::UpdateTitleBarTheme(Window const& window)
    {
        try
        {
            auto appWindow = window.AppWindow();
            if (!appWindow) return;

            auto titleBar = appWindow.TitleBar();
            if (!titleBar) return;

            if (s_rootTheme == ElementTheme::Default)
            {
                // Let Windows own caption colors in System mode so a later OS theme change is reflected automatically.
                const winrt::Windows::Foundation::IReference<Windows::UI::Color> unset{ nullptr };
                titleBar.ButtonForegroundColor(unset);
                titleBar.ButtonBackgroundColor(unset);
                titleBar.ButtonHoverForegroundColor(unset);
                titleBar.ButtonHoverBackgroundColor(unset);
                titleBar.ButtonPressedForegroundColor(unset);
                titleBar.ButtonPressedBackgroundColor(unset);
                return;
            }

            bool isDark = IsDarkTheme();

            Windows::UI::Color buttonForeground, buttonBackground;
            Windows::UI::Color buttonHoverForeground, buttonHoverBackground;
            Windows::UI::Color buttonPressedForeground, buttonPressedBackground;

            if (isDark)
            {
                buttonForeground = Windows::UI::ColorHelper::FromArgb(255, 255, 255, 255);
                buttonBackground = Windows::UI::ColorHelper::FromArgb(0, 255, 255, 255);
                buttonHoverForeground = Windows::UI::ColorHelper::FromArgb(255, 255, 255, 255);
                buttonHoverBackground = Windows::UI::ColorHelper::FromArgb(20, 255, 255, 255);
                buttonPressedForeground = Windows::UI::ColorHelper::FromArgb(255, 255, 255, 255);
                buttonPressedBackground = Windows::UI::ColorHelper::FromArgb(30, 255, 255, 255);
            }
            else
            {
                buttonForeground = Windows::UI::ColorHelper::FromArgb(255, 0, 0, 0);
                buttonBackground = Windows::UI::ColorHelper::FromArgb(0, 0, 0, 0);
                buttonHoverForeground = Windows::UI::ColorHelper::FromArgb(255, 0, 0, 0);
                buttonHoverBackground = Windows::UI::ColorHelper::FromArgb(20, 0, 0, 0);
                buttonPressedForeground = Windows::UI::ColorHelper::FromArgb(255, 0, 0, 0);
                buttonPressedBackground = Windows::UI::ColorHelper::FromArgb(30, 0, 0, 0);
            }

            titleBar.ButtonForegroundColor(buttonForeground);
            titleBar.ButtonBackgroundColor(buttonBackground);
            titleBar.ButtonHoverForegroundColor(buttonHoverForeground);
            titleBar.ButtonHoverBackgroundColor(buttonHoverBackground);
            titleBar.ButtonPressedForegroundColor(buttonPressedForeground);
            titleBar.ButtonPressedBackgroundColor(buttonPressedBackground);
        }
        catch (...)
        {
        }
    }

}
