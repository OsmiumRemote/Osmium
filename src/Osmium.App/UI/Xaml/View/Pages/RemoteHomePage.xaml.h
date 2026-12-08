#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/RemoteHomePage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct RemoteHomePage : RemoteHomePageT<RemoteHomePage>
    {
        RemoteHomePage();
        winrt::Osmium::ViewModels::RemoteHomeViewModel ViewModel() const { return m_viewModel; }

    private:
        winrt::Osmium::ViewModels::RemoteHomeViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct RemoteHomePage : RemoteHomePageT<RemoteHomePage, implementation::RemoteHomePage> {};
}
