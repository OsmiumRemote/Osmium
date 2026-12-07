#pragma once
import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.UI.Xaml.View.Pages;
#include "UI/Xaml/View/Windows/MainWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();
        void Navigation_SelectionChanged(Microsoft::UI::Xaml::Controls::NavigationView const&, Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const&);
        event_token GamepadSettingsChanged(winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler);
        void GamepadSettingsChanged(event_token const& token) noexcept;
    private:
        winrt::Osmium::UI::Xaml::View::Pages::GamepadMapperPage gamepadPage_{nullptr};
        event<winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable>> gamepadSettingsChanged_;
    };
}
namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
