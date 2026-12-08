#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/QuickLaunchPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage>
    {
        QuickLaunchPage();
        winrt::Osmium::ViewModels::UiLocalization Localization() const
        {
            return winrt::Osmium::ViewModels::UiLocalization::Current();
        }
        winrt::Osmium::ViewModels::QuickLaunchViewModel ViewModel() const { return m_viewModel; }
    private:
        winrt::Osmium::ViewModels::QuickLaunchViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage, implementation::QuickLaunchPage> {};
}
