#pragma once

import winrt.base;
#include "ViewModels/PortMappingEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PortMappingEntry : PortMappingEntryT<PortMappingEntry>
    {
        PortMappingEntry(guid const& id, hstring const& displayText) : id_(id), displayText_(displayText) {}
        guid Id() const noexcept { return id_; }
        hstring DisplayText() const { return displayText_; }

    private:
        guid id_;
        hstring displayText_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PortMappingEntry : PortMappingEntryT<PortMappingEntry, implementation::PortMappingEntry> {};
}
