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
        hstring TargetDeviceId() const { return targetDeviceId_; }
        void TargetDeviceId(hstring const& value);
        hstring AccessCode() const { return accessCode_; }
        void AccessCode(hstring const& value);
        hstring RenameName() const { return renameName_; }
        void RenameName(hstring const& value);
        hstring Status() const { return status_; }
        void Status(hstring const& value);
        bool ViewOnly() const noexcept { return viewOnly_; }
        void ViewOnly(bool value);
        bool RelayOnly() const noexcept { return relayOnly_; }
        void RelayOnly(bool value);
        bool IsConnecting() const noexcept { return isConnecting_; }
        void IsConnecting(bool value);
        bool CanConnect() const noexcept { return !isConnecting_ && connectCooldownSeconds_ == 0 && !targetDeviceId_.empty(); }
        int32_t ConnectCooldownSeconds() const noexcept { return connectCooldownSeconds_; }
        void ConnectCooldownSeconds(int32_t value);
        hstring ConnectButtonText() const { return connectButtonText_; }
        void ConnectButtonText(hstring const& value);
        bool HasSelection() const noexcept { return static_cast<bool>(selectedAccountDevice_) || static_cast<bool>(selectedRecentSession_); }
        bool HasRecentSelection() const noexcept { return static_cast<bool>(selectedRecentSession_); }
        bool HasAccountSelection() const noexcept { return static_cast<bool>(selectedAccountDevice_); }
        hstring DeviceDetailsButtonText() const { return deviceDetailsButtonText_; }
        void DeviceDetailsButtonText(hstring const& value);
        hstring SelectedDeviceId() const;
        Entries AccountDevices() const { return accountDevices_; }
        Entries RecentSessions() const { return recentSessions_; }
        Entry SelectedAccountDevice() const { return selectedAccountDevice_; }
        void SelectedAccountDevice(Entry const& value);
        Entry SelectedRecentSession() const { return selectedRecentSession_; }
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
        void RequestRemoveRecent();
        void RequestClearRecent();
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
    private:
        void Notify(hstring const& name);
        void NotifySelection();
        hstring targetDeviceId_{};
        hstring accessCode_{};
        hstring renameName_{};
        hstring status_{L"Ready"};
        bool viewOnly_{};
        bool relayOnly_{};
        bool isConnecting_{};
        int32_t connectCooldownSeconds_{};
        hstring connectButtonText_{L"Connect"};
        hstring deviceDetailsButtonText_{L"Device details"};
        Entries accountDevices_{single_threaded_observable_vector<Entry>()};
        Entries recentSessions_{single_threaded_observable_vector<Entry>()};
        Entry selectedAccountDevice_{nullptr}, selectedRecentSession_{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> actionRequested_;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteConnectViewModel : RemoteConnectViewModelT<RemoteConnectViewModel, implementation::RemoteConnectViewModel> {};
}
