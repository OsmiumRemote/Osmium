#include "UI/Xaml/View/Pages/SettingsPage.xaml.h"
#if __has_include("UI/Xaml/View/Pages/SettingsPage.g.cpp")
#include "UI/Xaml/View/Pages/SettingsPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    SettingsPage::SettingsPage()
    {
        InitializeComponent();
    }
}
