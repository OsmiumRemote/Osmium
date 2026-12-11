export module Osmium.Helpers.ThemeHelper;

import Osmium.Core.OsmiumSettings;
import std;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Composition.SystemBackdrops;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Windows.UI;
import winrt.Windows.UI.ViewManagement;
import winrt.WinUI3Package;

using namespace winrt::Microsoft::UI::Composition::SystemBackdrops;
using namespace winrt::Microsoft::UI::Xaml::Media;

export namespace Osmium::Helpers
{
    struct WindowAppearanceSettings final
    {
        ::Osmium::Core::UiBackgroundType BackgroundType{ ::Osmium::Core::UiBackgroundType::NativeMica };
        ::Osmium::Core::UiMicaKind MicaType{ ::Osmium::Core::UiMicaKind::BaseAlt };
        ::Osmium::Core::UiAcrylicKind AcrylicType{ ::Osmium::Core::UiAcrylicKind::Default };
        bool UseFallback{ true };
        std::uint32_t FallbackColor{ 0xFF202020u };
        std::uint32_t TintColor{ 0xFF202020u };
        double LuminosityOpacity{ 0.8 };
        double TintOpacity{ 0.8 };
        bool EnableWhenInactive{ true };
        bool ApplyToSecondaryWindows{ true };
    };

    /// <summary>
    /// Helper class for managing application theme
    /// Based on WinUI Gallery ThemeHelper pattern
    /// </summary>
    class ThemeHelper
    {
    public:
        static winrt::Windows::UI::Color ColorFromArgb(std::uint32_t value)
        {
            return winrt::Windows::UI::Color{
                static_cast<uint8_t>((value >> 24) & 0xFF),
                static_cast<uint8_t>((value >> 16) & 0xFF),
                static_cast<uint8_t>((value >> 8) & 0xFF),
                static_cast<uint8_t>(value & 0xFF)
            };
        }

        /// <summary>
        /// Applies a backdrop effect based on the current setting.
        /// </summary>
        static WindowAppearanceSettings ReadWindowAppearanceSettings();

        static void ApplyBackdropFromSettings(winrt::Microsoft::UI::Xaml::Window const& window,
                                              WindowAppearanceSettings const& settings)
        {
            if (!window) return;

            const auto backgroundType = static_cast<int>(settings.BackgroundType);
            const auto micaType = static_cast<int>(settings.MicaType);
            const auto acrylicType = static_cast<int>(settings.AcrylicType);
            const auto fallbackColor = ColorFromArgb(settings.FallbackColor);
            const auto tintColor = ColorFromArgb(settings.TintColor);
            const auto luminosityOpacity = static_cast<float>(std::clamp(settings.LuminosityOpacity, 0.0, 1.0));
            const auto tintOpacity = static_cast<float>(std::clamp(settings.TintOpacity, 0.0, 1.0));
            const auto enableWhenInactive = settings.EnableWhenInactive;

            // Essentials custom backdrops own composition controllers. Detach
            // them first and let their target release on the next dispatcher turn
            // before attaching a native WinUI backdrop.
            auto const current = window.SystemBackdrop();
            auto const leavingCustomBackdrop =
                (backgroundType == 1 || backgroundType == 3)
                && (current.try_as<winrt::WinUI3Package::CustomMicaBackdrop>()
                    || current.try_as<winrt::WinUI3Package::CustomAcrylicBackdrop>());
            if (leavingCustomBackdrop)
            {
                window.SystemBackdrop(nullptr);
                if (auto dispatcher = window.DispatcherQueue())
                {
                    if (dispatcher.TryEnqueue([window, settings]
                                              {
                                                  ThemeHelper::ApplyBackdropFromSettings(window, settings);
                                              })) return;
                }
            }

            switch (backgroundType)
            {
                case 1:  // Native Mica
                {
                    if (MicaController::IsSupported())
                    {
                        auto mica = MicaBackdrop{};
                        mica.Kind(micaType == 1 ? MicaKind::BaseAlt : MicaKind::Base);
                        window.SystemBackdrop(mica);
                        return;
                    }

                    if (settings.UseFallback) // TenMica
                    {
                        auto fallback = winrt::WinUI3Package::MicaBackdropWithFallback{};
                        fallback.Fallback(winrt::WinUI3Package::TenMicaBackdrop());
                        window.SystemBackdrop(fallback);
                        return;
                    }

                    window.SystemBackdrop(nullptr);
                    return;
                }
                case 2:  // Custom Mica (no fallback logic)
                {
                    auto mica = winrt::WinUI3Package::CustomMicaBackdrop{};
                    mica.Kind(micaType == 1 ? MicaKind::BaseAlt : MicaKind::Base);
                    mica.FallbackColor(fallbackColor);
                    mica.TintColor(tintColor);
                    mica.LuminosityOpacity(luminosityOpacity);
                    mica.TintOpacity(tintOpacity);
                    mica.EnableWhenInactive(enableWhenInactive);
                    window.SystemBackdrop(mica);
                    return;
                }
                case 3:  // Native Acrylic
                {
                    if (!DesktopAcrylicController::IsSupported())
                    {
                        window.SystemBackdrop(nullptr);
                        return;
                    }

                    window.SystemBackdrop(
                        winrt::Microsoft::UI::Xaml::Media::DesktopAcrylicBackdrop{});
                    return;
                }
                case 4:  // Custom Acrylic (no fallback logic)
                {
                    auto acrylic = winrt::WinUI3Package::CustomAcrylicBackdrop{};
                    switch (acrylicType)
                    {
                        case 1:
                            acrylic.Kind(DesktopAcrylicKind::Base);
                            break;
                        case 2:
                            acrylic.Kind(DesktopAcrylicKind::Thin);
                            break;
                        case 0:
                        default:
                            acrylic.Kind(DesktopAcrylicKind::Default);
                            break;
                    }
                    acrylic.FallbackColor(fallbackColor);
                    acrylic.TintColor(tintColor);
                    acrylic.LuminosityOpacity(luminosityOpacity);
                    acrylic.TintOpacity(tintOpacity);
                    acrylic.EnableWhenInactive(enableWhenInactive);
                    window.SystemBackdrop(acrylic);
                    return;
                }
                case 0:  // None style
                default:
                    window.SystemBackdrop(nullptr);
                    return;
            }
        }

        static winrt::Microsoft::UI::Xaml::Media::Stretch StretchFromIndex(std::int32_t index)
        {
            switch (index)
            {
                case 1: return winrt::Microsoft::UI::Xaml::Media::Stretch::Fill;
                case 2: return winrt::Microsoft::UI::Xaml::Media::Stretch::Uniform;
                case 3: return winrt::Microsoft::UI::Xaml::Media::Stretch::UniformToFill;
                case 0:
                default:
                    return winrt::Microsoft::UI::Xaml::Media::Stretch::None;
            }
        }

        static void ApplyImageBackgroundFromSettings(winrt::Microsoft::UI::Xaml::Window const& window)
        {
            if (!window) return;

            auto panel = window.Content().try_as<winrt::Microsoft::UI::Xaml::Controls::Panel>();
            if (!panel) return;

            // Remove an ImageBrush left by older builds. MainWindow now owns a
            // dedicated XAML Image/MediaPlayerElement presentation layer.
            if (panel.Background().try_as<
                winrt::Microsoft::UI::Xaml::Media::ImageBrush>())
                panel.Background(nullptr);
        }

        static void ApplyImageBackgroundFromSettings(winrt::WinUI3Package::WindowEx const& window)
        {
            if (!window) return;
            auto panel = window.Content().try_as<winrt::Microsoft::UI::Xaml::Controls::Panel>();
            if (panel && panel.Background().try_as<winrt::Microsoft::UI::Xaml::Media::ImageBrush>())
            {
                panel.Background(nullptr);
            }
        }

        static void ApplyWindowAppearanceFromSettings(winrt::Microsoft::UI::Xaml::Window const& window,
                                                      WindowAppearanceSettings const& settings)
        {
            ApplyBackdropFromSettings(window, settings);
            ApplyImageBackgroundFromSettings(window);
        }

        static void ApplyWindowAppearanceFromSettings(winrt::WinUI3Package::WindowEx const& window,
                                                      WindowAppearanceSettings const& settings)
        {
            if (!window) return;
            ApplyBackdropFromSettings(window.Window(), settings);
            ApplyImageBackgroundFromSettings(window);
        }

        /// <summary>
        /// Gets or sets the root theme for the application
        /// </summary>
        static winrt::Microsoft::UI::Xaml::ElementTheme RootTheme();
        static void RootTheme(winrt::Microsoft::UI::Xaml::ElementTheme value);

        /// <summary>
        /// Gets the actual theme (resolves Default to Light or Dark based on system)
        /// </summary>
        static winrt::Microsoft::UI::Xaml::ElementTheme ActualTheme();

        /// <summary>
        /// Gets whether the app is using a light theme
        /// </summary>
        static bool IsDarkTheme();

        /// <summary>
        /// Initialize theme on app startup
        /// </summary>
        static void Initialize(winrt::Microsoft::UI::Xaml::ElementTheme theme);

        /// <summary>
        /// Update theme for a specific window
        /// </summary>
        static void UpdateThemeForWindow(winrt::Microsoft::UI::Xaml::Window const& window);
        static void UpdateThemeForWindow(winrt::WinUI3Package::WindowEx const& window);

        /// <summary>
        /// Convert ElementTheme to string for UI display
        /// </summary>
        static winrt::hstring ThemeToString(winrt::Microsoft::UI::Xaml::ElementTheme theme);

        /// <summary>
        /// Convert string to ElementTheme
        /// </summary>
        static winrt::Microsoft::UI::Xaml::ElementTheme StringToTheme(winrt::hstring const& themeString);


    private:
        static winrt::Microsoft::UI::Xaml::ElementTheme s_rootTheme;

        /// <summary>
        /// Get system's current theme (Light or Dark)
        /// </summary>
        static winrt::Microsoft::UI::Xaml::ElementTheme GetSystemTheme();

        /// <summary>
        /// Update TitleBar theme for the given window
        /// </summary>
        static void UpdateTitleBarTheme(winrt::Microsoft::UI::Xaml::Window const& window);
    };
}
