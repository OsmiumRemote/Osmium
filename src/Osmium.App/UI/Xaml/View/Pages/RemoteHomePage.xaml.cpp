#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/RemoteHomePage.xaml.h"
#if __has_include("UI/Xaml/View/Pages/RemoteHomePage.g.cpp")
#include "UI/Xaml/View/Pages/RemoteHomePage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    RemoteHomePage::RemoteHomePage()
    {
        InitializeComponent();
        profileToolTip_.Enable(profile_());
        statusToolTip_.Enable(status_());
    }
}
