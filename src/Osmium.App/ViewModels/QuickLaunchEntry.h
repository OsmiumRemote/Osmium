#pragma once

import winrt.base;
#include "ViewModels/QuickLaunchEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct QuickLaunchEntry : QuickLaunchEntryT<QuickLaunchEntry>
    {
        QuickLaunchEntry(hstring const& id, hstring const& deviceId, hstring const& name, hstring const& path, hstring const& displayText, bool directory)
            : id_(id), deviceId_(deviceId), name_(name), path_(path), displayText_(displayText), directory_(directory) {}
        hstring Id() const { return id_; }
        hstring DeviceId() const { return deviceId_; }
        hstring Name() const { return name_; }
        hstring Path() const { return path_; }
        hstring DisplayText() const { return displayText_; }
        bool IsDirectory() const noexcept { return directory_; }
    private:
        hstring id_, deviceId_, name_, path_, displayText_;
        bool directory_{};
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct QuickLaunchEntry : QuickLaunchEntryT<QuickLaunchEntry, implementation::QuickLaunchEntry> {};
}
