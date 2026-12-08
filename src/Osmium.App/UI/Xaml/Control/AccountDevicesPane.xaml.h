#pragma once

import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;

#include "UI/Xaml/Control/AccountDevicesPane.g.h"

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    struct AccountDevicesPane : AccountDevicesPaneT<AccountDevicesPane>
    {
        AccountDevicesPane();
        winrt::Osmium::ViewModels::UiLocalization Localization() const
        {
            return winrt::Osmium::ViewModels::UiLocalization::Current();
        }
        winrt::Osmium::ViewModels::RemoteConnectViewModel ViewModel() const;
        void ViewModel(winrt::Osmium::ViewModels::RemoteConnectViewModel const& value);
        static Microsoft::UI::Xaml::DependencyProperty ViewModelProperty();
        Microsoft::UI::Xaml::Visibility SelectionVisibility(bool hasSelection) const noexcept;
    };
}

namespace winrt::Osmium::UI::Xaml::Control::factory_implementation
{
    struct AccountDevicesPane : AccountDevicesPaneT<AccountDevicesPane, implementation::AccountDevicesPane> {};
}
