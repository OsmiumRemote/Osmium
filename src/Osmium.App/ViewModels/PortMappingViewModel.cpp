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

    void PortMappingViewModel::MappingName(hstring const& value)
    {
        if (m_mappingName == value) return;
        m_mappingName = value;
        Notify(L"MappingName");
    }

    void PortMappingViewModel::LocalPort(hstring const& value)
    {
        if (m_localPort == value) return;
        m_localPort = value;
        Notify(L"LocalPort");
    }

    void PortMappingViewModel::TargetAddress(hstring const& value)
    {
        if (m_targetAddress == value) return;
        m_targetAddress = value;
        Notify(L"TargetAddress");
    }

    void PortMappingViewModel::TargetPort(hstring const& value)
    {
        if (m_targetPort == value) return;
        m_targetPort = value;
        Notify(L"TargetPort");
    }

    void PortMappingViewModel::Status(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void PortMappingViewModel::TargetDeviceId(hstring const& value)
    {
        if (m_targetDeviceId == value) return;
        m_targetDeviceId = value;
        Notify(L"TargetDeviceId");
    }

    void PortMappingViewModel::SelectedMapping(winrt::Osmium::ViewModels::PortMappingEntry const& value)
    {
        if (m_selectedMapping == value) return;
        m_selectedMapping = value;
        Notify(L"SelectedMapping");
        Notify(L"HasSelection");
    }

    void PortMappingViewModel::AddMapping(guid const& id, hstring const& displayText)
    {
        for (auto const& entry : m_mappings)
            if (entry.Id() == id) return;
        m_mappings.Append(winrt::Osmium::ViewModels::PortMappingEntry(id, displayText));
    }

    void PortMappingViewModel::RemoveMapping(guid const& id)
    {
        for (uint32_t index = 0; index < m_mappings.Size(); ++index)
        {
            if (m_mappings.GetAt(index).Id() != id) continue;
            if (m_selectedMapping && m_selectedMapping.Id() == id) SelectedMapping(nullptr);
            m_mappings.RemoveAt(index);
            return;
        }
    }

    void PortMappingViewModel::RequestStart()
    {
        m_startRequested(*this, nullptr);
    }

    event_token PortMappingViewModel::StartRequested(EventHandler<IInspectable> const& handler) { return m_startRequested.add(handler); }
    void PortMappingViewModel::StartRequested(event_token const& token) noexcept { m_startRequested.remove(token); }

    void PortMappingViewModel::RequestShell()
    {
        m_shellRequested(*this, nullptr);
    }

    event_token PortMappingViewModel::ShellRequested(EventHandler<IInspectable> const& handler) { return m_shellRequested.add(handler); }
    void PortMappingViewModel::ShellRequested(event_token const& token) noexcept { m_shellRequested.remove(token); }

    void PortMappingViewModel::RequestStop()
    {
        if (!m_selectedMapping) return;
        m_stopRequested(*this, nullptr);
    }

    event_token PortMappingViewModel::StopRequested(EventHandler<IInspectable> const& handler) { return m_stopRequested.add(handler); }
    void PortMappingViewModel::StopRequested(event_token const& token) noexcept { m_stopRequested.remove(token); }

    event_token PortMappingViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
    void PortMappingViewModel::PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }
}
