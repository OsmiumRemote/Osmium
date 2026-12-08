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
        propertyChanged_(*this, PropertyChangedEventArgs{name});
    }

    void PortMappingViewModel::MappingName(hstring const& value)
    {
        if (mappingName_ == value) return;
        mappingName_ = value;
        Notify(L"MappingName");
    }

    void PortMappingViewModel::LocalPort(hstring const& value)
    {
        if (localPort_ == value) return;
        localPort_ = value;
        Notify(L"LocalPort");
    }

    void PortMappingViewModel::TargetAddress(hstring const& value)
    {
        if (targetAddress_ == value) return;
        targetAddress_ = value;
        Notify(L"TargetAddress");
    }

    void PortMappingViewModel::TargetPort(hstring const& value)
    {
        if (targetPort_ == value) return;
        targetPort_ = value;
        Notify(L"TargetPort");
    }

    void PortMappingViewModel::Status(hstring const& value)
    {
        if (status_ == value) return;
        status_ = value;
        Notify(L"Status");
    }

    void PortMappingViewModel::TargetDeviceId(hstring const& value)
    {
        if (targetDeviceId_ == value) return;
        targetDeviceId_ = value;
        Notify(L"TargetDeviceId");
    }

    void PortMappingViewModel::SelectedMapping(winrt::Osmium::ViewModels::PortMappingEntry const& value)
    {
        if (selectedMapping_ == value) return;
        selectedMapping_ = value;
        Notify(L"SelectedMapping");
        Notify(L"HasSelection");
    }

    void PortMappingViewModel::AddMapping(guid const& id, hstring const& displayText)
    {
        for (auto const& entry : mappings_)
            if (entry.Id() == id) return;
        mappings_.Append(winrt::Osmium::ViewModels::PortMappingEntry(id, displayText));
    }

    void PortMappingViewModel::RemoveMapping(guid const& id)
    {
        for (uint32_t index = 0; index < mappings_.Size(); ++index)
        {
            if (mappings_.GetAt(index).Id() != id) continue;
            if (selectedMapping_ && selectedMapping_.Id() == id) SelectedMapping(nullptr);
            mappings_.RemoveAt(index);
            return;
        }
    }

    void PortMappingViewModel::RequestStart()
    {
        startRequested_(*this, nullptr);
    }

    event_token PortMappingViewModel::StartRequested(EventHandler<IInspectable> const& handler) { return startRequested_.add(handler); }
    void PortMappingViewModel::StartRequested(event_token const& token) noexcept { startRequested_.remove(token); }

    void PortMappingViewModel::RequestShell()
    {
        shellRequested_(*this, nullptr);
    }

    event_token PortMappingViewModel::ShellRequested(EventHandler<IInspectable> const& handler) { return shellRequested_.add(handler); }
    void PortMappingViewModel::ShellRequested(event_token const& token) noexcept { shellRequested_.remove(token); }

    void PortMappingViewModel::RequestStop()
    {
        if (!selectedMapping_) return;
        stopRequested_(*this, nullptr);
    }

    event_token PortMappingViewModel::StopRequested(EventHandler<IInspectable> const& handler) { return stopRequested_.add(handler); }
    void PortMappingViewModel::StopRequested(event_token const& token) noexcept { stopRequested_.remove(token); }

    event_token PortMappingViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
    void PortMappingViewModel::PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }
}
