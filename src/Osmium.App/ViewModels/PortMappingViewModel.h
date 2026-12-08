#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/PortMappingViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PortMappingViewModel : PortMappingViewModelT<PortMappingViewModel>
    {
        PortMappingViewModel() = default;
        hstring MappingName() const { return m_mappingName; }
        void MappingName(hstring const& value);
        hstring LocalPort() const { return m_localPort; }
        void LocalPort(hstring const& value);
        hstring TargetAddress() const { return m_targetAddress; }
        void TargetAddress(hstring const& value);
        hstring TargetPort() const { return m_targetPort; }
        void TargetPort(hstring const& value);
        hstring Status() const { return m_status; }
        void Status(hstring const& value);
        hstring TargetDeviceId() const { return m_targetDeviceId; }
        void TargetDeviceId(hstring const& value);
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::PortMappingEntry> Mappings() const { return m_mappings; }
        winrt::Osmium::ViewModels::PortMappingEntry SelectedMapping() const { return m_selectedMapping; }
        void SelectedMapping(winrt::Osmium::ViewModels::PortMappingEntry const& value);
        bool HasSelection() const noexcept { return static_cast<bool>(m_selectedMapping); }
        void AddMapping(guid const& id, hstring const& displayText);
        void RemoveMapping(guid const& id);
        void RequestStart();
        event_token StartRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void StartRequested(event_token const& token) noexcept;
        void RequestShell();
        event_token ShellRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ShellRequested(event_token const& token) noexcept;
        void RequestStop();
        event_token StopRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void StopRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        hstring m_mappingName;
        hstring m_localPort;
        hstring m_targetAddress;
        hstring m_targetPort;
        hstring m_status;
        hstring m_targetDeviceId;
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::PortMappingEntry> m_mappings{single_threaded_observable_vector<winrt::Osmium::ViewModels::PortMappingEntry>()};
        winrt::Osmium::ViewModels::PortMappingEntry m_selectedMapping{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_startRequested;
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_shellRequested;
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_stopRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PortMappingViewModel : PortMappingViewModelT<PortMappingViewModel, implementation::PortMappingViewModel> {};
}
