#pragma once

import winrt_base;
#include "ViewModels/QuickLaunchEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct QuickLaunchEntry : QuickLaunchEntryT<QuickLaunchEntry>
    {
        QuickLaunchEntry(hstring const& id, hstring const& deviceId, hstring const& name, hstring const& path, hstring const& displayText, bool directory)
            : m_id(id), m_deviceId(deviceId), m_name(name), m_path(path), m_displayText(displayText), m_directory(directory) {}
        hstring Id() const { return m_id; }
        hstring DeviceId() const { return m_deviceId; }
        hstring Name() const { return m_name; }
        hstring Path() const { return m_path; }
        hstring DisplayText() const { return m_displayText; }
        hstring DeviceLabel() const { return m_deviceLabel; }
        void DeviceLabel(hstring const& value) { m_deviceLabel = value; }
        bool IsDirectory() const noexcept { return m_directory; }
    private:
        hstring m_id, m_deviceId, m_name, m_path, m_displayText, m_deviceLabel;
        bool m_directory{};
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct QuickLaunchEntry : QuickLaunchEntryT<QuickLaunchEntry, implementation::QuickLaunchEntry> {};
}
