#pragma once

import winrt.base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/PortMappingViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PortMappingViewModel : PortMappingViewModelT<PortMappingViewModel>
    {
        PortMappingViewModel() = default;
        hstring MappingName() const { return mappingName_; }
        void MappingName(hstring const& value);
        hstring LocalPort() const { return localPort_; }
        void LocalPort(hstring const& value);
        hstring TargetAddress() const { return targetAddress_; }
        void TargetAddress(hstring const& value);
        hstring TargetPort() const { return targetPort_; }
        void TargetPort(hstring const& value);
        hstring Status() const { return status_; }
        void Status(hstring const& value);
        hstring TargetDeviceId() const { return targetDeviceId_; }
        void TargetDeviceId(hstring const& value);
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::PortMappingEntry> Mappings() const { return mappings_; }
        winrt::Osmium::ViewModels::PortMappingEntry SelectedMapping() const { return selectedMapping_; }
        void SelectedMapping(winrt::Osmium::ViewModels::PortMappingEntry const& value);
        bool HasSelection() const noexcept { return static_cast<bool>(selectedMapping_); }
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
        hstring mappingName_;
        hstring localPort_;
        hstring targetAddress_;
        hstring targetPort_;
        hstring status_;
        hstring targetDeviceId_;
        Windows::Foundation::Collections::IObservableVector<winrt::Osmium::ViewModels::PortMappingEntry> mappings_{single_threaded_observable_vector<winrt::Osmium::ViewModels::PortMappingEntry>()};
        winrt::Osmium::ViewModels::PortMappingEntry selectedMapping_{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> startRequested_;
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> shellRequested_;
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> stopRequested_;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PortMappingViewModel : PortMappingViewModelT<PortMappingViewModel, implementation::PortMappingViewModel> {};
}
