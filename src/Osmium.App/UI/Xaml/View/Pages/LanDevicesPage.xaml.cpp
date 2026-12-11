#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/LanDevicesPage.xaml.h"
#include "ViewModels/LanDevicesViewModel.h"
#include "Generated Files/UI/Xaml/View/Pages/LanDevicesPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/LanDevicesPage.g.cpp")
#include "UI/Xaml/View/Pages/LanDevicesPage.g.cpp"
#endif

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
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

    void LanDevicesPage::Cancel_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        m_viewModel.CancelRefresh();
    }

    void LanDevicesPage::BackToDevices_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        winrt::get_self<winrt::Osmium::ViewModels::implementation::LanDevicesViewModel>(m_viewModel)->LeavePeerDetails();
    }

    void LanDevicesPage::PeerAction_Click(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
    {
        if (m_viewModel.CanConnect()) Connect_Click(sender, args);
        else if (m_viewModel.CanPair()) Pair_Click(sender, args);
    }

    winrt::Windows::Foundation::IAsyncAction LanDevicesPage::ConfirmForgetAsync(bool controller)
    {
        const auto lifetime = get_strong();
        if (!XamlRoot() || (controller ? !m_viewModel.CanRevoke() : !m_viewModel.CanForget())) co_return;
        const auto selectedName = controller ? m_viewModel.SelectedControllerName() : m_viewModel.SelectedPeerName();
        const std::wstring name(selectedName.c_str(), selectedName.size());
        if (name.empty()) co_return;

        const std::array arguments{ name };
        Microsoft::UI::Xaml::Controls::ContentDialog dialog;
        dialog.XamlRoot(XamlRoot());
        dialog.Title(box_value(hstring(LocalizationService::GetString(L"Lan_Forget"))));
        dialog.Content(box_value(hstring(LocalizationService::Format(L"Lan_ForgetPromptFmt", arguments))));
        dialog.ContentTemplate(Application::Current().Resources().Lookup(box_value(hstring(L"OsmiumDialogMessageTemplate")))
                                   .as<Microsoft::UI::Xaml::DataTemplate>());
        dialog.PrimaryButtonText(LocalizationService::GetString(controller ? L"Lan_Revoke" : L"Lan_Forget"));
        dialog.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
        dialog.DefaultButton(Microsoft::UI::Xaml::Controls::ContentDialogButton::Close);
        if (co_await dialog.ShowAsync() == Microsoft::UI::Xaml::Controls::ContentDialogResult::Primary)
            co_await m_viewModel.ForgetSelectedAsync(controller);
    }

    winrt::Windows::Foundation::IAsyncOperation<Microsoft::UI::Xaml::Controls::ContentDialogResult>
        LanDevicesPage::ShowPairingPromptAsync(hstring const& message, std::stop_token cancellation,
                                               std::chrono::steady_clock::time_point deadline)
    {
        const auto lifetime = get_strong();
        using namespace Microsoft::UI::Xaml::Controls;
        if (!XamlRoot() || cancellation.stop_requested() || std::chrono::steady_clock::now() >= deadline)
            co_return ContentDialogResult::None;

        ContentDialog dialog;
        dialog.XamlRoot(XamlRoot());
        dialog.Title(box_value(hstring(LocalizationService::GetString(L"Lan_PairTitle"))));
        dialog.Content(box_value(message));
        dialog.ContentTemplate(Application::Current().Resources().Lookup(box_value(hstring(L"OsmiumDialogMessageTemplate")))
                                   .as<Microsoft::UI::Xaml::DataTemplate>());
        dialog.PrimaryButtonText(hstring(LocalizationService::GetString(L"Lan_MatchingCodes")));
        dialog.CloseButtonText(hstring(LocalizationService::GetString(L"Dialog_Cancel")));
        dialog.DefaultButton(ContentDialogButton::Close);

        const auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        if (!dispatcher) co_return ContentDialogResult::None;
        auto timeout = dispatcher.CreateTimer();
        const auto interval = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (interval <= std::chrono::milliseconds::zero()) co_return ContentDialogResult::None;
        timeout.Interval(interval);
        timeout.IsRepeating(false);
        timeout.Tick([dialog](auto const&, auto const&)
                     {
                         try
                         {
                             dialog.Hide();
                         }
                         catch (...)
                         {
                         }
                     });
        timeout.Start();

        auto operation = dialog.ShowAsync();
        std::stop_callback cancel(cancellation, [dispatcher, dialog]
                                  {
                                      dispatcher.TryEnqueue([dialog]
                                                            {
                                                                try
                                                                {
                                                                    dialog.Hide();
                                                                }
                                                                catch (...)
                                                                {
                                                                }
                                                            });
                                  });
        if (cancellation.stop_requested())
            dispatcher.TryEnqueue([dialog]
                                  {
                                      try
                                      {
                                          dialog.Hide();
                                      }
                                      catch (...)
                                      {
                                      }
                                  });

        ContentDialogResult result{};
        try
        {
            result = co_await operation;
        }
        catch (...)
        {
            timeout.Stop();
            co_return ContentDialogResult::None;
        }
        timeout.Stop();
        co_return cancellation.stop_requested() || std::chrono::steady_clock::now() >= deadline
            ? ContentDialogResult::None : result;
    }

    winrt::fire_and_forget LanDevicesPage::Pair_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        const auto lifetime = get_strong();
        try
        {
            const auto prompt = co_await m_viewModel.BeginPairingAsync();
            if (prompt.empty()) co_return;
            auto* viewModel = winrt::get_self<winrt::Osmium::ViewModels::implementation::LanDevicesViewModel>(m_viewModel);
            const auto cancellation = viewModel->PairingCancellation();
            const auto result = co_await ShowPairingPromptAsync(prompt, cancellation, viewModel->PairingDeadline());
            co_await m_viewModel.CompletePairingAsync(
                result == Microsoft::UI::Xaml::Controls::ContentDialogResult::Primary && !cancellation.stop_requested());
        }
        catch (...)
        {
            m_viewModel.CancelRefresh();
        }
    }
}
