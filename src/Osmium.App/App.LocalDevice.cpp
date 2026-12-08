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
        if (action == L"DisconnectHost")
        {
            if (m_remoteSessions) m_remoteSessions->StopHostSessions();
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
