#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/RemoteConnectPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage>
    {
        RemoteConnectPage();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct RemoteConnectPage : RemoteConnectPageT<RemoteConnectPage, implementation::RemoteConnectPage> {};
}
