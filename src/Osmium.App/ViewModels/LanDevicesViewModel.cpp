#include "XamlWorkaround.h"
#include "ViewModels/LanDevicesViewModel.h"
#if __has_include("ViewModels/LanDevicesViewModel.g.cpp")
#include "ViewModels/LanDevicesViewModel.g.cpp"
#endif

import std;
import Osmium.Core.LocalizationService;
import Osmium.Core.LanRemoteService;
import Osmium.Core.LanProtocol;
import Osmium.Core.LanNetwork;
import Osmium.Core.OsmiumSettings;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;
    using ::Osmium::Core::LanRemoteException;
    using ::Osmium::Core::LocalizationService;

    LanDevicesViewModel::LanDevicesViewModel()
        : m_title(hstring(LocalizationService::GetString(L"Lan_Title"))),
        m_backToDevicesLabel(hstring(LocalizationService::GetString(L"Lan_BackToDevices"))),
        m_refreshLabel(hstring(LocalizationService::GetString(L"Lan_Refresh"))),
        m_pairLabel(hstring(LocalizationService::GetString(L"Lan_Pair"))),
        m_connectLabel(hstring(LocalizationService::GetString(L"Lan_Connect"))),
        m_authorizedTitle(hstring(LocalizationService::GetString(L"Lan_AuthorizedTitle"))),
        m_authorizedStatus(hstring(LocalizationService::GetString(L"Lan_NoAuthorizedControllers"))),
        m_forgetLabel(hstring(LocalizationService::GetString(L"Lan_Forget"))),
        m_revokeLabel(hstring(LocalizationService::GetString(L"Lan_Revoke"))),
        m_allowHostingLabel(hstring(LocalizationService::GetString(L"Lan_AllowHosting"))),
        m_hostEnabledLabel(hstring(LocalizationService::GetString(L"Lan_HostEnabled"))),
        m_hostDisabledLabel(hstring(LocalizationService::GetString(L"Lan_HostDisabled"))),
        m_listenPortLabel(hstring(LocalizationService::GetString(L"Lan_ListenPort"))),
        m_applyPortLabel(hstring(LocalizationService::GetString(L"Lan_ApplyPort"))),
        m_openPairingLabel(hstring(LocalizationService::GetString(L"Lan_OpenPairing"))),
        m_manualTitle(hstring(LocalizationService::GetString(L"Lan_ManualTitle"))),
        m_addressLabel(hstring(LocalizationService::GetString(L"Lan_HostAddress"))),
        m_portLabel(hstring(LocalizationService::GetString(L"Lan_Port"))),
        m_probeLabel(hstring(LocalizationService::GetString(L"Lan_Probe"))),
        m_cancelLabel(hstring(LocalizationService::GetString(L"Dialog_Cancel"))),
        m_portText(hstring(std::to_wstring(::Osmium::Core::OsmiumSettings::DefaultLanPort))),
        m_listenPortText(hstring(std::to_wstring(::Osmium::Core::OsmiumSettings::DefaultLanPort))),
        m_status(hstring(LocalizationService::GetString(L"Lan_NoDevices")))
    {
        if (auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread())
        {
            m_hostingTimer = dispatcher.CreateTimer();
            m_hostingTimer.Interval(std::chrono::seconds(1));
            m_hostingTimer.IsRepeating(true);
            m_hostingTimer.Tick([weak = get_weak()](auto const&, auto const&)
                                {
                                    if (auto self = weak.get())
                                    {
                                        self->RefreshHostingState();
                                        static_cast<void>(self->RefreshAuthorizedControllersAsync());
                                    }
                                });
            m_hostingTimer.Start();
        }
    }

    LanDevicesViewModel::~LanDevicesViewModel()
    {
        if (m_hostingTimer) m_hostingTimer.Stop();
        m_scan.request_stop();
        for (auto& [fingerprint, cancellation] : m_pendingLanConnects) cancellation.request_stop();
        if (m_service) m_service->CancelPairing();
    }

    hstring LanDevicesViewModel::Title() const
    {
        const auto* peer = CurrentPeer();
        return m_peerDetailMode && peer ? hstring(peer->Name) : m_title;
    }

    hstring LanDevicesViewModel::SelectedPeerDetails() const
    {
        const auto* peer = CurrentPeer();
        if (!peer) return hstring(LocalizationService::GetString(L"Status_Offline"));
        const auto paired = LocalizationService::GetString(peer->IsPaired ? L"Lan_Paired" : L"Lan_Unpaired");
        return hstring(std::format(L"{}:{} - {}", peer->Address, peer->Port, paired));
    }

    hstring LanDevicesViewModel::SelectedPeerHint() const
    {
        const auto* peer = CurrentPeer();
        return hstring(LocalizationService::GetString(peer && peer->IsPaired ? L"Lan_ConnectHint" : L"Lan_PairHint"));
    }

    hstring LanDevicesViewModel::PeerActionLabel() const
    {
        const auto* peer = CurrentPeer();
        return hstring(LocalizationService::GetString(peer && peer->IsPaired ? L"Lan_Connect" : L"Lan_Pair"));
    }

    Microsoft::UI::Xaml::Visibility LanDevicesViewModel::PeerForgetVisibility() const noexcept
    {
        const auto* peer = CurrentPeer();
        return peer && peer->IsPaired ? Microsoft::UI::Xaml::Visibility::Visible :
            Microsoft::UI::Xaml::Visibility::Collapsed;
    }

    Microsoft::UI::Xaml::Visibility LanDevicesViewModel::ManagementVisibility() const noexcept
    {
        return m_peerDetailMode ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
    }

    Microsoft::UI::Xaml::Visibility LanDevicesViewModel::PeerDetailVisibility() const noexcept
    {
        return m_peerDetailMode ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
    }

    ::Osmium::Core::LanPeer const* LanDevicesViewModel::CurrentPeer() const noexcept
    {
        if (m_peerDetailMode && m_detailPeer) return &*m_detailPeer;
        if (m_selectedIndex < 0 || static_cast<std::size_t>(m_selectedIndex) >= m_peers.size()) return nullptr;
        return &m_peers[static_cast<std::size_t>(m_selectedIndex)];
    }

    void LanDevicesViewModel::NotifyPeerDetails()
    {
        Notify(L"Title");
        Notify(L"SelectedPeerName");
        Notify(L"SelectedPeerDetails");
        Notify(L"SelectedPeerHint");
        Notify(L"PeerActionLabel");
        Notify(L"PeerForgetVisibility");
        Notify(L"CanPeerAction");
        Notify(L"ManagementVisibility");
        Notify(L"PeerDetailVisibility");
    }

    void LanDevicesViewModel::ShowPeerDetails(::Osmium::Core::LanPeer peer)
    {
        const auto found = std::ranges::find(m_peers, peer.Fingerprint, &::Osmium::Core::LanPeer::Fingerprint);
        m_peerDetailMode = true;
        m_detailFingerprint = peer.Fingerprint;
        if (found == m_peers.end())
        {
            m_detailPeer = std::move(peer);
            m_selectedIndex = -1;
        }
        else
        {
            m_selectedIndex = static_cast<std::int32_t>(found - m_peers.begin());
            m_detailPeer = *found;
        }
        Notify(L"SelectedIndex");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        Notify(L"CanForget");
        NotifyPeerDetails();
    }

    void LanDevicesViewModel::LeavePeerDetails()
    {
        if (!m_peerDetailMode) return;
        m_peerDetailMode = false;
        m_detailFingerprint.clear();
        m_detailPeer.reset();
        if (m_selectedIndex < 0 && !m_peers.empty()) m_selectedIndex = 0;
        Notify(L"SelectedIndex");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        Notify(L"CanForget");
        NotifyPeerDetails();
    }

    void LanDevicesViewModel::ConnectionWindowOpened(std::wstring_view deviceId)
    {
        constexpr std::wstring_view LanPrefix = L"lan:";
        if (!deviceId.starts_with(LanPrefix)) return;
        if (m_pendingLanConnects.erase(std::wstring(deviceId.substr(LanPrefix.size()))) != 0)
        {
            Notify(L"CanConnect");
            Notify(L"CanPeerAction");
        }
    }

    void LanDevicesViewModel::SetService(std::shared_ptr<::Osmium::Core::LanRemoteService> service)
    {
        if (m_service == service) return;
        CancelRefresh();
        m_service = std::move(service);
        if (m_service)
        {
            const auto state = m_service->HostingState();
            m_listenPortText = hstring(std::to_wstring(state.Port));
            if (state.ConfiguredEnabled && !state.IsHosting)
                SetFeedback(hstring(LocalizationService::GetString(L"Lan_ErrorListen")));
        }
        Notify(L"ListenPortText");
        Notify(L"CanChangeHosting");
        RefreshHostingState();
        static_cast<void>(RefreshAuthorizedControllersAsync());
    }

    void LanDevicesViewModel::RefreshHostingState()
    {
        if (!m_service) return;
        const auto state = m_service->HostingState();
        const bool hostPipelineChanged = m_hostPipelineBusy != state.HostPipelineBusy;
        if (m_isHosting != state.IsHosting)
        {
            m_isHosting = state.IsHosting;
            Notify(L"IsHosting");
            Notify(L"CanOpenPairing");
        }
        if (m_remoteControlAllowed != state.RemoteControlAllowed || m_hostPipelineBusy != state.HostPipelineBusy ||
            m_acceptingNewPairs != state.AcceptingNewPairs || m_pairingBusy != state.PairingBusy)
        {
            m_remoteControlAllowed = state.RemoteControlAllowed;
            m_hostPipelineBusy = state.HostPipelineBusy;
            m_acceptingNewPairs = state.AcceptingNewPairs;
            m_pairingBusy = state.PairingBusy;
            Notify(L"CanOpenPairing");
        }
        if (hostPipelineChanged)
        {
            Notify(L"CanChangeHosting");
            Notify(L"CanPair");
            Notify(L"CanForget");
        }
        hstring pairingStatus;
        if (state.IsHosting && !state.RemoteControlAllowed)
            pairingStatus = hstring(LocalizationService::GetString(L"Lan_HostControlDisabled"));
        else if (state.AcceptingNewPairs)
            pairingStatus = hstring(LocalizationService::GetString(L"Lan_PairingWindowOpen"));
        if (m_pairingStatus != pairingStatus)
        {
            m_pairingStatus = pairingStatus;
            Notify(L"PairingStatus");
        }
        Notify(L"CanRevoke");
    }

    IAsyncAction LanDevicesViewModel::RefreshAuthorizedControllersAsync()
    {
        if (!m_service || m_authorizedRefreshInProgress) co_return;
        m_authorizedRefreshInProgress = true;
        const auto service = m_service;
        const auto weak = get_weak();
        const winrt::apartment_context ui;
        std::vector<::Osmium::Core::LanPeer> controllers;
        bool succeeded{};
        co_await winrt::resume_background();
        try
        {
            controllers = service->GetAuthorizedControllers();
            succeeded = true;
        }
        catch (...)
        {
        }
        try
        {
            co_await ui;
        }
        catch (...)
        {
            co_return;
        }
        auto self = weak.get();
        if (!self) co_return;
        self->m_authorizedRefreshInProgress = false;
        if (self->m_service == service && succeeded)
            self->UpdateAuthorizedControllers(std::move(controllers));
    }

    void LanDevicesViewModel::IsHosting(bool value)
    {
        if (value == m_isHosting || !m_service || m_isBusy || m_isPairing || m_pairingPending || m_pairingBusy) return;
        m_isHosting = value;
        Notify(L"IsHosting");
        Notify(L"CanOpenPairing");
        ApplyHosting(value);
    }

    void LanDevicesViewModel::ApplyHosting(bool enabled)
    {
        if (!m_service || m_isBusy || m_isPairing || m_pairingPending || m_pairingBusy) return;
        std::uint16_t port{};
        if (!::Osmium::Core::TryParseLanPort(
            std::wstring_view(m_listenPortText.c_str(), m_listenPortText.size()), port) || port < 1024)
        {
            SetFeedback(hstring(LocalizationService::GetString(L"Lan_ErrorListenPort")));
            RefreshHostingState();
            return;
        }

        const auto service = m_service;
        m_isBusy = true;
        Notify(L"IsBusy");
        Notify(L"CanForget");
        Notify(L"CanRevoke");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        SetFeedback({});

        std::wstring failureKey;
        try
        {
            service->SetHosting(enabled, port);
        }
        catch (LanRemoteException const& error)
        {
            failureKey = error.ResourceKey();
        }
        catch (...)
        {
            failureKey = L"Lan_ErrorListen";
        }

        m_isBusy = false;
        if (failureKey.empty()) m_listenPortText = hstring(std::to_wstring(port));
        RefreshHostingState();
        Notify(L"IsBusy");
        Notify(L"CanForget");
        Notify(L"CanRevoke");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        SetFeedback(failureKey.empty() ? hstring{} : hstring(LocalizationService::GetString(failureKey)));
    }

    void LanDevicesViewModel::ApplyLanPort()
    {
        ApplyHosting(m_isHosting);
    }

    void LanDevicesViewModel::OpenPairingWindow()
    {
        if (!m_service) return;
        if (m_service->OpenPairingWindow())
        {
            RefreshHostingState();
            SetFeedback({});
        }
        else
        {
            const auto state = m_service->HostingState();
            SetFeedback(hstring(LocalizationService::GetString(
                state.IsHosting && !state.RemoteControlAllowed ? L"Lan_HostControlDisabled" : L"Lan_ErrorBusy")));
        }
    }

    IAsyncAction LanDevicesViewModel::RefreshAsync()
    {
        if (!m_service || m_isBusy || m_isPairing || m_pairingPending) co_return;

        const winrt::apartment_context ui;

        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto service = m_service;
        const auto weak = get_weak();
        const hstring searchFailed{ LocalizationService::GetString(L"Lan_SearchFailed") };
        m_isBusy = true;
        SetCancelableOperation(true);
        Notify(L"IsBusy");
        Notify(L"CanForget");
        Notify(L"CanRevoke");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        SetStatus(hstring(LocalizationService::GetString(L"Lan_Searching")));

        std::vector<::Osmium::Core::LanPeer> peers;
        std::vector<::Osmium::Core::LanPeer> controllers;
        std::wstring failure;
        bool cancelled{};
        co_await winrt::resume_background();
        try
        {
            peers = service->RefreshDiscovery(cancellation);
            try
            {
                controllers = service->GetAuthorizedControllers();
            }
            catch (...)
            {
            }
        }
        catch (...)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled)
            {
                failure = searchFailed.c_str();
                try
                {
                    peers = service->GetDevices();
                    controllers = service->GetAuthorizedControllers();
                }
                catch (...)
                {
                }
            }
        }

        try
        {
            co_await ui;
        }
        catch (...)
        {
            co_return;
        }
        auto self = weak.get();
        if (!self) co_return;
        if (cancelled)
        {
            if (self->m_peers.empty())
                self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
            else
            {
                const std::array arguments{ std::to_wstring(self->m_peers.size()) };
                self->SetStatus(hstring(LocalizationService::Format(L"Lan_SearchCountFmt", arguments)));
            }
        }
        else
        {
            self->UpdateDevices(std::move(peers));
            self->UpdateAuthorizedControllers(std::move(controllers));
            if (!failure.empty()) self->SetStatus(hstring(failure));
            else if (self->m_peers.empty()) self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
            else
            {
                const std::array arguments{ std::to_wstring(self->m_peers.size()) };
                self->SetStatus(hstring(LocalizationService::Format(L"Lan_SearchCountFmt", arguments)));
            }
        }
        self->m_isBusy = false;
        self->SetCancelableOperation(false);
        self->Notify(L"IsBusy");
        self->Notify(L"CanForget");
        self->Notify(L"CanRevoke");
        self->Notify(L"CanPair");
        self->Notify(L"CanConnect");
    }

    IAsyncAction LanDevicesViewModel::ProbeAsync()
    {
        if (!m_service || m_isBusy || m_isPairing || m_pairingPending) co_return;
        const winrt::apartment_context ui;

        std::uint16_t port{};
        const std::wstring_view portText(m_portText.c_str(), m_portText.size());
        if (!::Osmium::Core::TryParseLanPort(portText, port))
        {
            SetStatus(hstring(LocalizationService::GetString(L"Lan_ErrorAddress")));
            co_return;
        }

        std::wstring address(m_addressText.c_str(), m_addressText.size());
        const auto service = m_service;
        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto weak = get_weak();
        m_isBusy = true;
        SetCancelableOperation(true);
        Notify(L"IsBusy");
        Notify(L"CanForget");
        Notify(L"CanRevoke");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        SetStatus(hstring(LocalizationService::GetString(L"Lan_Probing")));

        std::vector<::Osmium::Core::LanPeer> peers;
        std::vector<::Osmium::Core::LanPeer> controllers;
        std::wstring failureKey;
        std::optional<::Osmium::Core::LanPeer> probedPeer;
        std::wstring peerName;
        std::wstring peerAddress;
        bool cancelled{};
        co_await winrt::resume_background();
        try
        {
            probedPeer = service->Probe(std::move(address), port, cancellation);
            peerName = probedPeer->Name;
            peerAddress = probedPeer->Address;
            peers = service->GetDevices();
            controllers = service->GetAuthorizedControllers();
        }
        catch (LanRemoteException const& error)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = error.ResourceKey();
        }
        catch (...)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = L"Lan_ErrorUnavailable";
        }

        try
        {
            co_await ui;
        }
        catch (...)
        {
            co_return;
        }
        auto self = weak.get();
        if (!self) co_return;
        self->m_isBusy = false;
        self->SetCancelableOperation(false);
        self->Notify(L"IsBusy");
        self->Notify(L"CanForget");
        self->Notify(L"CanRevoke");
        self->Notify(L"CanPair");
        self->Notify(L"CanConnect");
        if (cancelled) co_return;
        if (!failureKey.empty())
        {
            self->SetStatus(hstring(LocalizationService::GetString(failureKey)));
            co_return;
        }

        self->UpdateDevices(std::move(peers));
        self->UpdateAuthorizedControllers(std::move(controllers));
        if (probedPeer) self->ShowPeerDetails(std::move(*probedPeer));
        const std::array arguments{ peerName, peerAddress };
        self->SetStatus(hstring(LocalizationService::Format(L"Lan_ProbeSuccessFmt", arguments)));
    }

    IAsyncAction LanDevicesViewModel::ConnectAsync()
    {
        if (!m_service || !CanConnect()) co_return;
        const winrt::apartment_context ui;

        const auto peer = m_peers[static_cast<std::size_t>(m_selectedIndex)];
        const auto service = m_service;
        const auto [pending, inserted] = m_pendingLanConnects.try_emplace(peer.Fingerprint);
        if (!inserted) co_return;
        const auto cancellation = pending->second.get_token();
        const auto weak = get_weak();
        ++m_connectCount;
        Notify(L"CanConnect");
        SetFeedback({});
        SetStatus(hstring(LocalizationService::GetString(L"Lan_Connecting")));

        std::wstring failureKey;
        bool cancelled{};
        std::vector<::Osmium::Core::LanPeer> peers;
        std::vector<::Osmium::Core::LanPeer> controllers;
        co_await winrt::resume_background();
        try
        {
            service->Connect(peer, cancellation);
        }
        catch (LanRemoteException const& error)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = error.ResourceKey();
        }
        catch (...)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = L"Lan_ErrorUnavailable";
        }
        try
        {
            peers = service->GetDevices();
            controllers = service->GetAuthorizedControllers();
        }
        catch (...)
        {
            if (!cancelled && failureKey.empty()) failureKey = L"Lan_ErrorStorage";
        }

        try
        {
            co_await ui;
        }
        catch (...)
        {
            co_return;
        }
        auto self = weak.get();
        if (!self) co_return;
        self->m_pendingLanConnects.erase(peer.Fingerprint);
        self->UpdateDevices(std::move(peers));
        self->UpdateAuthorizedControllers(std::move(controllers));
        self->RefreshHostingState();
        if (self->m_connectCount) --self->m_connectCount;
        self->Notify(L"CanConnect");
        if (cancelled) co_return;
        if (!failureKey.empty()) self->SetStatus(hstring(LocalizationService::GetString(failureKey)));
        else if (self->m_connectCount == 0)
            self->SetStatus(hstring(LocalizationService::GetString(L"Lan_ConnectionEnded")));
    }

    IAsyncAction LanDevicesViewModel::ForgetSelectedAsync(bool controller)
    {
        if (!m_service || (controller ? !CanRevoke() : !CanForget())) co_return;
        const auto peer = controller
            ? m_authorizedPeers[static_cast<std::size_t>(m_authorizedSelectedIndex)]
            : m_peers[static_cast<std::size_t>(m_selectedIndex)];
        const auto service = m_service;
        const auto weak = get_weak();
        const winrt::apartment_context ui;
        m_isBusy = true;
        Notify(L"IsBusy");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        Notify(L"CanForget");
        Notify(L"CanRevoke");

        bool removed{};
        std::wstring failureKey;
        std::vector<::Osmium::Core::LanPeer> peers;
        std::vector<::Osmium::Core::LanPeer> controllers;
        co_await winrt::resume_background();
        try
        {
            removed = service->Forget(peer.Fingerprint, controller);
        }
        catch (LanRemoteException const& error)
        {
            failureKey = error.ResourceKey();
        }
        catch (...)
        {
            failureKey = L"Lan_ErrorStorage";
        }
        try
        {
            peers = service->GetDevices();
        }
        catch (...)
        {
            if (failureKey.empty()) failureKey = L"Lan_ErrorStorage";
        }
        try
        {
            controllers = service->GetAuthorizedControllers();
        }
        catch (...)
        {
            if (failureKey.empty()) failureKey = L"Lan_ErrorStorage";
        }

        try
        {
            co_await ui;
        }
        catch (...)
        {
            co_return;
        }
        auto self = weak.get();
        if (!self) co_return;
        self->m_isBusy = false;
        self->UpdateDevices(std::move(peers));
        self->UpdateAuthorizedControllers(std::move(controllers));
        self->RefreshHostingState();
        self->Notify(L"IsBusy");
        self->Notify(L"CanPair");
        self->Notify(L"CanConnect");
        self->Notify(L"CanForget");
        self->Notify(L"CanRevoke");
        if (!failureKey.empty()) self->SetStatus(hstring(LocalizationService::GetString(failureKey)));
        else if (!removed) self->SetStatus(hstring(LocalizationService::GetString(L"Lan_ErrorNotPaired")));
    }

    bool LanDevicesViewModel::CanPair() const noexcept
    {
        return !m_isBusy && !m_isPairing && !m_pairingPending && m_selectedIndex >= 0 &&
            static_cast<std::size_t>(m_selectedIndex) < m_peers.size() &&
            !m_hostPipelineBusy &&
            m_peers[static_cast<std::size_t>(m_selectedIndex)].IsOnline &&
            !m_peers[static_cast<std::size_t>(m_selectedIndex)].IsPaired;
    }

    bool LanDevicesViewModel::CanConnect() const noexcept
    {
        return !IsBusy() && !m_pairingPending && m_selectedIndex >= 0 &&
            static_cast<std::size_t>(m_selectedIndex) < m_peers.size() &&
            m_peers[static_cast<std::size_t>(m_selectedIndex)].IsPaired &&
            !m_pendingLanConnects.contains(m_peers[static_cast<std::size_t>(m_selectedIndex)].Fingerprint);
    }

    bool LanDevicesViewModel::CanForget() const noexcept
    {
        return !IsBusy() && !m_pairingPending && !m_hostPipelineBusy && m_selectedIndex >= 0 &&
            static_cast<std::size_t>(m_selectedIndex) < m_peers.size() &&
            m_peers[static_cast<std::size_t>(m_selectedIndex)].IsPaired;
    }

    bool LanDevicesViewModel::CanRevoke() const noexcept
    {
        return !IsBusy() && !m_pairingPending && !m_hostPipelineBusy && m_authorizedSelectedIndex >= 0 &&
            static_cast<std::size_t>(m_authorizedSelectedIndex) < m_authorizedPeers.size();
    }

    hstring LanDevicesViewModel::SelectedPeerName() const
    {
        const auto* peer = CurrentPeer();
        return peer ? hstring(peer->Name) : hstring{};
    }

    hstring LanDevicesViewModel::SelectedControllerName() const
    {
        return m_authorizedSelectedIndex >= 0 && static_cast<std::size_t>(m_authorizedSelectedIndex) < m_authorizedPeers.size()
            ? hstring(m_authorizedPeers[static_cast<std::size_t>(m_authorizedSelectedIndex)].Name) : hstring{};
    }

    void LanDevicesViewModel::SelectedIndex(std::int32_t value)
    {
        if (value < -1 || (value >= 0 && static_cast<std::size_t>(value) >= m_peers.size())) value = -1;
        if (m_selectedIndex == value) return;
        m_selectedIndex = value;
        Notify(L"SelectedIndex");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        Notify(L"CanForget");
        Notify(L"SelectedPeerName");
        NotifyPeerDetails();
    }

    void LanDevicesViewModel::AuthorizedSelectedIndex(std::int32_t value)
    {
        if (value < -1 || (value >= 0 && static_cast<std::size_t>(value) >= m_authorizedPeers.size())) value = -1;
        if (m_authorizedSelectedIndex == value) return;
        m_authorizedSelectedIndex = value;
        Notify(L"AuthorizedSelectedIndex");
        Notify(L"CanRevoke");
        Notify(L"SelectedControllerName");
    }

    void LanDevicesViewModel::UpdateDevices(std::vector<::Osmium::Core::LanPeer> peers)
    {
        std::wstring selectedFingerprint = m_peerDetailMode ? m_detailFingerprint : std::wstring{};
        if (selectedFingerprint.empty() && m_selectedIndex >= 0 && static_cast<std::size_t>(m_selectedIndex) < m_peers.size())
            selectedFingerprint = m_peers[static_cast<std::size_t>(m_selectedIndex)].Fingerprint;
        m_peers = std::move(peers);
        m_devices.Clear();
        for (auto const& peer : m_peers)
        {
            const auto paired = LocalizationService::GetString(peer.IsPaired ? L"Lan_Paired" : L"Lan_Unpaired");
            const auto presence = LocalizationService::GetString(peer.IsOnline ? L"Lan_Online" : L"Lan_Offline");
            m_devices.Append(hstring(std::format(L"{}\n{}:{} · {} · {} · {}", peer.Name, peer.Address,
                                                 peer.Port, paired, presence, peer.Fingerprint.substr(0, 16))));
        }
        const auto selected = selectedFingerprint.empty() ? m_peers.end() :
            std::ranges::find(m_peers, selectedFingerprint, &::Osmium::Core::LanPeer::Fingerprint);
        m_selectedIndex = selected != m_peers.end() ? static_cast<std::int32_t>(selected - m_peers.begin()) :
            (m_peerDetailMode || m_peers.empty() ? -1 : 0);
        if (m_peerDetailMode)
        {
            if (selected != m_peers.end()) m_detailPeer = *selected;
            else if (m_detailPeer)
            {
                m_detailPeer->IsOnline = false;
                m_detailPeer->IsPaired = false;
            }
        }
        Notify(L"SelectedIndex");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        Notify(L"CanForget");
        NotifyPeerDetails();
    }

    void LanDevicesViewModel::UpdateAuthorizedControllers(std::vector<::Osmium::Core::LanPeer> controllers)
    {
        const bool unchanged = controllers.size() == m_authorizedPeers.size() &&
            std::ranges::equal(controllers, m_authorizedPeers, [](auto const& left, auto const& right)
                               {
                                   return left.Fingerprint == right.Fingerprint && left.Name == right.Name &&
                                       left.Address == right.Address && left.Port == right.Port;
                               });
        if (unchanged) return;
        std::wstring selectedFingerprint;
        if (m_authorizedSelectedIndex >= 0 && static_cast<std::size_t>(m_authorizedSelectedIndex) < m_authorizedPeers.size())
            selectedFingerprint = m_authorizedPeers[static_cast<std::size_t>(m_authorizedSelectedIndex)].Fingerprint;
        m_authorizedPeers = std::move(controllers);
        m_authorizedDevices.Clear();
        for (auto const& peer : m_authorizedPeers)
        {
            m_authorizedDevices.Append(hstring(std::format(L"{}\n{}:{} · {}", peer.Name, peer.Address,
                                                           peer.Port, peer.Fingerprint.substr(0, 16))));
        }
        m_authorizedStatus = m_authorizedPeers.empty()
            ? hstring(LocalizationService::GetString(L"Lan_NoAuthorizedControllers")) : hstring{};
        m_authorizedSelectedIndex = -1;
        if (!selectedFingerprint.empty())
        {
            const auto selected = std::ranges::find(m_authorizedPeers, selectedFingerprint, &::Osmium::Core::LanPeer::Fingerprint);
            if (selected != m_authorizedPeers.end())
                m_authorizedSelectedIndex = static_cast<std::int32_t>(selected - m_authorizedPeers.begin());
        }
        Notify(L"AuthorizedStatus");
        Notify(L"AuthorizedSelectedIndex");
        Notify(L"CanRevoke");
        Notify(L"SelectedControllerName");
    }

    IAsyncOperation<hstring> LanDevicesViewModel::BeginPairingAsync()
    {
        if (!m_service || !CanPair()) co_return hstring{};
        const winrt::apartment_context ui;

        const auto peer = m_peers[static_cast<std::size_t>(m_selectedIndex)];
        const auto service = m_service;
        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto weak = get_weak();
        m_isPairing = true;
        SetCancelableOperation(true);
        Notify(L"IsBusy");
        Notify(L"CanForget");
        Notify(L"CanRevoke");
        Notify(L"CanPair");
        Notify(L"CanConnect");
        SetStatus(hstring(LocalizationService::GetString(L"Lan_PairingStarting")));

        std::optional<::Osmium::Core::LanPairingPrompt> prompt;
        std::wstring failureKey;
        bool cancelled{};
        co_await winrt::resume_background();
        try
        {
            prompt = service->BeginPairing(peer, cancellation);
        }
        catch (LanRemoteException const& error)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = error.ResourceKey();
        }
        catch (...)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = L"Lan_ErrorUnavailable";
        }

        try
        {
            co_await ui;
        }
        catch (...)
        {
            co_return hstring{};
        }
        auto self = weak.get();
        if (!self) co_return hstring{};
        if (cancelled)
        {
            self->m_isPairing = false;
            self->SetCancelableOperation(false);
            self->Notify(L"IsBusy");
            self->Notify(L"CanForget");
            self->Notify(L"CanRevoke");
            self->Notify(L"CanPair");
            self->Notify(L"CanConnect");
            co_return hstring{};
        }
        if (!prompt)
        {
            self->m_isPairing = false;
            self->SetCancelableOperation(false);
            self->Notify(L"IsBusy");
            self->Notify(L"CanForget");
            self->Notify(L"CanRevoke");
            self->Notify(L"CanPair");
            self->Notify(L"CanConnect");
            self->SetStatus(hstring(LocalizationService::GetString(
                failureKey.empty() ? std::wstring_view(L"Lan_ErrorUnavailable") : std::wstring_view(failureKey))));
            co_return hstring{};
        }

        self->m_isPairing = false;
        self->m_pairingPending = true;
        self->m_pairingCancellation = prompt->Cancellation;
        self->m_pairingDeadline = prompt->Expires;
        self->Notify(L"IsBusy");
        self->Notify(L"CanPair");
        self->Notify(L"CanConnect");
        const std::array arguments{ prompt->PeerName, prompt->PeerAddress, prompt->Code };
        co_return hstring(LocalizationService::Format(L"Lan_PairOutgoingFmt", arguments));
    }

    IAsyncAction LanDevicesViewModel::CompletePairingAsync(bool approved)
    {
        if (!m_service || !m_pairingPending || m_isPairing) co_return;
        const winrt::apartment_context ui;

        const auto service = m_service;
        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto weak = get_weak();
        m_isPairing = true;
        SetCancelableOperation(true);
        Notify(L"IsBusy");
        Notify(L"CanForget");
        Notify(L"CanRevoke");
        Notify(L"CanPair");
        Notify(L"CanConnect");

        std::wstring failureKey;
        bool cancelled{};
        std::vector<::Osmium::Core::LanPeer> peers;
        co_await winrt::resume_background();
        try
        {
            service->CompletePairing(approved, cancellation);
        }
        catch (LanRemoteException const& error)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = error.ResourceKey();
        }
        catch (...)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failureKey = L"Lan_ErrorUnavailable";
        }
        try
        {
            peers = service->GetDevices();
        }
        catch (...)
        {
            if (failureKey.empty() && !cancelled) failureKey = L"Lan_ErrorStorage";
        }

        try
        {
            co_await ui;
        }
        catch (...)
        {
            co_return;
        }
        auto self = weak.get();
        if (!self) co_return;
        self->m_pairingPending = false;
        self->m_isPairing = false;
        self->SetCancelableOperation(false);
        self->m_pairingCancellation = {};
        self->m_pairingDeadline = {};
        self->UpdateDevices(std::move(peers));
        if (!cancelled)
        {
            if (!failureKey.empty()) self->SetStatus(hstring(LocalizationService::GetString(failureKey)));
            else self->SetStatus(hstring(LocalizationService::GetString(L"Lan_Paired")));
        }
        else if (self->m_peers.empty())
            self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
        self->Notify(L"IsBusy");
        self->Notify(L"CanForget");
        self->Notify(L"CanRevoke");
        self->Notify(L"CanPair");
        self->Notify(L"CanConnect");
    }

    void LanDevicesViewModel::CancelRefresh() noexcept
    {
        m_scan.request_stop();
        SetCancelableOperation(false);
        for (auto& [fingerprint, cancellation] : m_pendingLanConnects) cancellation.request_stop();
        if (m_service) m_service->CancelPairing();
        if (m_pairingPending)
        {
            m_pairingPending = false;
            m_pairingCancellation = {};
            m_pairingDeadline = {};
            Notify(L"IsBusy");
            Notify(L"CanPair");
            Notify(L"CanConnect");
        }
    }

    void LanDevicesViewModel::AddressText(hstring value)
    {
        if (m_addressText == value) return;
        m_addressText = std::move(value);
        Notify(L"AddressText");
    }

    void LanDevicesViewModel::PortText(hstring value)
    {
        if (m_portText == value) return;
        m_portText = std::move(value);
        Notify(L"PortText");
    }

    void LanDevicesViewModel::ListenPortText(hstring value)
    {
        if (m_listenPortText == value) return;
        m_listenPortText = std::move(value);
        Notify(L"ListenPortText");
    }

    void LanDevicesViewModel::SetStatus(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void LanDevicesViewModel::SetCancelableOperation(bool value)
    {
        if (m_cancelableOperation == value) return;
        m_cancelableOperation = value;
        Notify(L"CancelVisibility");
    }

    void LanDevicesViewModel::SetFeedback(hstring const& value)
    {
        if (m_feedback == value) return;
        m_feedback = value;
        Notify(L"Feedback");
    }

    void LanDevicesViewModel::Notify(hstring const& name)
    {
        m_propertyChanged(*this, PropertyChangedEventArgs{ name });
        if (name == L"IsBusy") m_propertyChanged(*this, PropertyChangedEventArgs{ L"CancelVisibility" });
        if (name == L"CanPair" || name == L"CanConnect")
            m_propertyChanged(*this, PropertyChangedEventArgs{ L"CanPeerAction" });
    }

    event_token LanDevicesViewModel::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void LanDevicesViewModel::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
