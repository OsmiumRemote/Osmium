#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/RemoteConnectViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteConnectViewModel : RemoteConnectViewModelT<RemoteConnectViewModel>
    {
        using Entry = winrt::Osmium::ViewModels::RemoteDeviceEntry;
        using Entries = Windows::Foundation::Collections::IObservableVector<Entry>;
        RemoteConnectViewModel() = default;
        winrt::Osmium::ViewModels::RemoteHomeViewModel LocalDevice() const { return m_localDevice; }
        void LocalDevice(winrt::Osmium::ViewModels::RemoteHomeViewModel const& value);
        hstring TargetDeviceId() const { return m_targetDeviceId; }
        void TargetDeviceId(hstring const& value);
        hstring AccessCode() const { return m_accessCode; }
        void AccessCode(hstring const& value);
        hstring RenameName() const { return m_renameName; }
        void RenameName(hstring const& value);
        hstring Status() const { return m_status; }
        void Status(hstring const& value);
        bool ViewOnly() const noexcept { return m_viewOnly; }
        void ViewOnly(bool value);
        bool RelayOnly() const noexcept { return m_relayOnly; }
        void RelayOnly(bool value);
        bool IsConnecting() const noexcept { return m_isConnecting; }
        void IsConnecting(bool value);
        bool CanConnect() const noexcept { return m_canInitiateRemote && !m_isConnecting && m_connectCooldownSeconds == 0 && !m_targetDeviceId.empty(); }
        bool CanInitiateRemote() const noexcept { return m_canInitiateRemote; }
        void CanInitiateRemote(bool value);
        bool LoginHintVisible() const noexcept { return !m_canInitiateRemote; }
        void RequestSignIn();
        int32_t ConnectCooldownSeconds() const noexcept { return m_connectCooldownSeconds; }
        void ConnectCooldownSeconds(int32_t value);
        hstring ConnectButtonText() const { return m_connectButtonText; }
        void ConnectButtonText(hstring const& value);
        bool HasSelection() const noexcept { return static_cast<bool>(m_selectedAccountDevice) || static_cast<bool>(m_selectedRecentSession); }
        bool HasRecentSelection() const noexcept { return static_cast<bool>(m_selectedRecentSession); }
        bool HasAccountSelection() const noexcept { return static_cast<bool>(m_selectedAccountDevice); }
        hstring DeviceDetailsButtonText() const { return m_deviceDetailsButtonText; }
        void DeviceDetailsButtonText(hstring const& value);
        hstring SelectedDeviceId() const;
        Entries AccountDevices() const { return m_accountDevices; }
        Entries RecentSessions() const { return m_recentSessions; }
        Entry SelectedAccountDevice() const { return m_selectedAccountDevice; }
        void SelectedAccountDevice(Entry const& value);
        Entry SelectedRecentSession() const { return m_selectedRecentSession; }
        void SelectedRecentSession(Entry const& value);
        void RequestConnect();
        void RequestCancel();
        void RequestRefresh();
        void RequestDeviceDetails();
        void RequestShell();
        void RequestRename();
        void RequestRemove();
        void RequestWake();
        void RequestShutdown();
        void RequestRestart();
        void RequestRenameRecent();
        void RequestRemoveRecent(hstring const& deviceId);
        void RequestClearRecent();
        event_token RecentRemovalRequested(Windows::Foundation::EventHandler<hstring> const& handler);
        void RecentRemovalRequested(event_token const& token) noexcept;
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
    private:
        void Notify(hstring const& name);
        void NotifySelection();
        winrt::Osmium::ViewModels::RemoteHomeViewModel m_localDevice{ nullptr };
        hstring m_targetDeviceId{};
        hstring m_accessCode{};
        hstring m_renameName{};
        hstring m_status{L"Ready"};
        bool m_viewOnly{};
        bool m_relayOnly{};
        bool m_isConnecting{};
        bool m_canInitiateRemote{};
        int32_t m_connectCooldownSeconds{};
        hstring m_connectButtonText{L"Connect"};
        hstring m_deviceDetailsButtonText{L"Device details"};
        Entries m_accountDevices{single_threaded_observable_vector<Entry>()};
        Entries m_recentSessions{single_threaded_observable_vector<Entry>()};
        Entry m_selectedAccountDevice{nullptr}, m_selectedRecentSession{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_actionRequested;
        event<Windows::Foundation::EventHandler<hstring>> m_recentRemovalRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteConnectViewModel : RemoteConnectViewModelT<RemoteConnectViewModel, implementation::RemoteConnectViewModel> {};
}
