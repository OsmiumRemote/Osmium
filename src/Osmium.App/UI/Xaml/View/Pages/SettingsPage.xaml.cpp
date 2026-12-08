#include "XamlWorkaround.h"
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#include "UI/Xaml/View/Pages/SettingsPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/SettingsPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/SettingsPage.g.cpp")
#include "UI/Xaml/View/Pages/SettingsPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    SettingsPage::SettingsPage()
    {
        InitializeComponent();
        updateStatusToolTip_.Enable(updateStatus_());
        logStatusToolTip_.Enable(logStatus_());
        wakeResultToolTip_.Enable(wakeResult_());
    }
}
