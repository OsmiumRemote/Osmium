#include "ViewModels/RemoteHomeViewModel.h"
#if __has_include("ViewModels/RemoteHomeViewModel.g.cpp")
#include "ViewModels/RemoteHomeViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Data;

    void RemoteHomeViewModel::Notify(hstring const& name)
    {
        propertyChanged_(*this, PropertyChangedEventArgs{name});
    }

    void RemoteHomeViewModel::ProfileText(hstring const& value)
    {
        if (profileText_ == value) return;
        profileText_ = value;
        Notify(L"ProfileText");
    }

    void RemoteHomeViewModel::DeviceName(hstring const& value)
    {
        if (deviceName_ == value) return;
        deviceName_ = value;
        Notify(L"DeviceName");
    }

    void RemoteHomeViewModel::AccessCode(hstring const& value)
    {
        if (accessCode_ == value) return;
        accessCode_ = value;
        Notify(L"AccessCode");
    }

    void RemoteHomeViewModel::Status(hstring const& value)
    {
        if (status_ == value) return;
        status_ = value;
        Notify(L"Status");
    }

    void RemoteHomeViewModel::HasDeviceId(bool value)
    {
        if (hasDeviceId_ == value) return;
        hasDeviceId_ = value;
        Notify(L"HasDeviceId");
        Notify(L"CopyIdVisibility");
    }

    Visibility RemoteHomeViewModel::CopyIdVisibility() const noexcept
    {
        return hasDeviceId_ ? Visibility::Visible : Visibility::Collapsed;
    }

    event_token RemoteHomeViewModel::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return propertyChanged_.add(handler);
    }

    void RemoteHomeViewModel::PropertyChanged(event_token const& token) noexcept
    {
        propertyChanged_.remove(token);
    }
}
