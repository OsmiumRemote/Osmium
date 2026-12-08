#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/QuickLaunchPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage>
    {
        QuickLaunchPage();
        winrt::Osmium::ViewModels::QuickLaunchViewModel ViewModel() const { return viewModel_; }
    private:
        winrt::Osmium::ViewModels::QuickLaunchViewModel viewModel_;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage, implementation::QuickLaunchPage> {};
}
