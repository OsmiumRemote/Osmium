#pragma once

import winrt_base;
import winrt.Microsoft.UI.Xaml;
#include "ViewModels/RemoteDeviceEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteDeviceEntry : RemoteDeviceEntryT<RemoteDeviceEntry>
    {
        RemoteDeviceEntry(hstring const& deviceId, hstring const& displayText, hstring const& name, bool online)
            : m_deviceId(deviceId), m_displayText(displayText), m_name(name), m_online(online) {}
        RemoteDeviceEntry(hstring const& deviceId, hstring const& displayText, hstring const& name,
                          hstring const& detailText, bool online)
            : m_deviceId(deviceId), m_displayText(displayText), m_name(name), m_detailText(detailText), m_online(online) {}
        hstring DeviceId() const { return m_deviceId; }
        hstring DisplayText() const { return m_displayText; }
        hstring Name() const { return m_name; }
        // This is the legacy account-device card's secondary line: presence, OS version, and last IP.
        hstring DetailText() const { return m_detailText; }
        bool Online() const noexcept { return m_online; }
        Microsoft::UI::Xaml::Visibility PowerActionsVisibility() const noexcept
        {
            return !m_isCurrentDevice && m_isComputerDevice && m_allowRemotePower
                ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        Microsoft::UI::Xaml::Visibility WakeActionVisibility() const noexcept
        {
            return Online() ? Microsoft::UI::Xaml::Visibility::Collapsed : PowerActionsVisibility();
        }
        Microsoft::UI::Xaml::Visibility OnlinePowerActionsVisibility() const noexcept
        {
            return Online() ? PowerActionsVisibility() : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        bool CanManageActions() const noexcept { return !m_hostStreaming; }
        bool CanWake() const noexcept { return CanManageActions() && m_profileComplete && m_hasWakeMac; }
        bool CanPower() const noexcept { return CanManageActions() && m_profileComplete; }
        hstring WakeTooltip() const { return !m_profileComplete ? m_incompleteProfileTooltip : !m_hasWakeMac ? m_noMacTooltip : hstring{}; }
        hstring PowerTooltip() const { return m_profileComplete ? hstring{} : m_incompleteProfileTooltip; }
        void SetManagementActions(bool isCurrentDevice, bool isComputerDevice, bool allowRemotePower, bool hasWakeMac,
                                  bool hostStreaming, bool profileComplete, hstring const& noMacTooltip,
                                  hstring const& incompleteProfileTooltip)
        {
            m_isCurrentDevice = isCurrentDevice;
            m_isComputerDevice = isComputerDevice;
            m_allowRemotePower = allowRemotePower;
            m_hasWakeMac = hasWakeMac;
            m_hostStreaming = hostStreaming;
            m_profileComplete = profileComplete;
            m_noMacTooltip = noMacTooltip;
            m_incompleteProfileTooltip = incompleteProfileTooltip;
        }
    private:
        hstring m_deviceId, m_displayText, m_name;
        hstring m_detailText;
        bool m_online{};
        bool m_isCurrentDevice{}, m_isComputerDevice{}, m_allowRemotePower{}, m_hasWakeMac{}, m_hostStreaming{}, m_profileComplete{};
        hstring m_noMacTooltip, m_incompleteProfileTooltip;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteDeviceEntry : RemoteDeviceEntryT<RemoteDeviceEntry, implementation::RemoteDeviceEntry> {};
}
