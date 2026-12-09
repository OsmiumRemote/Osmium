#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml.Data;
import Osmium.Core.LanRemoteService;
#include "ViewModels/LanDevicesViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct LanDevicesViewModel : LanDevicesViewModelT<LanDevicesViewModel>
    {
        LanDevicesViewModel();
        ~LanDevicesViewModel();

        hstring Title() const { return m_title; }
        hstring RefreshLabel() const { return m_refreshLabel; }
        hstring Status() const { return m_status; }
        bool IsBusy() const noexcept { return m_isBusy; }
        Windows::Foundation::Collections::IObservableVector<hstring> Devices() const { return m_devices; }
        Windows::Foundation::IAsyncAction RefreshAsync();
        void CancelRefresh() noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void SetStatus(hstring const& value);
        void Notify(hstring const& name);

        Windows::Foundation::Collections::IObservableVector<hstring> m_devices{ single_threaded_observable_vector<hstring>() };
        hstring m_title;
        hstring m_refreshLabel;
        hstring m_status;
        std::stop_source m_scan;
        std::shared_ptr<::Osmium::Core::LanRemoteService> m_service;
        bool m_isBusy{};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct LanDevicesViewModel : LanDevicesViewModelT<LanDevicesViewModel, implementation::LanDevicesViewModel> {};
}
