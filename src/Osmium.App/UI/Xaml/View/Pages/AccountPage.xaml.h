#pragma once

import winrt.Osmium.ViewModels;
import Osmium.UI.Shell.TrimmedToolTipController;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/AccountPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct AccountPage : AccountPageT<AccountPage>
    {
        AccountPage();
        winrt::Osmium::ViewModels::UiLocalization Localization() const
        {
            return winrt::Osmium::ViewModels::UiLocalization::Current();
        }
        winrt::Osmium::ViewModels::AccountViewModel ViewModel() const { return m_viewModel; }
        void SetDeviceListModel(winrt::Osmium::ViewModels::RemoteConnectViewModel const& model);
        Microsoft::UI::Xaml::Visibility AccountVisibility(bool signedIn) const noexcept;
        Microsoft::UI::Xaml::Visibility SignInVisibility(bool signedIn) const noexcept;
        void AccountNavigation_SelectionChanged(Microsoft::UI::Xaml::Controls::NavigationView const&,
            Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);

    private:
        ::Osmium::UI::Shell::TrimmedToolTipController m_accountStatusToolTip;
        winrt::Osmium::ViewModels::AccountViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct AccountPage : AccountPageT<AccountPage, implementation::AccountPage> {};
}
