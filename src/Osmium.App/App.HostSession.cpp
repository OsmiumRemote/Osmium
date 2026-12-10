module;

#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/MainWindow.xaml.h"
#include "UI/Shell/NotifyIconXamlHostWindow.xaml.h"

module Osmium.App;

import std;
import winrt_base;
import winrtplus_coroutine;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Windowing;
import winrtplus.Microsoft.UI.Interop;
import winrt.Osmium.UI.Xaml.View.Windows;
import winrt.Osmium.UI.Shell;
import Osmium.Core.DeviceIdentity;
import Osmium.Core.LocalizationService;
import Osmium.Core.RemoteSessionCoordinator;

namespace winrt::Osmium::implementation
{
    winrt::fire_and_forget App::ShowDriverActionApproval(std::wstring clientName, bool install,
                                                         std::stop_token cancellation,
                                                         std::shared_ptr<std::promise<bool>> result)
    {
        if (cancellation.stop_requested())
        {
            try
            {
                result->set_value(false);
            }
            catch (...)
            {
            }
            co_return;
        }

        auto self = get_strong();
        bool accepted{};
        try
        {
            const auto action = ::Osmium::Core::LocalizationService::GetString(
                install ? L"Dialog_DriverActionInstall" : L"Dialog_DriverActionUninstall");
            const std::array arguments{ clientName, action };
            const auto message = ::Osmium::Core::LocalizationService::Format(L"Dialog_DriverConfirmBodyFmt", arguments);
            const auto title = ::Osmium::Core::LocalizationService::GetString(L"Dialog_DriverConfirmTitle");
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
            auto* window = winrt::get_self<winrt::Osmium::UI::Xaml::View::Windows::implementation::MainWindow>(self->m_window);
            accepted = co_await window->ConfirmDriverActionAsync(hstring(title), hstring(message), cancellation, deadline);
        }
        catch (...)
        {
        }
        try
        {
            result->set_value(accepted && !cancellation.stop_requested());
        }
        catch (...)
        {
        }
    }

    void App::ConfigureHostDriverApproval()
    {
        if (!m_remoteSessions) return;
        const auto dispatcher = m_window.DispatcherQueue();
        m_remoteSessions->SetDriverApprovalHandler([weak = get_weak(), dispatcher](
            std::wstring const& clientName, bool install, std::stop_token cancellation)
            {
                if (!dispatcher || cancellation.stop_requested()) return false;
                std::stop_source approval;
                std::stop_callback cancelRequest(cancellation, [&approval]
                                                 {
                                                     approval.request_stop();
                                                 });
                auto result = std::make_shared<std::promise<bool>>();
                auto future = result->get_future();
                const auto approvalToken = approval.get_token();
                if (!dispatcher.TryEnqueue([weak, clientName, install, approvalToken, result]
                                           {
                                               if (auto app = weak.get())
                                                   app->ShowDriverActionApproval(clientName, install, approvalToken, result);
                                               else try
                                               {
                                                   result->set_value(false);
                                               }
                                               catch (...)
                                               {
                                               }
                                           })) return false;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
                while (future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready)
                {
                    if (cancellation.stop_requested() || std::chrono::steady_clock::now() >= deadline)
                    {
                        approval.request_stop();
                        return false;
                    }
                }
                return future.get() && !cancellation.stop_requested();
            });
    }

    void App::ApplyUiDisplayMode()
    {
        if (!m_window) return;
        try
        {
            const auto appWindow = m_window.AppWindow();
            if (m_settingsModel.UiDisplayMode == ::Osmium::Core::UiWindowDisplayMode::Fullscreen)
            {
                appWindow.SetPresenter(winrt::Microsoft::UI::Windowing::AppWindowPresenterKind::FullScreen);
                return;
            }

            appWindow.SetPresenter(winrt::Microsoft::UI::Windowing::AppWindowPresenterKind::Overlapped);
            if (const auto presenter = appWindow.Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>())
            {
                if (m_settingsModel.UiDisplayMode == ::Osmium::Core::UiWindowDisplayMode::Maximized) presenter.Maximize();
                else presenter.Restore();
            }
        }
        catch (...)
        {
            if (m_logging) m_logging->Warn("Could not apply the configured main-window display mode");
        }
    }

    void App::BindHostSessionUi()
    {
        if (!m_window) return;
        auto* window = winrt::get_self<winrt::Osmium::UI::Xaml::View::Windows::implementation::MainWindow>(m_window);
        window->HostLockDisconnectRequested([weak = get_weak()](auto const&, auto const& args)
                                            {
                                                if (auto app = weak.get(); app && app->m_remoteSessions)
                                                {
                                                    const auto id = winrt::unbox_value<winrt::hstring>(args);
                                                    app->StopHostSessionFromUi(std::wstring(id.c_str(), id.size()));
                                                }
                                            });
    }

    winrt::fire_and_forget App::StopHostSessionFromUi(std::wstring sessionId)
    {
        auto self = get_strong();
        co_await winrt::resume_background();
        try
        {
            if (self->m_remoteSessions) self->m_remoteSessions->StopHostSessionById(sessionId);
        }
        catch (std::exception const& error)
        {
            if (self->m_logging) self->m_logging->Warn(std::string("Could not stop the remote host session: ") + error.what());
        }
        catch (...)
        {
            if (self->m_logging) self->m_logging->Warn("Could not stop the remote host session");
        }
    }

    void App::UpdateHostSessionUi()
    {
        if (m_exiting || !m_window || !m_remoteSessions) return;
        const auto active = m_remoteSessions->ReadActiveHostSession();
        auto* window = winrt::get_self<winrt::Osmium::UI::Xaml::View::Windows::implementation::MainWindow>(m_window);
        if (!active)
        {
            if (m_hostUiSessionId.empty()) return;
            window->ExitHostRemoteLock();
            m_hostUiSessionId.clear();
            if (m_taskbarFlash)
            {
                const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(m_window.AppWindow().Id());
                m_taskbarFlash->Clear(reinterpret_cast<std::uintptr_t>(hwnd));
            }
            return;
        }
        if (m_hostUiSessionId == active->Id) return;
        if (!m_hostUiSessionId.empty()) window->ExitHostRemoteLock();
        m_hostUiSessionId = active->Id;

        const auto formattedId = ::Osmium::Core::DeviceIdentity::FormatDeviceId(active->ClientDeviceId);
        auto controllerName = active->ClientName;
        if (controllerName.empty()) controllerName = formattedId;
        auto lockControllerName = controllerName;
        if (!formattedId.empty() && lockControllerName != formattedId)
            lockControllerName += L" (" + formattedId + L")";
        if (m_settingsModel.HostLockWindowDuringRemote)
        {
            window->EnterHostRemoteLock(active->Id, std::move(lockControllerName), active->ViewOnly, active->StartedAt);
        }
        else if (m_settingsModel.HostPopupWindowOnConnect &&
                 (!m_settingsModel.HostPopupWindowOnlyNonSameAccount || !active->SameAccount) &&
                 (!m_quickLaunchHost || !m_quickLaunchHost->HasActiveSessionGuard()))
        {
            m_window.NavigateTo(L"Overview");
            m_window.AppWindow().Show();
            m_window.Activate();
        }

        if (m_settingsModel.HostNotifyOnConnect && m_trayIcon)
        {
            const auto title = ::Osmium::Core::LocalizationService::GetString(L"Host_AlertConnectedTitle");
            const std::array values{ controllerName };
            const auto message = ::Osmium::Core::LocalizationService::Format(L"Host_AlertConnectedBodyFmt", values);
            using TrayHost = winrt::Osmium::UI::Shell::implementation::NotifyIconXamlHostWindow;
            try
            {
                winrt::get_self<TrayHost>(m_trayIcon)->ShowNotification(winrt::hstring(title), winrt::hstring(message));
            }
            catch (winrt::hresult_error const& error)
            {
                if (m_logging) m_logging->Warn("Could not show the host connection notification: " + winrt::to_string(error.message()));
            }
        }

        if (m_settingsModel.HostFlashTaskbarOnConnect && m_taskbarFlash)
        {
            const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(m_window.AppWindow().Id());
            m_taskbarFlash->SetSolidRed(reinterpret_cast<std::uintptr_t>(hwnd));
        }
    }

    void App::ResetHostSessionUi()
    {
        if (!m_window) return;
        winrt::get_self<winrt::Osmium::UI::Xaml::View::Windows::implementation::MainWindow>(m_window)
            ->ExitHostRemoteLock();
        m_hostUiSessionId.clear();
        if (m_taskbarFlash)
        {
            const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(m_window.AppWindow().Id());
            m_taskbarFlash->Clear(reinterpret_cast<std::uintptr_t>(hwnd));
        }
    }
}
