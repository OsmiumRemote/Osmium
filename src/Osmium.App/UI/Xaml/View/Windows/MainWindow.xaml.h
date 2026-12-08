#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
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
        void RefreshNavigationLabels();
        void ApplySidebarVisibility(bool showLocalDevice, Windows::Foundation::Collections::IVectorView<hstring> const& visibleDeviceIds);
        void UpdatePeerNavigation(Windows::Foundation::Collections::IVectorView<winrt::Osmium::ViewModels::RemoteDeviceEntry> const& devices, hstring const& localDeviceId);
        hstring SelectedPeerDeviceId() const { return selectedPeerDeviceId_; }
        winrt::Osmium::UI::Xaml::View::Pages::PeerDevicePage PeerDetails();
        event_token PeerDeviceSelected(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void PeerDeviceSelected(event_token const& token) noexcept;
        winrt::Windows::Foundation::IAsyncOperation<bool> ShowAnnouncementAsync(hstring title, hstring message, bool important);
        winrt::Windows::Foundation::IAsyncOperation<bool> ConfirmRemoteSessionAsync(hstring const& message);
        winrt::Windows::Foundation::IAsyncOperation<bool> ConfirmPortMappingAsync(hstring const& message);
        winrt::Windows::Foundation::IAsyncAction ShowErrorAsync(hstring const& message);
        void ApplyTheme(Microsoft::UI::Xaml::ElementTheme theme);
        void InitializeChrome();
        void Root_PointerPressed(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        event_token UserInteraction(winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler);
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
        winrt::Windows::Foundation::IAsyncOperation<Microsoft::UI::Xaml::Controls::ContentDialog> PrepareDialogAsync(hstring key, hstring message);
        void UpdateChrome();
        void ApplySelection(hstring const& tag);
        bool chromeInitialized_{};
        winrt::event<winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable>> userInteraction_;
        hstring selectedSection_{L"Overview"};
        hstring selectedPeerDeviceId_;
        std::map<hstring, Microsoft::UI::Xaml::Controls::NavigationViewItem> peerItems_;
        winrt::event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> peerDeviceSelected_;
        bool initialized_{};
        winrt::Osmium::UI::Xaml::View::Pages::GamepadMapperPage gamepadPage_{nullptr};
        winrt::event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
        winrt::event<winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable>> gamepadSettingsChanged_;
        winrt::event<winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable>> settingsOpened_;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
