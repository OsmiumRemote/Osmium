#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/TouchLayoutsPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct TouchLayoutsPage : TouchLayoutsPageT<TouchLayoutsPage>
    {
        TouchLayoutsPage();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct TouchLayoutsPage : TouchLayoutsPageT<TouchLayoutsPage, implementation::TouchLayoutsPage> {};
}
