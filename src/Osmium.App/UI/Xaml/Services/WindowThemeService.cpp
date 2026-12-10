module Osmium.UI.Xaml.Services.WindowThemeService;

import winrt.Microsoft.UI.Xaml;
import Osmium.Core.OsmiumSettings;

namespace Osmium::UI::Xaml::Services
{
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
    }
}
