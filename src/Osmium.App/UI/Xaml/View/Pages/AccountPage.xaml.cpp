#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/AccountPage.xaml.h"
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
