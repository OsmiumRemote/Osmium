#pragma once

import winrt_base;
#include "ViewModels/RemoteDeviceEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteDeviceEntry : RemoteDeviceEntryT<RemoteDeviceEntry>
    {
        RemoteDeviceEntry(hstring const& deviceId, hstring const& displayText, hstring const& name, bool online)
            : m_deviceId(deviceId), m_displayText(displayText), m_name(name), m_online(online) {}
        hstring DeviceId() const { return m_deviceId; }
        hstring DisplayText() const { return m_displayText; }
        hstring Name() const { return m_name; }
        bool Online() const noexcept { return m_online; }
    private:
        hstring m_deviceId, m_displayText, m_name;
        bool m_online{};
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteDeviceEntry : RemoteDeviceEntryT<RemoteDeviceEntry, implementation::RemoteDeviceEntry> {};
}
