#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/RemoteConnectPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage>
    {
        RemoteConnectPage();
        winrt::Osmium::ViewModels::RemoteConnectViewModel ViewModel() const { return viewModel_; }
    private:
        winrt::Osmium::ViewModels::RemoteConnectViewModel viewModel_;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage, implementation::RemoteConnectPage> {};
}
