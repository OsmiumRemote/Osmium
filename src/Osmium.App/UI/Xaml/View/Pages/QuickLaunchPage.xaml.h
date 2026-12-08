#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/QuickLaunchPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage>
    {
        QuickLaunchPage();
        Microsoft::UI::Xaml::Visibility StateVisibility(bool visible) const noexcept { return visible ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed; }
        winrt::Osmium::ViewModels::QuickLaunchViewModel ViewModel() const { return m_viewModel; }
    private:
        winrt::Osmium::ViewModels::QuickLaunchViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage, implementation::QuickLaunchPage> {};
}
