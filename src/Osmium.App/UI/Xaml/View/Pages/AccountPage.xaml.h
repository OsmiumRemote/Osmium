#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/AccountPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct AccountPage : AccountPageT<AccountPage>
    {
        AccountPage();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct AccountPage : AccountPageT<AccountPage, implementation::AccountPage> {};
}
