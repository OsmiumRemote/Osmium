#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/TouchLayoutsPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct TouchLayoutsPage : TouchLayoutsPageT<TouchLayoutsPage>
    {
        TouchLayoutsPage();
        winrt::Microsoft::UI::Xaml::Visibility OwnedLayoutActionsVisibility(int32_t mode) const noexcept;
        winrt::Microsoft::UI::Xaml::Visibility SharedLayoutActionsVisibility(int32_t mode) const noexcept;
        winrt::Osmium::ViewModels::TouchLayoutsViewModel ViewModel() const { return m_viewModel; }

    private:
        winrt::Osmium::ViewModels::TouchLayoutsViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct TouchLayoutsPage : TouchLayoutsPageT<TouchLayoutsPage, implementation::TouchLayoutsPage> {};
}
