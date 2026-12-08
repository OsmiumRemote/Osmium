#pragma once

import winrt_base;
#include "ViewModels/PortMappingEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PortMappingEntry : PortMappingEntryT<PortMappingEntry>
    {
        PortMappingEntry(guid const& id, hstring const& displayText) : m_id(id), m_displayText(displayText) {}
        guid Id() const noexcept { return m_id; }
        hstring DisplayText() const { return m_displayText; }

    private:
        guid m_id;
        hstring m_displayText;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PortMappingEntry : PortMappingEntryT<PortMappingEntry, implementation::PortMappingEntry> {};
}
