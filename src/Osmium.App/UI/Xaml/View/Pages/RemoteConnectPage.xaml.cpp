#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/RemoteConnectPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/RemoteConnectPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/RemoteConnectPage.g.cpp")
#include "UI/Xaml/View/Pages/RemoteConnectPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    RemoteConnectPage::RemoteConnectPage()
    {
        InitializeComponent();
    }
}
