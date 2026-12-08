#include "XamlWorkaround.h"
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#include "UI/Xaml/View/Pages/AccountPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/AccountPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/AccountPage.g.cpp")
#include "UI/Xaml/View/Pages/AccountPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    AccountPage::AccountPage()
    {
        InitializeComponent();
        accountStatusToolTip_.Enable(accountStatus_());
    }
}
