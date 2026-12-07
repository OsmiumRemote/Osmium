#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/QuickLaunchPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage>
    {
        QuickLaunchPage();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage, implementation::QuickLaunchPage> {};
}
