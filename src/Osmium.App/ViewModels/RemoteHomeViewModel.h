#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/RemoteHomeViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteHomeViewModel : RemoteHomeViewModelT<RemoteHomeViewModel>
    {
        RemoteHomeViewModel() = default;
        hstring ProfileText() const { return m_profileText; }
        void ProfileText(hstring const& value);
        hstring EffectiveDeviceName() const { return m_effectiveDeviceName.empty() ? m_deviceName : m_effectiveDeviceName; }
        void EffectiveDeviceName(hstring const& value);
        hstring DeviceName() const { return m_deviceName; }
        void DeviceName(hstring const& value);
        hstring AccessCode() const { return m_accessCode; }
        void AccessCode(hstring const& value);
        hstring DeviceId() const { return m_deviceId; }
        void DeviceId(hstring const& value);
        hstring DisplayedAccessCode() const;
        bool CanShareCredentials() const noexcept { return m_hasDeviceId && !m_isHosting; }
        bool AllowRemoteControl() const noexcept { return m_allowRemote; }
        bool HostInputEnabled() const noexcept { return m_hostInput; }
        bool HostAudioEnabled() const noexcept { return m_hostAudio; }
        bool IsConnected() const noexcept { return m_isConnected; }
        bool IsHosting() const noexcept { return m_isHosting; }
        hstring HostHeadline() const { return m_hostHeadline; }
        hstring HostDetail() const { return m_hostDetail; }
        hstring HostDuration() const { return m_hostDuration; }
        bool CanDisconnectHost() const noexcept { return m_canDisconnectHost; }
        bool CanBlacklistHost() const noexcept { return m_canBlacklistHost; }
        void UpdateHostPresentation(hstring const& headline, hstring const& detail, hstring const& duration, bool canDisconnect, bool canBlacklist);
        bool ServicePromptVisible() const noexcept { return m_serviceKnown && !m_serviceReady && !m_servicePromptDismissed; }
        bool CanInstallService() const noexcept { return ServicePromptVisible() && !m_serviceBusy && !m_isHosting; }
        bool CanRenameDevice() const noexcept { return m_canRenameDevice; }
        bool HasAccount() const noexcept { return m_hasAccount; }
        bool RequiresApproval() const noexcept { return m_requiresApproval; }
        bool CanReconnect() const noexcept { return m_canReconnect; }
        void UpdateHomeActions(bool serviceReady, bool serviceBusy, bool hasAccount, bool canRename, bool requiresApproval, bool canReconnect);
        void DismissServicePrompt();
        bool ExtendedDisplaySupported() const noexcept { return m_extendedDisplaySupported; }
        bool ExtendedDisplayNeedsDriver() const noexcept { return m_extendedDisplayNeedsDriver; }
        bool ExtendedDisplayBusy() const noexcept { return m_extendedDisplayBusy; }
        hstring ExtendedDisplayStatus() const { return m_extendedDisplayStatus; }
        hstring ExtendedDisplayCountText() const { return m_extendedDisplayCountText; }
        Microsoft::UI::Xaml::Visibility ExtendedDisplayCountVisibility() const noexcept
        {
            return m_extendedDisplayCountText.empty() ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
        }
        Windows::Foundation::Collections::IVectorView<winrt::Osmium::ViewModels::ListEntry> ExtendedDisplays() const { return m_extendedDisplays; }
        void UpdateExtendedDisplays(bool supported, bool needsDriver, bool busy, hstring const& status, hstring const& countText,
            Windows::Foundation::Collections::IVectorView<winrt::Osmium::ViewModels::ListEntry> const& displays);
        int32_t VerificationMethod() const noexcept { return m_verificationMethod; }
        hstring Status() const { return m_status; }
        void Status(hstring const& value);
        bool HasDeviceId() const noexcept { return m_hasDeviceId; }
        void HasDeviceId(bool value);
        Microsoft::UI::Xaml::Visibility CopyIdVisibility() const noexcept;
        void RequestSave();
        void RequestCopyId();
        void RequestRefresh();
        void ToggleAccessCodeVisibility();
        void UpdateHostControls(bool allowRemote, bool input, bool audio, int32_t verificationMethod);
        void UpdateHostState(bool connected, bool hosting);
        void RequestHostAction(hstring const& action);
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        hstring m_profileText;
        hstring m_deviceName, m_effectiveDeviceName;
        hstring m_accessCode;
        hstring m_deviceId;
        hstring m_status;
        bool m_hasDeviceId{};
        bool m_allowRemote{ true };
        bool m_hostInput{ true };
        bool m_hostAudio{ true };
        bool m_isConnected{};
        bool m_isHosting{};
        hstring m_hostHeadline, m_hostDetail, m_hostDuration;
        bool m_canDisconnectHost{}, m_canBlacklistHost{};
        bool m_accessCodeVisible{};
        bool m_serviceKnown{}, m_serviceReady{}, m_serviceBusy{}, m_servicePromptDismissed{};
        bool m_hasAccount{}, m_canRenameDevice{}, m_requiresApproval{}, m_canReconnect{};
        int32_t m_verificationMethod{};
        bool m_extendedDisplaySupported{}, m_extendedDisplayNeedsDriver{}, m_extendedDisplayBusy{};
        hstring m_extendedDisplayStatus, m_extendedDisplayCountText;
        Windows::Foundation::Collections::IVectorView<winrt::Osmium::ViewModels::ListEntry> m_extendedDisplays{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_actionRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteHomeViewModel : RemoteHomeViewModelT<RemoteHomeViewModel, implementation::RemoteHomeViewModel> {};
}
