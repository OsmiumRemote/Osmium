#include "XamlWorkaround.h"
#include "ViewModels/PortMappingViewModel.h"
#if __has_include("ViewModels/PortMappingViewModel.g.cpp")
#include "ViewModels/PortMappingViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void PortMappingViewModel::Notify(hstring const& name)
    {
        m_propertyChanged(*this, PropertyChangedEventArgs{name});
    }

    void PortMappingViewModel::NotifyRuleActions()
    {
        Notify(L"CanEdit");
        Notify(L"CanEnable");
        Notify(L"CanDisable");
    }

    void PortMappingViewModel::Status(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void PortMappingViewModel::SelectedDevice(winrt::Osmium::ViewModels::RemoteDeviceEntry const& value)
    {
        if (m_selectedDevice == value) return;
        m_selectedDevice = value;
        SelectedMapping(nullptr);
        Notify(L"SelectedDevice");
        Notify(L"TargetDeviceId");
        Notify(L"CanAdd");
    }

    void PortMappingViewModel::SelectedMapping(winrt::Osmium::ViewModels::PortMappingEntry const& value)
    {
        if (m_selectedMapping == value) return;
        m_selectedMapping = value;
        Notify(L"SelectedMapping");
        NotifyRuleActions();
    }

    void PortMappingViewModel::UpdateConnection(bool connected, hstring const& status)
    {
        if (m_connectionStatus != status)
        {
            m_connectionStatus = status;
            Notify(L"ConnectionStatus");
        }
        if (m_connected == connected) return;
        m_connected = connected;
        Notify(L"IsConnected");
        Notify(L"ConnectVisibility");
        NotifyRuleActions();
    }

    event_token PortMappingViewModel::ActionRequested(EventHandler<hstring> const& handler) { return m_actionRequested.add(handler); }
    void PortMappingViewModel::ActionRequested(event_token const& token) noexcept { m_actionRequested.remove(token); }
    event_token PortMappingViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
    void PortMappingViewModel::PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }
}
