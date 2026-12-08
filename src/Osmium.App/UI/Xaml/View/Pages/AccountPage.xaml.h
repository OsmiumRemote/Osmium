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
        winrt::Osmium::ViewModels::AccountViewModel ViewModel() const { return m_viewModel; }

    private:
        ::Osmium::UI::Shell::TrimmedToolTipController accountStatusToolTip_;
        winrt::Osmium::ViewModels::AccountViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct AccountPage : AccountPageT<AccountPage, implementation::AccountPage> {};
}
