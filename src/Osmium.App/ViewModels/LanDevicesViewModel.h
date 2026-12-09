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
        hstring PairLabel() const { return m_pairLabel; }
        hstring Status() const { return m_status; }
        bool IsBusy() const noexcept { return m_isBusy || m_isPairing; }
        bool CanPair() const noexcept;
        std::int32_t SelectedIndex() const noexcept { return m_selectedIndex; }
        void SelectedIndex(std::int32_t value);
        Windows::Foundation::Collections::IObservableVector<hstring> Devices() const { return m_devices; }
        Windows::Foundation::IAsyncAction RefreshAsync();
        Windows::Foundation::IAsyncOperation<hstring> BeginPairingAsync();
        Windows::Foundation::IAsyncAction CompletePairingAsync(bool approved);
        void CancelRefresh() noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void SetStatus(hstring const& value);
        void UpdateDevices(std::vector<::Osmium::Core::LanPeer> peers);
        void Notify(hstring const& name);

        Windows::Foundation::Collections::IObservableVector<hstring> m_devices{ single_threaded_observable_vector<hstring>() };
        hstring m_title;
        hstring m_refreshLabel;
        hstring m_pairLabel;
        hstring m_status;
        std::vector<::Osmium::Core::LanPeer> m_peers;
        std::stop_source m_scan;
        std::shared_ptr<::Osmium::Core::LanRemoteService> m_service;
        std::int32_t m_selectedIndex{-1};
        bool m_isBusy{}, m_isPairing{}, m_pairingPending{};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct LanDevicesViewModel : LanDevicesViewModelT<LanDevicesViewModel, implementation::LanDevicesViewModel> {};
}
