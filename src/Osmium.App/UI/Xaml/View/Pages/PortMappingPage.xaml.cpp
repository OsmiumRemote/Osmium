#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/PortMappingPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/PortMappingPage.xaml.g.hpp"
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
