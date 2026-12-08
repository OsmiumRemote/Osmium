#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/AccountPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct AccountPage : AccountPageT<AccountPage>
    {
        AccountPage();
        winrt::Osmium::ViewModels::PageActionViewModel ViewModel() const { return m_viewModel; }

    private:
        winrt::Osmium::ViewModels::PageActionViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct AccountPage : AccountPageT<AccountPage, implementation::AccountPage> {};
}
