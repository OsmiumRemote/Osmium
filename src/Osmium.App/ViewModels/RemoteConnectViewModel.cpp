#include "XamlWorkaround.h"
#include "ViewModels/RemoteConnectViewModel.h"
#if __has_include("ViewModels/RemoteConnectViewModel.g.cpp")
#include "ViewModels/RemoteConnectViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void RemoteConnectViewModel::Notify(hstring const& name) { m_propertyChanged(*this, PropertyChangedEventArgs{name}); }

    void RemoteConnectViewModel::LocalDevice(winrt::Osmium::ViewModels::RemoteHomeViewModel const& value)
    {
        if (m_localDevice == value) return;
        m_localDevice = value;
        Notify(L"LocalDevice");
    }

    void RemoteConnectViewModel::TargetDeviceId(hstring const& value)
    {
        if (m_targetDeviceId == value) return;
        m_targetDeviceId = value;
        Notify(L"TargetDeviceId");
        Notify(L"CanConnect");
    }

    void RemoteConnectViewModel::AccessCode(hstring const& value)
    {
        if (m_accessCode == value) return;
        m_accessCode = value;
        Notify(L"AccessCode");
    }

    void RemoteConnectViewModel::RenameName(hstring const& value)
    {
        if (m_renameName == value) return;
        m_renameName = value;
        Notify(L"RenameName");
    }

    void RemoteConnectViewModel::Status(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void RemoteConnectViewModel::ViewOnly(bool value)
    {
        if (m_viewOnly == value) return;
        m_viewOnly = value;
        Notify(L"ViewOnly");
    }

    void RemoteConnectViewModel::RelayOnly(bool value)
    {
        if (m_relayOnly == value) return;
        m_relayOnly = value;
        Notify(L"RelayOnly");
    }

    void RemoteConnectViewModel::IsConnecting(bool value)
    {
        if (m_isConnecting == value) return;
        m_isConnecting = value;
        Notify(L"IsConnecting");
        Notify(L"CanConnect");
    }

    void RemoteConnectViewModel::CanInitiateRemote(bool value)
    {
        if (m_canInitiateRemote == value) return;
        m_canInitiateRemote = value;
        Notify(L"CanInitiateRemote");
        Notify(L"LoginHintVisible");
        Notify(L"CanConnect");
    }

    void RemoteConnectViewModel::RequestSignIn()
    {
        m_actionRequested(*this, box_value(L"SignIn"));
    }

    void RemoteConnectViewModel::ConnectCooldownSeconds(int32_t value)
    {
        if (m_connectCooldownSeconds == value) return;
        m_connectCooldownSeconds = value;
        Notify(L"ConnectCooldownSeconds");
        Notify(L"CanConnect");
    }

    void RemoteConnectViewModel::ConnectButtonText(hstring const& value)
    {
        if (m_connectButtonText == value) return;
        m_connectButtonText = value;
        Notify(L"ConnectButtonText");
    }

    hstring RemoteConnectViewModel::SelectedDeviceId() const
    {
        if (m_selectedAccountDevice) return m_selectedAccountDevice.DeviceId();
        if (m_selectedRecentSession) return m_selectedRecentSession.DeviceId();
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
        if (m_selectedAccountDevice == value) return;
        m_selectedAccountDevice = value;
        if (value)
        {
            m_selectedRecentSession = nullptr;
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
        if (m_selectedRecentSession == value) return;
        m_selectedRecentSession = value;
        if (value)
        {
            m_selectedAccountDevice = nullptr;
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
        m_actionRequested(*this, box_value(L"Connect"));
    }

    void RemoteConnectViewModel::RequestCancel()
    {
        if (!IsConnecting()) return;
        m_actionRequested(*this, box_value(L"Cancel"));
    }

    void RemoteConnectViewModel::RequestRefresh()
    {
        
        m_actionRequested(*this, box_value(L"Refresh"));
    }

    void RemoteConnectViewModel::DeviceDetailsButtonText(hstring const& value)
    {
        if (m_deviceDetailsButtonText == value) return;
        m_deviceDetailsButtonText = value;
        Notify(L"DeviceDetailsButtonText");
    }

    void RemoteConnectViewModel::RequestDeviceDetails()
    {
        if (!HasAccountSelection()) return;
        m_actionRequested(*this, box_value(L"DeviceDetails"));
    }

    void RemoteConnectViewModel::RequestShell()
    {
        if (!HasSelection()) return;
        m_actionRequested(*this, box_value(L"Shell"));
    }

    void RemoteConnectViewModel::RequestRename()
    {
        if (!HasSelection()) return;
        m_actionRequested(*this, box_value(L"Rename"));
    }

    void RemoteConnectViewModel::RequestRemove()
    {
        if (!HasSelection()) return;
        m_actionRequested(*this, box_value(L"Remove"));
    }

    void RemoteConnectViewModel::RequestWake()
    {
        if (!HasSelection()) return;
        m_actionRequested(*this, box_value(L"Wake"));
    }

    void RemoteConnectViewModel::RequestShutdown()
    {
        if (!HasSelection()) return;
        m_actionRequested(*this, box_value(L"Shutdown"));
    }

    void RemoteConnectViewModel::RequestRestart()
    {
        if (!HasSelection()) return;
        m_actionRequested(*this, box_value(L"Restart"));
    }

    void RemoteConnectViewModel::RequestRenameRecent()
    {
        if (!HasRecentSelection()) return;
        m_actionRequested(*this, box_value(L"RenameRecent"));
    }

    void RemoteConnectViewModel::RequestRemoveRecent(hstring const& deviceId)
    {
        if (!deviceId.empty()) m_recentRemovalRequested(*this, deviceId);
    }

    void RemoteConnectViewModel::RequestClearRecent()
    {
        
        m_actionRequested(*this, box_value(L"ClearRecent"));
    }
    event_token RemoteConnectViewModel::RecentRemovalRequested(EventHandler<hstring> const& handler) { return m_recentRemovalRequested.add(handler); }
    void RemoteConnectViewModel::RecentRemovalRequested(event_token const& token) noexcept { m_recentRemovalRequested.remove(token); }
    event_token RemoteConnectViewModel::ActionRequested(EventHandler<IInspectable> const& handler) { return m_actionRequested.add(handler); }
    void RemoteConnectViewModel::ActionRequested(event_token const& token) noexcept { m_actionRequested.remove(token); }
    event_token RemoteConnectViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
    void RemoteConnectViewModel::PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }
}
