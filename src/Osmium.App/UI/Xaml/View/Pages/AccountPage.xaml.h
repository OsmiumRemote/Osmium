#pragma once

import winrt.Osmium.ViewModels;
import Osmium.UI.Shell.TrimmedToolTipController;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/AccountPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct AccountPage : AccountPageT<AccountPage>
    {
        AccountPage();
        winrt::Osmium::ViewModels::AccountViewModel ViewModel() const { return m_viewModel; }
        Microsoft::UI::Xaml::Visibility AccountVisibility(bool signedIn) const noexcept;
        Microsoft::UI::Xaml::Visibility SignInVisibility(bool signedIn) const noexcept;
        void AccountNavigation_SelectionChanged(Microsoft::UI::Xaml::Controls::NavigationView const&,
            Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);
        void ManagedDeviceAction_Click(winrt::Windows::Foundation::IInspectable const& sender,
            Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void ManagedDevicePageAction_Click(winrt::Windows::Foundation::IInspectable const& sender,
            Microsoft::UI::Xaml::RoutedEventArgs const& args);

    private:
        ::Osmium::UI::Shell::TrimmedToolTipController m_accountStatusToolTip;
        winrt::Osmium::ViewModels::AccountViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct AccountPage : AccountPageT<AccountPage, implementation::AccountPage> {};
}
