#include "XamlWorkaround.h"
#include "ViewModels/RemoteConnectViewModel.h"
#if __has_include("ViewModels/RemoteConnectViewModel.g.cpp")
#include "ViewModels/RemoteConnectViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void RemoteConnectViewModel::Notify(hstring const& name) { propertyChanged_(*this, PropertyChangedEventArgs{name}); }

    void RemoteConnectViewModel::TargetDeviceId(hstring const& value)
    {
        if (targetDeviceId_ == value) return;
        targetDeviceId_ = value;
        Notify(L"TargetDeviceId");
        Notify(L"CanConnect");
    }

    void RemoteConnectViewModel::AccessCode(hstring const& value)
    {
        if (accessCode_ == value) return;
        accessCode_ = value;
        Notify(L"AccessCode");
    }

    void RemoteConnectViewModel::RenameName(hstring const& value)
    {
        if (renameName_ == value) return;
        renameName_ = value;
        Notify(L"RenameName");
    }

    void RemoteConnectViewModel::Status(hstring const& value)
    {
        if (status_ == value) return;
        status_ = value;
        Notify(L"Status");
    }

    void RemoteConnectViewModel::ViewOnly(bool value)
    {
        if (viewOnly_ == value) return;
        viewOnly_ = value;
        Notify(L"ViewOnly");
    }

    void RemoteConnectViewModel::RelayOnly(bool value)
    {
        if (relayOnly_ == value) return;
        relayOnly_ = value;
        Notify(L"RelayOnly");
    }

    void RemoteConnectViewModel::IsConnecting(bool value)
    {
        if (isConnecting_ == value) return;
        isConnecting_ = value;
        Notify(L"IsConnecting");
        Notify(L"CanConnect");
    }

    void RemoteConnectViewModel::ConnectCooldownSeconds(int32_t value)
    {
        if (connectCooldownSeconds_ == value) return;
        connectCooldownSeconds_ = value;
        Notify(L"ConnectCooldownSeconds");
        Notify(L"CanConnect");
    }

    void RemoteConnectViewModel::ConnectButtonText(hstring const& value)
    {
        if (connectButtonText_ == value) return;
        connectButtonText_ = value;
        Notify(L"ConnectButtonText");
    }

    hstring RemoteConnectViewModel::SelectedDeviceId() const
    {
        if (selectedAccountDevice_) return selectedAccountDevice_.DeviceId();
        if (selectedRecentSession_) return selectedRecentSession_.DeviceId();
        return {};
    }

    void RemoteConnectViewModel::NotifySelection()
    {
        Notify(L"SelectedDeviceId");
        Notify(L"HasSelection");
        Notify(L"HasRecentSelection");
        Notify(L"HasAccountSelection");
    }

    void RemoteConnectViewModel::SelectedAccountDevice(Entry const& value)
    {
        if (selectedAccountDevice_ == value) return;
        selectedAccountDevice_ = value;
        if (value)
        {
            selectedRecentSession_ = nullptr;
            Notify(L"SelectedRecentSession");
            TargetDeviceId(value.DeviceId());
            RenameName(value.Name());
            AccessCode(L"");
        }
        Notify(L"SelectedAccountDevice");
        NotifySelection();
    }

    void RemoteConnectViewModel::SelectedRecentSession(Entry const& value)
    {
        if (selectedRecentSession_ == value) return;
        selectedRecentSession_ = value;
        if (value)
        {
            selectedAccountDevice_ = nullptr;
            Notify(L"SelectedAccountDevice");
            TargetDeviceId(value.DeviceId());
            RenameName(value.Name());
            AccessCode(L"");
        }
        Notify(L"SelectedRecentSession");
        NotifySelection();
    }

    void RemoteConnectViewModel::RequestConnect()
    {
        if (!CanConnect()) return;
        actionRequested_(*this, box_value(L"Connect"));
    }

    void RemoteConnectViewModel::RequestCancel()
    {
        if (!IsConnecting()) return;
        actionRequested_(*this, box_value(L"Cancel"));
    }

    void RemoteConnectViewModel::RequestRefresh()
    {
        
        actionRequested_(*this, box_value(L"Refresh"));
    }

    void RemoteConnectViewModel::DeviceDetailsButtonText(hstring const& value)
    {
        if (deviceDetailsButtonText_ == value) return;
        deviceDetailsButtonText_ = value;
        Notify(L"DeviceDetailsButtonText");
    }

    void RemoteConnectViewModel::RequestDeviceDetails()
    {
        if (!HasAccountSelection()) return;
        actionRequested_(*this, box_value(L"DeviceDetails"));
    }

    void RemoteConnectViewModel::RequestShell()
    {
        if (!HasSelection()) return;
        actionRequested_(*this, box_value(L"Shell"));
    }

    void RemoteConnectViewModel::RequestRename()
    {
        if (!HasSelection()) return;
        actionRequested_(*this, box_value(L"Rename"));
    }

    void RemoteConnectViewModel::RequestRemove()
    {
        if (!HasSelection()) return;
        actionRequested_(*this, box_value(L"Remove"));
    }

    void RemoteConnectViewModel::RequestWake()
    {
        if (!HasSelection()) return;
        actionRequested_(*this, box_value(L"Wake"));
    }

    void RemoteConnectViewModel::RequestShutdown()
    {
        if (!HasSelection()) return;
        actionRequested_(*this, box_value(L"Shutdown"));
    }

    void RemoteConnectViewModel::RequestRestart()
    {
        if (!HasSelection()) return;
        actionRequested_(*this, box_value(L"Restart"));
    }

    void RemoteConnectViewModel::RequestRenameRecent()
    {
        if (!HasRecentSelection()) return;
        actionRequested_(*this, box_value(L"RenameRecent"));
    }

    void RemoteConnectViewModel::RequestRemoveRecent()
    {
        if (!HasRecentSelection()) return;
        actionRequested_(*this, box_value(L"RemoveRecent"));
    }

    void RemoteConnectViewModel::RequestClearRecent()
    {
        
        actionRequested_(*this, box_value(L"ClearRecent"));
    }
    event_token RemoteConnectViewModel::ActionRequested(EventHandler<IInspectable> const& handler) { return actionRequested_.add(handler); }
    void RemoteConnectViewModel::ActionRequested(event_token const& token) noexcept { actionRequested_.remove(token); }
    event_token RemoteConnectViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
    void RemoteConnectViewModel::PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }
}
