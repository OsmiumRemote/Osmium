#pragma once

import winrt.Osmium.ViewModels;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/LanDevicesPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct LanDevicesPage : LanDevicesPageT<LanDevicesPage>
    {
        LanDevicesPage();
        winrt::Osmium::ViewModels::LanDevicesViewModel ViewModel() const
        {
            return m_viewModel;
        }
        void Refresh_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Connect_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ApplyPort_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OpenPairing_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Probe_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Forget_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Revoke_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        winrt::fire_and_forget Pair_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        winrt::Windows::Foundation::IAsyncAction ConfirmForgetAsync(bool controller);
        winrt::Osmium::ViewModels::LanDevicesViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct LanDevicesPage : LanDevicesPageT<LanDevicesPage, implementation::LanDevicesPage>
    {
    };
}
