module;

#include "XamlWorkaround.h"

module Osmium.App;

import Osmium.Core.ClipboardService;
import Osmium.Core.DeviceIdentity;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.SettingsService;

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
        if (m_remoteSessions && m_remoteSessions->IsHostStreaming()) return;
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
