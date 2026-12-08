#pragma once

import winrt.Osmium.ViewModels;
import Osmium.UI.Shell.TrimmedToolTipController;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/SettingsPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct SettingsPage : SettingsPageT<SettingsPage>
    {
        SettingsPage();
        winrt::Osmium::ViewModels::SettingsViewModel ViewModel() const { return m_viewModel; }

    private:
        ::Osmium::UI::Shell::TrimmedToolTipController updateStatusToolTip_;
        ::Osmium::UI::Shell::TrimmedToolTipController logStatusToolTip_;
        ::Osmium::UI::Shell::TrimmedToolTipController wakeResultToolTip_;
        winrt::Osmium::ViewModels::SettingsViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct SettingsPage : SettingsPageT<SettingsPage, implementation::SettingsPage> {};
}
