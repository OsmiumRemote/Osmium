#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/QuickLaunchPage.xaml.h"
#if __has_include("UI/Xaml/View/Pages/QuickLaunchPage.g.cpp")
#include "UI/Xaml/View/Pages/QuickLaunchPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    QuickLaunchPage::QuickLaunchPage()
    {
        InitializeComponent();
    }
}
