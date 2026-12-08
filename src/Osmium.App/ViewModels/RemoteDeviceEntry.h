#pragma once

import winrt.base;
#include "ViewModels/RemoteDeviceEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteDeviceEntry : RemoteDeviceEntryT<RemoteDeviceEntry>
    {
        RemoteDeviceEntry(hstring const& deviceId, hstring const& displayText, hstring const& name, bool online)
            : deviceId_(deviceId), displayText_(displayText), name_(name), online_(online) {}
        hstring DeviceId() const { return deviceId_; }
        hstring DisplayText() const { return displayText_; }
        hstring Name() const { return name_; }
        bool Online() const noexcept { return online_; }
    private:
        hstring deviceId_, displayText_, name_;
        bool online_{};
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteDeviceEntry : RemoteDeviceEntryT<RemoteDeviceEntry, implementation::RemoteDeviceEntry> {};
}
