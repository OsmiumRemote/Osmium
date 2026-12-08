#pragma once

import winrt_base;
#include "ViewModels/ListEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct ListEntry : ListEntryT<ListEntry>
    {
        ListEntry(hstring const& id, hstring const& displayText) : id_(id), displayText_(displayText) {}
        hstring Id() const { return id_; }
        hstring DisplayText() const { return displayText_; }

    private:
        hstring id_, displayText_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct ListEntry : ListEntryT<ListEntry, implementation::ListEntry> {};
}
