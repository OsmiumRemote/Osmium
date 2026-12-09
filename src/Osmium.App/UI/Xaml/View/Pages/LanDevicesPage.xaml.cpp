#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/LanDevicesPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/LanDevicesPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/LanDevicesPage.g.cpp")
#include "UI/Xaml/View/Pages/LanDevicesPage.g.cpp"
#endif

import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    LanDevicesPage::LanDevicesPage()
    {
        InitializeComponent();
    }

    void LanDevicesPage::Refresh_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        static_cast<void>(m_viewModel.RefreshAsync());
    }
}
