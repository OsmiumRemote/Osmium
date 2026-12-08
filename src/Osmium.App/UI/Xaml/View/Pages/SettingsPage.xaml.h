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
        winrt::Osmium::ViewModels::UiLocalization Localization() const
        {
            return winrt::Osmium::ViewModels::UiLocalization::Current();
        }
        void SettingsNavigation_SelectionChanged(Microsoft::UI::Xaml::Controls::NavigationView const&,
            Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);
        winrt::Osmium::ViewModels::SettingsViewModel ViewModel() const { return m_viewModel; }

    private:
        ::Osmium::UI::Shell::TrimmedToolTipController m_updateStatusToolTip;
        ::Osmium::UI::Shell::TrimmedToolTipController m_logStatusToolTip;
        ::Osmium::UI::Shell::TrimmedToolTipController m_wakeResultToolTip;
        winrt::Osmium::ViewModels::SettingsViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct SettingsPage : SettingsPageT<SettingsPage, implementation::SettingsPage> {};
}
