#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/PortMappingPage.xaml.h"
#if __has_include("UI/Xaml/View/Pages/PortMappingPage.g.cpp")
#include "UI/Xaml/View/Pages/PortMappingPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    PortMappingPage::PortMappingPage()
    {
        InitializeComponent();
    }
}
