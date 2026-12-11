#pragma once

import winrt_base;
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
    private:
        hstring m_deviceId, m_displayText, m_name;
        hstring m_detailText;
        bool m_online{};
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteDeviceEntry : RemoteDeviceEntryT<RemoteDeviceEntry, implementation::RemoteDeviceEntry> {};
}
