#pragma once

import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Input;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/RemoteConnectPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage>
    {
        RemoteConnectPage();
        void ConnectInput_KeyDown(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);
        winrt::Osmium::ViewModels::RemoteConnectViewModel ViewModel() const { return viewModel_; }
    private:
        winrt::Osmium::ViewModels::RemoteConnectViewModel viewModel_;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage, implementation::RemoteConnectPage> {};
}
