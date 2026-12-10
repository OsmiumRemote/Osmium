export module Osmium.UI.Xaml.Services.WindowThemeService;

import winrt.Microsoft.UI.Xaml;
import Osmium.Core.OsmiumSettings;

export namespace Osmium::UI::Xaml::Services
{
    struct WindowThemeService final
    {
        static winrt::Microsoft::UI::Xaml::ElementTheme ResolveTheme(::Osmium::Core::AppThemePreference preference) noexcept;
        static void Apply(winrt::Microsoft::UI::Xaml::FrameworkElement const& root,
                          winrt::Microsoft::UI::Xaml::ElementTheme theme);
        static void Apply(winrt::Microsoft::UI::Xaml::Window const& window,
                          winrt::Microsoft::UI::Xaml::ElementTheme theme);
    };
}
