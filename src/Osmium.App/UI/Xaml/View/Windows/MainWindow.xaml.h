#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Osmium.ViewModels;
import winrt.Osmium.UI.Xaml.View.Pages;
#include "UI/Xaml/View/Windows/MainWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();
        hstring SelectedSection() const { return selectedSection_; }
        Microsoft::UI::Xaml::Visibility SectionVisibility(hstring const& section, hstring const& selectedSection) const noexcept;
        void NavigateTo(hstring const& section);
        winrt::Osmium::ViewModels::RemoteHomeViewModel OverviewViewModel();
        Microsoft::UI::Xaml::FrameworkElement OverviewPageRoot();
        winrt::Osmium::ViewModels::RemoteConnectViewModel RemoteConnectViewModel();
        winrt::Osmium::ViewModels::QuickLaunchViewModel QuickLaunchViewModel();
        winrt::Osmium::ViewModels::AccountViewModel AccountPageActions();
        winrt::Osmium::ViewModels::PageActionViewModel SettingsPageActions();
        winrt::Osmium::ViewModels::FileTransferViewModel FileTransferPageActions();
        winrt::Osmium::ViewModels::TouchLayoutsViewModel TouchLayoutsPageActions();
        winrt::Osmium::ViewModels::PortMappingViewModel PortMappingViewModel();
        Microsoft::UI::Xaml::FrameworkElement FileTransferPageRoot();
        Microsoft::UI::Xaml::FrameworkElement TouchLayoutsPageRoot();
        Microsoft::UI::Xaml::FrameworkElement AccountPageRoot();
        Microsoft::UI::Xaml::FrameworkElement SettingsPageRoot();
        void Navigation_SelectionChanged(Microsoft::UI::Xaml::Controls::NavigationView const&, Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const&);
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
        event_token GamepadSettingsChanged(winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler);
        void GamepadSettingsChanged(event_token const& token) noexcept;
        event_token SettingsOpened(winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler);
        void SettingsOpened(event_token const& token) noexcept;

    private:
        hstring selectedSection_{L"Overview"};
        bool initialized_{};
        winrt::Osmium::UI::Xaml::View::Pages::GamepadMapperPage gamepadPage_{nullptr};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
        event<winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable>> gamepadSettingsChanged_;
        event<winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable>> settingsOpened_;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
