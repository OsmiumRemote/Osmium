#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/RemoteConnectPage.xaml.h"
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
