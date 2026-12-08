#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/PortMappingPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct PortMappingPage : PortMappingPageT<PortMappingPage>
    {
        PortMappingPage();
        winrt::Osmium::ViewModels::UiLocalization Localization() const
        {
            return winrt::Osmium::ViewModels::UiLocalization::Current();
        }
        winrt::Osmium::ViewModels::PortMappingViewModel ViewModel() const { return m_viewModel; }
        winrt::Osmium::ViewModels::RemoteConnectViewModel DeviceSelection() const { return m_deviceSelection; }
        void DeviceSelection(winrt::Osmium::ViewModels::RemoteConnectViewModel const& model) { m_deviceSelection = model; }

    private:
        winrt::Osmium::ViewModels::PortMappingViewModel m_viewModel;
        winrt::Osmium::ViewModels::RemoteConnectViewModel m_deviceSelection{ nullptr };
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct PortMappingPage : PortMappingPageT<PortMappingPage, implementation::PortMappingPage> {};
}
