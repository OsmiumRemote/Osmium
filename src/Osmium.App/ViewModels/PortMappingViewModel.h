#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Osmium.ViewModels;
#include "ViewModels/PortMappingViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PortMappingViewModel : PortMappingViewModelT<PortMappingViewModel>
    {
        PortMappingViewModel() = default;
        hstring Status() const { return m_status; }
        void Status(hstring const& value);
        hstring ConnectionStatus() const { return m_connectionStatus; }
        hstring TargetDeviceId() const { return m_selectedDevice ? m_selectedDevice.DeviceId() : hstring{}; }
        bool IsConnected() const noexcept { return m_connected; }
        bool CanAdd() const noexcept { return static_cast<bool>(m_selectedDevice); }
        bool CanEdit() const { return m_selectedMapping && !m_selectedMapping.Pending(); }
        bool CanEnable() const { return m_connected && m_selectedMapping && !m_selectedMapping.Pending() && !m_selectedMapping.Active(); }
        bool CanDisable() const { return m_selectedMapping && (m_selectedMapping.Pending() || m_selectedMapping.Active()); }
        Microsoft::UI::Xaml::Visibility ConnectVisibility() const noexcept
        {
            return m_connected ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
        }
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::RemoteDeviceEntry> Devices() const { return m_devices; }
        winrt::Osmium::ViewModels::RemoteDeviceEntry SelectedDevice() const { return m_selectedDevice; }
        void SelectedDevice(winrt::Osmium::ViewModels::RemoteDeviceEntry const& value);
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::PortMappingEntry> Mappings() const { return m_mappings; }
        winrt::Osmium::ViewModels::PortMappingEntry SelectedMapping() const { return m_selectedMapping; }
        void SelectedMapping(winrt::Osmium::ViewModels::PortMappingEntry const& value);
        void UpdateConnection(bool connected, hstring const& status);
        void RequestAdd() { if (CanAdd()) m_actionRequested(*this, L"Add"); }
        void RequestEdit() { if (CanEdit()) m_actionRequested(*this, L"Edit"); }
        void RequestDelete() { if (CanEdit()) m_actionRequested(*this, L"Delete"); }
        void RequestEnable() { if (CanEnable()) m_actionRequested(*this, L"Enable"); }
        void RequestDisable() { if (CanDisable()) m_actionRequested(*this, L"Disable"); }
        void RequestConnect() { m_actionRequested(*this, L"Connect"); }
        void RequestShell() { if (IsConnected()) m_actionRequested(*this, L"Shell"); }
        event_token ActionRequested(Windows::Foundation::EventHandler<hstring> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        void NotifyRuleActions();
        hstring m_status;
        hstring m_connectionStatus;
        bool m_connected{};
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::RemoteDeviceEntry> m_devices{single_threaded_observable_vector<winrt::Osmium::ViewModels::RemoteDeviceEntry>()};
        winrt::Osmium::ViewModels::RemoteDeviceEntry m_selectedDevice{nullptr};
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::PortMappingEntry> m_mappings{single_threaded_observable_vector<winrt::Osmium::ViewModels::PortMappingEntry>()};
        winrt::Osmium::ViewModels::PortMappingEntry m_selectedMapping{nullptr};
        event<Windows::Foundation::EventHandler<hstring>> m_actionRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PortMappingViewModel : PortMappingViewModelT<PortMappingViewModel, implementation::PortMappingViewModel> {};
}
