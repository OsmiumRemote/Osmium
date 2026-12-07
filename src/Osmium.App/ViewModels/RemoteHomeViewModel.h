#pragma once

import winrt.base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/RemoteHomeViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteHomeViewModel : RemoteHomeViewModelT<RemoteHomeViewModel>
    {
        RemoteHomeViewModel() = default;
        hstring ProfileText() const { return profileText_; }
        void ProfileText(hstring const& value);
        hstring DeviceName() const { return deviceName_; }
        void DeviceName(hstring const& value);
        hstring AccessCode() const { return accessCode_; }
        void AccessCode(hstring const& value);
        hstring Status() const { return status_; }
        void Status(hstring const& value);
        bool HasDeviceId() const noexcept { return hasDeviceId_; }
        void HasDeviceId(bool value);
        Microsoft::UI::Xaml::Visibility CopyIdVisibility() const noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        hstring profileText_;
        hstring deviceName_;
        hstring accessCode_;
        hstring status_;
        bool hasDeviceId_{};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteHomeViewModel : RemoteHomeViewModelT<RemoteHomeViewModel, implementation::RemoteHomeViewModel> {};
}
