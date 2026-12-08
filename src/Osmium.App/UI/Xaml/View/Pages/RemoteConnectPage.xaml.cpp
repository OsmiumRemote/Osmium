#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/RemoteConnectPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/RemoteConnectPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/RemoteConnectPage.g.cpp")
#include "UI/Xaml/View/Pages/RemoteConnectPage.g.cpp"
#endif

import winrt.Windows.System;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    RemoteConnectPage::RemoteConnectPage()
    {
        InitializeComponent();
    }

    void RemoteConnectPage::ConnectInput_KeyDown(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter && viewModel_.CanConnect())
        {
            args.Handled(true);
            viewModel_.RequestConnect();
        }
    }
}
