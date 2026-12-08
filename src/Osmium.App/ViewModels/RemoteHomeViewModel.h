#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/RemoteHomeViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteHomeViewModel : RemoteHomeViewModelT<RemoteHomeViewModel>
    {
        RemoteHomeViewModel() = default;
        hstring ProfileText() const { return m_profileText; }
        void ProfileText(hstring const& value);
        hstring DeviceName() const { return m_deviceName; }
        void DeviceName(hstring const& value);
        hstring AccessCode() const { return m_accessCode; }
        void AccessCode(hstring const& value);
        hstring Status() const { return m_status; }
        void Status(hstring const& value);
        bool HasDeviceId() const noexcept { return m_hasDeviceId; }
        void HasDeviceId(bool value);
        Microsoft::UI::Xaml::Visibility CopyIdVisibility() const noexcept;
        void RequestSave();
        void RequestCopyId();
        void RequestRefresh();
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        hstring m_profileText;
        hstring m_deviceName;
        hstring m_accessCode;
        hstring m_status;
        bool m_hasDeviceId{};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_actionRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteHomeViewModel : RemoteHomeViewModelT<RemoteHomeViewModel, implementation::RemoteHomeViewModel> {};
}
