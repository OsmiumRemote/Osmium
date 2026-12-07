#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/PortMappingPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct PortMappingPage : PortMappingPageT<PortMappingPage>
    {
        PortMappingPage();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct PortMappingPage : PortMappingPageT<PortMappingPage, implementation::PortMappingPage> {};
}
