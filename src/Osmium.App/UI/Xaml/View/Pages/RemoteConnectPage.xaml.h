#pragma once

import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Input;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/RemoteConnectPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage>
    {
        RemoteConnectPage();
        winrt::Osmium::ViewModels::UiLocalization Localization() const
        {
            return winrt::Osmium::ViewModels::UiLocalization::Current();
        }
        Microsoft::UI::Xaml::Visibility SelectionVisibility(bool hasSelection) const noexcept;
        bool CanChangeHost(bool hosting) const noexcept { return !hosting; }
        void ConnectInput_KeyDown(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);
        void AllowRemote_Toggled(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Verification_SelectionChanged(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void ToggleLocalCode_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void LocalDeviceAction_Click(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void RecentSession_ItemClick(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::ItemClickEventArgs const& args);
        void RemoveRecentItem_Click(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        winrt::Osmium::ViewModels::RemoteConnectViewModel ViewModel() const { return m_viewModel; }
    private:
        void UpdateRecentEmptyState();
        winrt::Osmium::ViewModels::RemoteConnectViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage, implementation::RemoteConnectPage> {};
}
