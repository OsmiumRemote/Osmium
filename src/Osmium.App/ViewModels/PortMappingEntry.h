#pragma once

import winrt_base;
#include "ViewModels/PortMappingEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PortMappingEntry : PortMappingEntryT<PortMappingEntry>
    {
        PortMappingEntry(guid const& id, hstring const& displayText, hstring const& status, bool active, bool pending)
            : m_id(id), m_displayText(displayText), m_status(status), m_active(active), m_pending(pending) {}
        guid Id() const noexcept { return m_id; }
        hstring DisplayText() const { return m_displayText; }
        hstring Status() const { return m_status; }
        bool Active() const noexcept { return m_active; }
        bool Pending() const noexcept { return m_pending; }

    private:
        guid m_id;
        hstring m_displayText, m_status;
        bool m_active{}, m_pending{};
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PortMappingEntry : PortMappingEntryT<PortMappingEntry, implementation::PortMappingEntry> {};
}
