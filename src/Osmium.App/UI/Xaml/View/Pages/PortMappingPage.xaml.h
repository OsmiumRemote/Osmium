#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/PortMappingPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct PortMappingPage : PortMappingPageT<PortMappingPage>
    {
        PortMappingPage();
        winrt::Osmium::ViewModels::PortMappingViewModel ViewModel() const { return m_viewModel; }

    private:
        winrt::Osmium::ViewModels::PortMappingViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct PortMappingPage : PortMappingPageT<PortMappingPage, implementation::PortMappingPage> {};
}
