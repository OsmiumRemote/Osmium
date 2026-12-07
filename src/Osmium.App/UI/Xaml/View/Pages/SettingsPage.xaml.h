#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/SettingsPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct SettingsPage : SettingsPageT<SettingsPage>
    {
        SettingsPage();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct SettingsPage : SettingsPageT<SettingsPage, implementation::SettingsPage> {};
}
