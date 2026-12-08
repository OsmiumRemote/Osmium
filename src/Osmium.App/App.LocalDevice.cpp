module;

#include "XamlWorkaround.h"

module Osmium.App;

import Osmium.Core.ClipboardService;
import Osmium.Core.DeviceIdentity;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.SettingsService;
import Osmium.Core.ServiceAutoStart;
import Osmium.Core.SignalingClient;
import Osmium.Core.AccountService;
import Osmium.Core.AccountModels;

namespace winrt::Osmium::implementation
{
    void App::CopyDeviceId()
    {
        if (!::Osmium::Core::ClipboardService::WriteText(m_deviceId))
            ShowErrorDialog(L"Could not write the device ID to the clipboard.");
    }

    void App::HandleLocalDeviceAction(hstring const& action)
    {
        if (m_exiting) return;
        if (action == L"RenameLocalAccount") { RenameLocalAccountDevice(); return; }
        if (action == L"ReconnectLocal") { ReconnectLocalDevice(); return; }
        if (action == L"InstallService") { RunServiceInstaller(true); return; }
        if (action == L"RemoteConnect" || action == L"Settings" || action == L"Gamepad")
        {
            m_window.NavigateTo(action);
            return;
        }
        if (action == L"DisconnectHost" || action == L"BlacklistHost")
        {
            StopLocalHost(action == L"BlacklistHost");
            return;
        }
        if ((m_remoteSessions && m_remoteSessions->IsHostStreaming()) || ::Osmium::Core::IsServiceHostStreaming()) return;
        if (action == L"CopyShare")
        {
            if (!m_overviewViewModel.CanShareCredentials()) return;
            const std::array values{ std::wstring(m_overviewViewModel.DeviceId()), std::wstring(m_overviewViewModel.AccessCode()) };
            if (!::Osmium::Core::ClipboardService::WriteText(::Osmium::Core::LocalizationService::Format(L"Assist_ShareClipboardFmt", values)))
                ShowErrorDialog(L"Could not write the invitation to the clipboard.");
            return;
        }
        if (action == L"RegenerateCode")
        {
            if (m_overviewViewModel.CanShareCredentials()) RegenerateAccessCode();
            return;
        }

        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            auto preferences = settings.ReadSettings();
            if (action == L"ToggleAllowRemote") preferences.AllowRemoteControl = !preferences.AllowRemoteControl;
            else if (action == L"ToggleHostInput") preferences.HostAllowInputControl = !preferences.HostAllowInputControl;
            else if (action == L"ToggleHostAudio") preferences.HostCaptureAudio = !preferences.HostCaptureAudio;
            else if (action == L"ToggleApproval") preferences.RequireApprovalDialog = !preferences.RequireApprovalDialog;
            else if (action == L"TemporaryCode" || action == L"ConfirmCode" || action == L"FixedCode")
            {
                const auto profile = settings.ReadLocalProfile();
                const bool useFixedCode = action == L"FixedCode";
                if (useFixedCode && profile.fixedAccessCode.empty())
                {
                    m_window.NavigateTo(L"Settings");
                    return;
                }
                settings.SaveAccessCodeSettings(profile.fixedAccessCode, useFixedCode, profile.refreshPolicy);
                preferences.RequireApprovalDialog = action == L"ConfirmCode";
            }
            else return;
            settings.SaveSettings(preferences);
            if (m_remoteSessions) m_remoteSessions->UpdateProfile(settings.ReadLocalProfile());
            Refresh();
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
        catch (std::exception const& error)
        {
            ShowErrorDialog(winrt::to_hstring(error.what()));
        }
    }

    namespace
    {
        std::optional<::Osmium::Core::AccountDevice> ReadLocalAccountDevice(::Osmium::Core::AccountService const& account, std::wstring_view deviceId)
        {
            const auto devices = account.Devices();
            const auto found = std::ranges::find_if(devices, [&](auto const& device)
            {
                return device.deviceId == deviceId;
            });
            return found == devices.end() ? std::nullopt : std::optional{*found};
        }

        bool CanBlacklistController(::Osmium::Core::AccountService const& account, ::Osmium::Core::AccountDevice const& local,
                                    ::Osmium::Core::ActiveHostSession const& session)
        {
            return account.IsLoggedIn() && !account.IsLocked() && local.isBeingControlled &&
                !session.SameAccount && local.activeSessionId == session.Id &&
                !local.controllerUserId.empty() && local.controllerUserId != account.UserId() &&
                ::Osmium::Core::DeviceIdentity::NormalizeDeviceId(local.controllerDeviceId) ==
                ::Osmium::Core::DeviceIdentity::NormalizeDeviceId(session.ClientDeviceId);
        }
    }

    void App::RefreshHomeHostPresentation()
    {
        using ::Osmium::Core::LocalizationService;
        const auto session = m_remoteSessions ? m_remoteSessions->ReadActiveHostSession() : std::nullopt;
        const bool serviceStreaming = ::Osmium::Core::IsServiceHostStreaming();
        std::wstring headline = LocalizationService::GetString(L"Home_HostControllingOverlay");
        std::wstring detail, duration;
        bool canBlacklist{};
        if (session)
        {
            auto name = session->ClientName.empty() ? ::Osmium::Core::DeviceIdentity::FormatDeviceId(session->ClientDeviceId) : session->ClientName;
            auto localName = std::wstring(m_overviewViewModel.EffectiveDeviceName());
            if (m_account && m_account->IsLoggedIn() && !m_quickLaunchSigningOut)
            {
                if (session->SameAccount)
                {
                    for (auto const& device : m_account->Devices())
                        if (device.deviceId == session->ClientDeviceId && !device.deviceName.empty()) { name = device.deviceName; break; }
                }
                if (const auto local = ReadLocalAccountDevice(*m_account, m_deviceId);
                    local && local->isBeingControlled && local->activeSessionId == session->Id)
                {
                    canBlacklist = CanBlacklistController(*m_account, *local, *session);
                    if (!session->SameAccount && !local->controllerUserName.empty()) name = local->controllerUserName;
                }
            }
            const std::array args{name, localName};
            headline = LocalizationService::Format(L"Session_WhoControllingWhomFmt", args);
            detail = name + L" · " + ::Osmium::Core::DeviceIdentity::FormatDeviceId(session->ClientDeviceId);
            const auto seconds = std::max<int64_t>(0, std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - session->StartedAt).count());
            duration = seconds >= 3600 ? std::format(L"{:02}:{:02}:{:02}", seconds / 3600, seconds / 60 % 60, seconds % 60) :
                std::format(L"{:02}:{:02}", seconds / 60, seconds % 60);
        }
        else if (serviceStreaming)
            detail = LocalizationService::GetString(L"Home_ServiceHostActive");

        m_overviewViewModel.UpdateHostPresentation(headline, detail, duration, !m_homeHostActionBusy && (session.has_value() || serviceStreaming),
            !m_homeHostActionBusy && canBlacklist);
    }

    winrt::fire_and_forget App::StopLocalHost(bool blacklist)
    {
        auto lifetime = get_strong();
        if (m_exiting || m_homeHostActionBusy) co_return;
        const auto session = m_remoteSessions ? m_remoteSessions->ReadActiveHostSession() : std::nullopt;
        if (!session)
        {
            if (!blacklist && ::Osmium::Core::IsServiceHostStreaming()) ::Osmium::Core::SignalServiceHostYield(true);
            co_return;
        }
        if (blacklist)
        {
            if (!m_account || m_quickLaunchSigningOut) co_return;
            const auto local = ReadLocalAccountDevice(*m_account, m_deviceId);
            if (!local || !CanBlacklistController(*m_account, *local, *session)) co_return;
        }
        m_homeHostActionBusy = true;
        RefreshHomeHostPresentation();
        bool ok{};
        if (blacklist)
        {
            // Reuse the account-verified signaling operation. Do not send it if the session has already changed.
            try
            {
                if (const auto current = m_remoteSessions->ReadActiveHostSession(); current && current->Id == session->Id)
                    ok = m_remoteSessions->BlacklistControllerOnDevice(m_deviceId);
            }
            catch (...) {}
        }
        else
        {
            const winrt::apartment_context uiThread;
            co_await winrt::resume_background();
            try { m_remoteSessions->StopHostSessionById(session->Id); ok = true; }
            catch (...) {}
            co_await uiThread;
        }
        m_homeHostActionBusy = false;
        if (m_exiting) co_return;
        if (!ok) ShowErrorDialog(::Osmium::Core::LocalizationService::GetString(L"Home_HostActionFailed"));
        RefreshHomeHostPresentation();
        if (blacklist) RefreshAccountDevices();
    }

    void App::RefreshHomeActions()
    {
        if (m_exiting || !m_overviewViewModel) return;
        const auto now = std::chrono::steady_clock::now();
        if (m_engine && now >= m_homeNextServiceCheck)
        {
            m_homeNextServiceCheck = now + std::chrono::seconds(5);
            try { m_homeServiceReady = m_engine->IsSystemServiceRunning(); }
            catch (...) { m_homeServiceReady = false; }
        }
        const bool account = m_account && m_account->IsLoggedIn() && !m_quickLaunchSigningOut;
        const bool busy = (m_remoteSessions && m_remoteSessions->HasActiveSessions()) || ::Osmium::Core::IsServiceHostStreaming();
        m_overviewViewModel.UpdateHomeActions(m_homeServiceReady, m_serviceInstallerBusy || busy, account,
            account && !m_account->IsLocked() && !busy && !m_homeRenameBusy && !m_deviceId.empty(),
            m_settingsModel.RequireApprovalDialog, m_signaling && !busy && !m_homeReconnectBusy && !m_remoteConnectViewModel.IsConnecting());
    }

    winrt::fire_and_forget App::RenameLocalAccountDevice()
    {
        auto lifetime = get_strong();
        RefreshHomeActions();
        if (!m_overviewViewModel.CanRenameDevice()) co_return;
        using namespace Microsoft::UI::Xaml;
        using namespace Microsoft::UI::Xaml::Controls;
        using ::Osmium::Core::LocalizationService;
        const auto root = m_window.Content().as<FrameworkElement>().XamlRoot();
        if (!root) co_return;
        const auto id = std::wstring(m_deviceId);
        const auto userId = m_account->UserId();
        std::wstring original(m_overviewViewModel.DeviceName()), custom;
        for (auto const& device : m_account->Devices())
        {
            if (device.deviceId != id) continue;
            if (!device.rawDeviceName.empty()) original = device.rawDeviceName;
            custom = device.customName;
            break;
        }
        m_homeRenameBusy = true;
        RefreshHomeActions();
        try
        {
            TextBox name;
            name.Header(box_value(hstring(LocalizationService::GetString(L"Set_DeviceRenameHeader"))));
            name.PlaceholderText(original);
            name.Text(custom);
            name.MaxLength(24);
            TextBlock hint;
            const std::array args{original};
            hint.Text(LocalizationService::Format(L"Set_DeviceRenameHintFmt", args));
            hint.TextWrapping(TextWrapping::Wrap);
            StackPanel panel;
            panel.Spacing(10);
            panel.Children().Append(name);
            panel.Children().Append(hint);
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.RequestedTheme(m_window.Content().as<FrameworkElement>().ActualTheme());
            dialog.Title(box_value(hstring(LocalizationService::GetString(L"Set_DeviceRenameTitle"))));
            dialog.Content(panel);
            dialog.PrimaryButtonText(LocalizationService::GetString(L"Acc_SaveBtn"));
            if (!custom.empty()) dialog.SecondaryButtonText(LocalizationService::GetString(L"Set_DeviceClearRenameBtn"));
            dialog.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
            dialog.DefaultButton(ContentDialogButton::Primary);
            const auto choice = co_await dialog.ShowAsync();
            const auto current = [&]
            {
                return !m_exiting && !m_quickLaunchSigningOut && m_account->IsLoggedIn() && !m_account->IsLocked() &&
                    m_account->UserId() == userId && m_deviceId == id &&
                    (!m_remoteSessions || !m_remoteSessions->HasActiveSessions()) && !::Osmium::Core::IsServiceHostStreaming();
            };
            if ((choice == ContentDialogResult::Primary || choice == ContentDialogResult::Secondary) && current())
            {
                const std::wstring next = choice == ContentDialogResult::Secondary ? std::wstring{} : std::wstring(name.Text());
                const winrt::apartment_context uiThread;
                int error = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                bool ok{};
                co_await winrt::resume_background();
                try
                {
                    const auto result = m_account->RenameDevice(id, next);
                    ok = result.ok;
                    error = result.code;
                }
                catch (...) {}
                co_await uiThread;
                if (current())
                {
                    if (ok)
                    {
                        ApplyAccountDeviceList(m_account->Devices());
                        RefreshAccountDevices();
                    }
                    else ShowErrorDialog(AccountError(error, LocalizationService::GetString(L"Set_DeviceRenameTitle") + L": "));
                }
            }
        }
        catch (...) { if (!m_exiting) ShowErrorDialog(LocalizationService::GetString(L"Home_RenameFailed")); }
        m_homeRenameBusy = false;
        RefreshHomeActions();
    }

    void App::ReconnectLocalDevice()
    {
        RefreshHomeActions();
        if (!m_overviewViewModel.CanReconnect()) return;
        m_homeReconnectBusy = true;
        RefreshHomeActions();
        try
        {
            const ::Osmium::Core::SettingsService service(::Osmium::Core::ExecutableDirectory());
            m_signaling->Start(service, m_account ? m_account->CurrentLtoken() : std::wstring{});
        }
        catch (...) { ShowErrorDialog(::Osmium::Core::LocalizationService::GetString(L"Home_ReconnectFailed")); }
        m_homeReconnectBusy = false;
        RefreshHomeActions();
    }

    void App::UpdateLocalDeviceCard(::Osmium::Core::LocalProfile const& profile)
    {
        const bool hasFixedCode = profile.useFixedAccessCode && !profile.fixedAccessCode.empty();
        m_overviewViewModel.DeviceId(::Osmium::Core::DeviceIdentity::FormatDeviceId(profile.deviceId));
        m_overviewViewModel.AccessCode(hasFixedCode ? profile.fixedAccessCode : profile.temporaryAccessCode);
        m_overviewViewModel.UpdateHostControls(profile.allowRemoteControl, profile.hostAllowInputControl, profile.hostCaptureAudio,
            hasFixedCode ? 2 : profile.requireApprovalDialog ? 1 : 0);
    }

    void App::RegenerateAccessCode()
    {
        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            settings.RegenerateTemporaryAccessCode();
            Refresh();
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }

    void App::SaveDeviceName()
    {
        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            settings.SaveDeviceName(m_overviewViewModel.DeviceName());
            Refresh();
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }
}
