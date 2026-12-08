#include "XamlWorkaround.h"
#include "ViewModels/RemoteHomeViewModel.h"
#if __has_include("ViewModels/RemoteHomeViewModel.g.cpp")
#include "ViewModels/RemoteHomeViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void RemoteHomeViewModel::Notify(hstring const& name)
    {
        m_propertyChanged(*this, PropertyChangedEventArgs{name});
    }

    void RemoteHomeViewModel::ProfileText(hstring const& value)
    {
        if (m_profileText == value) return;
        m_profileText = value;
        Notify(L"ProfileText");
    }

    void RemoteHomeViewModel::DeviceName(hstring const& value)
    {
        if (m_deviceName == value) return;
        m_deviceName = value;
        Notify(L"DeviceName");
    }

    void RemoteHomeViewModel::AccessCode(hstring const& value)
    {
        if (m_accessCode == value) return;
        m_accessCode = value;
        Notify(L"AccessCode");
    }

    void RemoteHomeViewModel::Status(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void RemoteHomeViewModel::HasDeviceId(bool value)
    {
        if (m_hasDeviceId == value) return;
        m_hasDeviceId = value;
        Notify(L"HasDeviceId");
        Notify(L"CopyIdVisibility");
    }

    Visibility RemoteHomeViewModel::CopyIdVisibility() const noexcept
    {
        return m_hasDeviceId ? Visibility::Visible : Visibility::Collapsed;
    }

    void RemoteHomeViewModel::RequestSave() { m_actionRequested(*this, box_value(L"Save")); }
    void RemoteHomeViewModel::RequestCopyId() { m_actionRequested(*this, box_value(L"CopyId")); }
    void RemoteHomeViewModel::RequestRefresh() { m_actionRequested(*this, box_value(L"Refresh")); }

    event_token RemoteHomeViewModel::ActionRequested(EventHandler<IInspectable> const& handler)
    {
        return m_actionRequested.add(handler);
    }

    void RemoteHomeViewModel::ActionRequested(event_token const& token) noexcept
    {
        m_actionRequested.remove(token);
    }

    event_token RemoteHomeViewModel::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void RemoteHomeViewModel::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
