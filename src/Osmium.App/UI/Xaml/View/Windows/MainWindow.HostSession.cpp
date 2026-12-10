#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/MainWindow.xaml.h"

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Windowing;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrtplus.Microsoft.UI.Interop;
import Osmium.Core.ImmersiveWindowService;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using ::Osmium::Core::LocalizationService;

    event_token MainWindow::HostLockDisconnectRequested(
        winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler)
    {
        return m_hostLockDisconnectRequested.add(handler);
    }

    void MainWindow::HostLockDisconnectRequested(event_token const& token) noexcept
    {
        m_hostLockDisconnectRequested.remove(token);
    }

    void MainWindow::HostLockDisconnect_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (!m_hostWindowLocked || std::exchange(m_hostLockDisconnecting, true)) return;
        HostLockDisconnectButton().IsEnabled(false);
        m_hostLockDisconnectRequested(*this, winrt::box_value(winrt::hstring(m_hostLockSessionId)));
    }

    void MainWindow::EnterHostRemoteLock(std::wstring sessionId, std::wstring controllerName, bool viewOnly,
                                         std::chrono::steady_clock::time_point startedAt)
    {
        if (m_hostWindowLocked && m_hostLockSessionId == sessionId) return;
        if (m_hostWindowLocked) ExitHostRemoteLock();

        m_hostWindowLocked = true;
        m_hostLockDisconnecting = false;
        m_hostLockSessionId = std::move(sessionId);
        m_hostLockControllerName = std::move(controllerName);
        m_hostLockViewOnly = viewOnly;
        m_hostLockStartedAt = startedAt;

        RemoteLockOverlay().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
        AppTitleBar().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
        NavigationRoot().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
        HostLockDisconnectButton().IsEnabled(true);
        UpdateHostLockDisplay();

        try
        {
            const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(AppWindow().Id());
            ::Osmium::Core::SetCloseAndMinimizeBlocked(hwnd, true);
            if (const auto presenter = AppWindow().Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>())
            {
                presenter.IsMinimizable(false);
                presenter.SetBorderAndTitleBar(true, false);
            }
            ::Osmium::Core::SyncContentBridges(hwnd);
            AppWindow().Show();
            Activate();
        }
        catch (...)
        {
        }

        if (!m_hostLockTimer)
        {
            if (const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread())
            {
                m_hostLockTimer = dispatcher.CreateTimer();
                m_hostLockTimer.Interval(std::chrono::seconds(1));
                m_hostLockTimer.IsRepeating(true);
                m_hostLockTimer.Tick([weak = get_weak()](auto const&, auto const&)
                                     {
                                         if (auto self = weak.get(); self && self->m_hostWindowLocked)
                                             self->UpdateHostLockDisplay();
                                     });
            }
        }
        if (m_hostLockTimer) m_hostLockTimer.Start();
    }

    void MainWindow::ExitHostRemoteLock() noexcept
    {
        if (!m_hostWindowLocked) return;
        m_hostWindowLocked = false;
        m_hostLockDisconnecting = false;
        m_hostLockSessionId.clear();
        m_hostLockControllerName.clear();
        try
        {
            if (m_hostLockTimer) m_hostLockTimer.Stop();
        }
        catch (...)
        {
        }

        try
        {
            const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(AppWindow().Id());
            ::Osmium::Core::SetCloseAndMinimizeBlocked(hwnd, false);
            if (const auto presenter = AppWindow().Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>())
            {
                presenter.IsMinimizable(true);
                presenter.SetBorderAndTitleBar(true, true);
            }
            RemoteLockOverlay().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
            AppTitleBar().Visibility(ExtendsContentIntoTitleBar()
                                     ? winrt::Microsoft::UI::Xaml::Visibility::Visible
                                     : winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
            NavigationRoot().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
            ::Osmium::Core::SyncContentBridges(hwnd);
        }
        catch (...)
        {
        }
    }

    void MainWindow::UpdateHostLockDisplay()
    {
        RemoteLockTitleText().Text(winrt::hstring(LocalizationService::GetString(L"RemoteLock_Title")));
        RemoteLockControllerLabelText().Text(winrt::hstring(LocalizationService::GetString(L"RemoteLock_ControllerLabel")));
        RemoteLockControllerValueText().Text(winrt::hstring(m_hostLockControllerName));
        RemoteLockModeLabelText().Text(winrt::hstring(LocalizationService::GetString(L"RemoteLock_ModeLabel")));
        RemoteLockModeValueText().Text(winrt::hstring(LocalizationService::GetString(
            m_hostLockViewOnly ? L"RemoteLock_ModeViewOnly" : L"RemoteLock_ModeFull")));
        RemoteLockDurationLabelText().Text(winrt::hstring(LocalizationService::GetString(L"RemoteLock_DurationLabel")));
        HostLockDisconnectButton().Content(winrt::box_value(
            winrt::hstring(LocalizationService::GetString(L"RemoteLock_DisconnectBtn"))));
        const auto elapsed = std::max<std::int64_t>(0,
                                                    std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - m_hostLockStartedAt).count());
        const auto hours = elapsed / 3600;
        const auto minutes = (elapsed / 60) % 60;
        const auto seconds = elapsed % 60;
        const auto text = hours > 0
            ? std::format(L"{:02}:{:02}:{:02}", hours, minutes, seconds)
            : std::format(L"{:02}:{:02}", minutes, seconds);
        RemoteLockDurationValueText().Text(winrt::hstring(text));
    }
}
