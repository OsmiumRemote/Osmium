#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
import Osmium.Core.LanRemoteService;
#include "ViewModels/LanDevicesViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct LanDevicesViewModel : LanDevicesViewModelT<LanDevicesViewModel>
    {
        LanDevicesViewModel();
        ~LanDevicesViewModel();
        void SetService(std::shared_ptr<::Osmium::Core::LanRemoteService> service);

        hstring Title() const;
        hstring BackToDevicesLabel() const { return m_backToDevicesLabel; }
        hstring SelectedPeerDetails() const;
        hstring SelectedPeerHint() const;
        hstring PeerActionLabel() const;
        Microsoft::UI::Xaml::Visibility PeerForgetVisibility() const noexcept;
        hstring CancelLabel() const { return m_cancelLabel; }
        bool CanPeerAction() const noexcept { return CanPair() || CanConnect(); }
        Microsoft::UI::Xaml::Visibility ManagementVisibility() const noexcept;
        Microsoft::UI::Xaml::Visibility PeerDetailVisibility() const noexcept;
        hstring RefreshLabel() const
        {
            return m_refreshLabel;
        }
        hstring PairLabel() const
        {
            return m_pairLabel;
        }
        hstring ConnectLabel() const
        {
            return m_connectLabel;
        }
        hstring AllowHostingLabel() const
        {
            return m_allowHostingLabel;
        }
        hstring HostEnabledLabel() const
        {
            return m_hostEnabledLabel;
        }
        hstring HostDisabledLabel() const
        {
            return m_hostDisabledLabel;
        }
        hstring ListenPortLabel() const
        {
            return m_listenPortLabel;
        }
        hstring ApplyPortLabel() const
        {
            return m_applyPortLabel;
        }
        hstring OpenPairingLabel() const
        {
            return m_openPairingLabel;
        }
        hstring AuthorizedTitle() const
        {
            return m_authorizedTitle;
        }
        hstring AuthorizedStatus() const
        {
            return m_authorizedStatus;
        }
        hstring ForgetLabel() const
        {
            return m_forgetLabel;
        }
        hstring RevokeLabel() const
        {
            return m_revokeLabel;
        }
        hstring PairingStatus() const
        {
            return m_pairingStatus;
        }
        hstring Feedback() const
        {
            return m_feedback;
        }
        hstring ManualTitle() const
        {
            return m_manualTitle;
        }
        hstring AddressLabel() const
        {
            return m_addressLabel;
        }
        hstring PortLabel() const
        {
            return m_portLabel;
        }
        hstring ProbeLabel() const
        {
            return m_probeLabel;
        }
        hstring AddressText() const
        {
            return m_addressText;
        }
        void AddressText(hstring value);
        hstring PortText() const
        {
            return m_portText;
        }
        void PortText(hstring value);
        hstring ListenPortText() const
        {
            return m_listenPortText;
        }
        void ListenPortText(hstring value);
        hstring Status() const
        {
            return m_status;
        }
        bool IsBusy() const noexcept
        {
            return m_isBusy || m_isPairing || m_pairingPending;
        }
        Microsoft::UI::Xaml::Visibility CancelVisibility() const noexcept
        {
            return m_cancelableOperation ? Microsoft::UI::Xaml::Visibility::Visible :
                Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        bool IsHosting() const noexcept
        {
            return m_isHosting;
        }
        bool CanChangeHosting() const noexcept { return m_service && !m_hostPipelineBusy; }
        void IsHosting(bool value);
        bool CanOpenPairing() const noexcept
        {
            return m_isHosting && m_remoteControlAllowed && !m_hostPipelineBusy && !m_acceptingNewPairs && !m_pairingBusy;
        }
        bool CanPair() const noexcept;
        bool CanConnect() const noexcept;
        bool CanForget() const noexcept;
        bool CanRevoke() const noexcept;
        std::int32_t SelectedIndex() const noexcept
        {
            return m_selectedIndex;
        }
        void SelectedIndex(std::int32_t value);
        std::int32_t AuthorizedSelectedIndex() const noexcept
        {
            return m_authorizedSelectedIndex;
        }
        void AuthorizedSelectedIndex(std::int32_t value);
        hstring SelectedPeerName() const;
        hstring SelectedControllerName() const;
        void ShowPeerDetails(::Osmium::Core::LanPeer peer);
        void LeavePeerDetails();
        void ConnectionWindowOpened(std::wstring_view deviceId);
        Windows::Foundation::Collections::IObservableVector<hstring> Devices() const
        {
            return m_devices;
        }
        Windows::Foundation::Collections::IObservableVector<hstring> AuthorizedControllers() const
        {
            return m_authorizedDevices;
        }
        Windows::Foundation::IAsyncAction RefreshAsync();
        Windows::Foundation::IAsyncAction ProbeAsync();
        Windows::Foundation::IAsyncAction ConnectAsync();
        Windows::Foundation::IAsyncAction ForgetSelectedAsync(bool controller);
        void ApplyLanPort();
        Windows::Foundation::IAsyncOperation<hstring> BeginPairingAsync();
        std::stop_token PairingCancellation() const noexcept { return m_pairingCancellation; }
        std::chrono::steady_clock::time_point PairingDeadline() const noexcept { return m_pairingDeadline; }
        Windows::Foundation::IAsyncAction CompletePairingAsync(bool approved);
        void OpenPairingWindow();
        void CancelRefresh() noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void SetStatus(hstring const& value);
        void SetFeedback(hstring const& value);
        void SetCancelableOperation(bool value);
        void RefreshHostingState();
        Windows::Foundation::IAsyncAction RefreshAuthorizedControllersAsync();
        void ApplyHosting(bool enabled);
        void UpdateDevices(std::vector<::Osmium::Core::LanPeer> peers);
        void UpdateAuthorizedControllers(std::vector<::Osmium::Core::LanPeer> controllers);
        ::Osmium::Core::LanPeer const* CurrentPeer() const noexcept;
        void NotifyPeerDetails();
        void Notify(hstring const& name);

        Windows::Foundation::Collections::IObservableVector<hstring> m_devices{ single_threaded_observable_vector<hstring>() };
        Windows::Foundation::Collections::IObservableVector<hstring> m_authorizedDevices{ single_threaded_observable_vector<hstring>() };
        hstring m_title;
        hstring m_backToDevicesLabel;
        hstring m_refreshLabel;
        hstring m_pairLabel;
        hstring m_connectLabel;
        hstring m_authorizedTitle;
        hstring m_authorizedStatus;
        hstring m_forgetLabel;
        hstring m_revokeLabel;
        hstring m_allowHostingLabel;
        hstring m_hostEnabledLabel;
        hstring m_hostDisabledLabel;
        hstring m_listenPortLabel;
        hstring m_applyPortLabel;
        hstring m_openPairingLabel;
        hstring m_pairingStatus;
        hstring m_feedback;
        hstring m_manualTitle;
        hstring m_addressLabel;
        hstring m_portLabel;
        hstring m_probeLabel;
        hstring m_cancelLabel;
        hstring m_addressText;
        hstring m_portText;
        hstring m_listenPortText;
        hstring m_status;
        std::vector<::Osmium::Core::LanPeer> m_peers;
        std::vector<::Osmium::Core::LanPeer> m_authorizedPeers;
        std::optional<::Osmium::Core::LanPeer> m_detailPeer;
        std::wstring m_detailFingerprint;
        std::stop_source m_scan;
        std::map<std::wstring, std::stop_source, std::less<>> m_pendingLanConnects;
        std::stop_token m_pairingCancellation;
        std::chrono::steady_clock::time_point m_pairingDeadline{};
        std::shared_ptr<::Osmium::Core::LanRemoteService> m_service; // retained by background discovery and pairing work
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_hostingTimer{ nullptr };
        std::int32_t m_selectedIndex{ -1 };
        std::int32_t m_authorizedSelectedIndex{ -1 };
        std::uint32_t m_connectCount{};
        bool m_isBusy{}, m_isPairing{}, m_pairingPending{}, m_isHosting{}, m_cancelableOperation{};
        bool m_authorizedRefreshInProgress{};
        bool m_peerDetailMode{};
        bool m_remoteControlAllowed{}, m_hostPipelineBusy{}, m_acceptingNewPairs{}, m_pairingBusy{};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct LanDevicesViewModel : LanDevicesViewModelT<LanDevicesViewModel, implementation::LanDevicesViewModel>
    {
    };
}
