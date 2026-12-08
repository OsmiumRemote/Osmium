#pragma once

import winrt_base;
#include "ViewModels/ListEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct ListEntry : ListEntryT<ListEntry>
    {
        ListEntry(hstring const& id, hstring const& displayText) : m_id(id), m_displayText(displayText) {}
        hstring Id() const { return m_id; }
        hstring DisplayText() const { return m_displayText; }

    private:
        hstring m_id, m_displayText;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct ListEntry : ListEntryT<ListEntry, implementation::ListEntry> {};
}
