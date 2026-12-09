#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/LanDevicesPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/LanDevicesPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/LanDevicesPage.g.cpp")
#include "UI/Xaml/View/Pages/LanDevicesPage.g.cpp"
#endif

import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using ::Osmium::Core::LocalizationService;

    LanDevicesPage::LanDevicesPage()
    {
        InitializeComponent();
    }

    void LanDevicesPage::Refresh_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        static_cast<void>(m_viewModel.RefreshAsync());
    }

    void LanDevicesPage::Connect_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        static_cast<void>(m_viewModel.ConnectAsync());
    }

    void LanDevicesPage::ApplyPort_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        m_viewModel.ApplyLanPort();
    }

    void LanDevicesPage::OpenPairing_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        m_viewModel.OpenPairingWindow();
    }

    void LanDevicesPage::Probe_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        static_cast<void>(m_viewModel.ProbeAsync());
    }

    winrt::fire_and_forget LanDevicesPage::Pair_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        const auto lifetime = get_strong();
        try
        {
            const auto prompt = co_await m_viewModel.BeginPairingAsync();
            if (prompt.empty()) co_return;

            Microsoft::UI::Xaml::Controls::ContentDialog dialog;
            Microsoft::UI::Xaml::Controls::TextBlock content;
            content.Text(prompt);
            content.TextWrapping(Microsoft::UI::Xaml::TextWrapping::Wrap);
            dialog.XamlRoot(XamlRoot());
            dialog.Title(box_value(hstring(LocalizationService::GetString(L"Lan_PairTitle"))));
            dialog.Content(content);
            dialog.PrimaryButtonText(LocalizationService::GetString(L"Lan_MatchingCodes"));
            dialog.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
            dialog.DefaultButton(Microsoft::UI::Xaml::Controls::ContentDialogButton::Close);
            const auto result = co_await dialog.ShowAsync();
            co_await m_viewModel.CompletePairingAsync(result == Microsoft::UI::Xaml::Controls::ContentDialogResult::Primary);
        }
        catch (...)
        {
            m_viewModel.CancelRefresh();
        }
    }
}
