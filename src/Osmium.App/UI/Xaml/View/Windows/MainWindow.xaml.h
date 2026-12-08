#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Input;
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
        Windows::Foundation::IAsyncAction ShowAnnouncementAsync(hstring const& title, hstring const& message, bool important);
        Windows::Foundation::IAsyncOperation<bool> ConfirmRemoteSessionAsync(hstring const& message);
        Windows::Foundation::IAsyncOperation<bool> ConfirmPortMappingAsync(hstring const& message);
        Windows::Foundation::IAsyncAction ShowErrorAsync(hstring const& message);
        void ApplyTheme(Microsoft::UI::Xaml::ElementTheme theme);
        void InitializeChrome();
        void Root_PointerPressed(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        event_token UserInteraction(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void UserInteraction(event_token const& token) noexcept;
        winrt::Osmium::ViewModels::RemoteHomeViewModel OverviewViewModel();
        winrt::Osmium::ViewModels::RemoteConnectViewModel RemoteConnectViewModel();
        winrt::Osmium::ViewModels::QuickLaunchViewModel QuickLaunchViewModel();
        winrt::Osmium::ViewModels::AccountViewModel AccountViewModel();
        winrt::Osmium::ViewModels::SettingsViewModel SettingsViewModel();
        winrt::Osmium::ViewModels::FileTransferViewModel FileTransferViewModel();
        winrt::Osmium::ViewModels::TouchLayoutsViewModel TouchLayoutsViewModel();
        winrt::Osmium::ViewModels::PortMappingViewModel PortMappingViewModel();
        void Navigation_SelectionChanged(Microsoft::UI::Xaml::Controls::NavigationView const&, Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const&);
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
        event_token GamepadSettingsChanged(winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler);
        void GamepadSettingsChanged(event_token const& token) noexcept;
        event_token SettingsOpened(winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler);
        void SettingsOpened(event_token const& token) noexcept;

    private:
        Microsoft::UI::Xaml::Controls::ContentDialog PrepareDialog(hstring const& key, hstring const& message);
        void UpdateChrome();
        bool chromeInitialized_{};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> userInteraction_;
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
