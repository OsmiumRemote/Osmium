#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/LanDevicesPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/LanDevicesPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/LanDevicesPage.g.cpp")
#include "UI/Xaml/View/Pages/LanDevicesPage.g.cpp"
#endif

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using ::Osmium::Core::LocalizationService;

    LanDevicesPage::LanDevicesPage()
    {
        LanDevicesPageT::InitializeComponent();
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

    void LanDevicesPage::Forget_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        static_cast<void>(ConfirmForgetAsync(false));
    }

    void LanDevicesPage::Revoke_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        static_cast<void>(ConfirmForgetAsync(true));
    }

    winrt::Windows::Foundation::IAsyncAction LanDevicesPage::ConfirmForgetAsync(bool controller)
    {
        const auto lifetime = get_strong();
        if (!XamlRoot() || (controller ? !m_viewModel.CanRevoke() : !m_viewModel.CanForget())) co_return;
        const auto selectedName = controller ? m_viewModel.SelectedControllerName() : m_viewModel.SelectedPeerName();
        const std::wstring name(selectedName.c_str(), selectedName.size());
        if (name.empty()) co_return;

        const std::array arguments{ name };
        Microsoft::UI::Xaml::Controls::TextBlock content;
        content.Text(hstring(LocalizationService::Format(L"Lan_ForgetPromptFmt", arguments)));
        content.TextWrapping(Microsoft::UI::Xaml::TextWrapping::Wrap);
        Microsoft::UI::Xaml::Controls::ContentDialog dialog;
        dialog.XamlRoot(XamlRoot());
        dialog.Title(box_value(hstring(LocalizationService::GetString(L"Lan_Forget"))));
        dialog.Content(content);
        dialog.PrimaryButtonText(LocalizationService::GetString(controller ? L"Lan_Revoke" : L"Lan_Forget"));
        dialog.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
        dialog.DefaultButton(Microsoft::UI::Xaml::Controls::ContentDialogButton::Close);
        if (co_await dialog.ShowAsync() == Microsoft::UI::Xaml::Controls::ContentDialogResult::Primary)
            co_await m_viewModel.ForgetSelectedAsync(controller);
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
