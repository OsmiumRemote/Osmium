#include "XamlWorkaround.h"
#include "ViewModels/LanDevicesViewModel.h"
#if __has_include("ViewModels/LanDevicesViewModel.g.cpp")
#include "ViewModels/LanDevicesViewModel.g.cpp"
#endif

import std;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.LanRemoteService;
import Osmium.Core.LanProtocol;
import Osmium.Core.LanNetwork;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.SettingsService;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;
    using ::Osmium::Core::LanRemoteException;
    using ::Osmium::Core::LocalizationService;

    LanDevicesViewModel::LanDevicesViewModel()
        : m_title(hstring(LocalizationService::GetString(L"Lan_Title"))),
          m_refreshLabel(hstring(LocalizationService::GetString(L"Lan_Refresh"))),
          m_pairLabel(hstring(LocalizationService::GetString(L"Lan_Pair"))),
          m_manualTitle(hstring(LocalizationService::GetString(L"Lan_ManualTitle"))),
          m_addressLabel(hstring(LocalizationService::GetString(L"Lan_HostAddress"))),
          m_portLabel(hstring(LocalizationService::GetString(L"Lan_Port"))),
          m_probeLabel(hstring(LocalizationService::GetString(L"Lan_Probe"))),
          m_portText(hstring(std::to_wstring(::Osmium::Core::OsmiumSettings::DefaultLanPort))),
          m_status(hstring(LocalizationService::GetString(L"Lan_NoDevices")))
    {
        const SettingsService settings(::Osmium::Core::ExecutableDirectory());
        auto profile = settings.ReadLocalProfile();
        m_service = std::make_shared<::Osmium::Core::LanRemoteService>(settings.DataDirectory(),
            std::move(profile.deviceName));
    }

    LanDevicesViewModel::~LanDevicesViewModel()
    {
        m_scan.request_stop();
        m_service->CancelPairing();
    }

    IAsyncAction LanDevicesViewModel::RefreshAsync()
    {
        if (m_isBusy || m_isPairing || m_pairingPending) co_return;

        const auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        if (!dispatcher) co_return;

        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto service = m_service;
        const auto weak = get_weak();
        const hstring searchFailed{LocalizationService::GetString(L"Lan_SearchFailed")};
        m_isBusy = true;
        Notify(L"IsBusy");
        Notify(L"CanPair");
        SetStatus(hstring(LocalizationService::GetString(L"Lan_Searching")));

        std::vector<::Osmium::Core::LanPeer> peers;
        std::wstring failure;
        bool cancelled{};
        co_await winrt::resume_background();
        try
        {
            peers = service->RefreshDiscovery(cancellation);
        }
        catch (...)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled)
            {
                failure = searchFailed.c_str();
                try { peers = service->GetDevices(); }
                catch (...) { }
            }
        }

        try { co_await winrt::resume_foreground(dispatcher); }
        catch (...) { co_return; }
        auto self = weak.get();
        if (!self) co_return;
        if (cancelled)
        {
            if (self->m_peers.empty())
                self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
            else
            {
                const std::array arguments{std::to_wstring(self->m_peers.size())};
                self->SetStatus(hstring(LocalizationService::Format(L"Lan_SearchCountFmt", arguments)));
            }
        }
        else
        {
            self->UpdateDevices(std::move(peers));
            if (!failure.empty()) self->SetStatus(hstring(failure));
            else if (self->m_peers.empty()) self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
            else
            {
                const std::array arguments{std::to_wstring(self->m_peers.size())};
                self->SetStatus(hstring(LocalizationService::Format(L"Lan_SearchCountFmt", arguments)));
            }
        }
        self->m_isBusy = false;
        self->Notify(L"IsBusy");
        self->Notify(L"CanPair");
    }

    IAsyncAction LanDevicesViewModel::ProbeAsync()
    {
        if (m_isBusy || m_isPairing || m_pairingPending) co_return;
        const auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        if (!dispatcher) co_return;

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
        Notify(L"IsBusy");
        Notify(L"CanPair");
        SetStatus(hstring(LocalizationService::GetString(L"Lan_Probing")));

        std::vector<::Osmium::Core::LanPeer> peers;
        std::wstring failureKey;
        std::wstring fingerprint;
        std::wstring peerName;
        std::wstring peerAddress;
        bool cancelled{};
        co_await winrt::resume_background();
        try
        {
            auto peer = service->Probe(std::move(address), port, cancellation);
            fingerprint = peer.Fingerprint;
            peerName = peer.Name;
            peerAddress = peer.Address;
            peers = service->GetDevices();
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

        try { co_await winrt::resume_foreground(dispatcher); }
        catch (...) { co_return; }
        auto self = weak.get();
        if (!self) co_return;
        self->m_isBusy = false;
        self->Notify(L"IsBusy");
        self->Notify(L"CanPair");
        if (cancelled) co_return;
        if (!failureKey.empty())
        {
            self->SetStatus(hstring(LocalizationService::GetString(failureKey)));
            co_return;
        }

        self->UpdateDevices(std::move(peers));
        for (std::size_t index = 0; index < self->m_peers.size(); ++index)
        {
            if (self->m_peers[index].Fingerprint == fingerprint)
            {
                self->SelectedIndex(static_cast<std::int32_t>(index));
                break;
            }
        }
        const std::array arguments{peerName, peerAddress};
        self->SetStatus(hstring(LocalizationService::Format(L"Lan_ProbeSuccessFmt", arguments)));
    }

    bool LanDevicesViewModel::CanPair() const noexcept
    {
        return !m_isBusy && !m_isPairing && !m_pairingPending && m_selectedIndex >= 0 &&
            static_cast<std::size_t>(m_selectedIndex) < m_peers.size() &&
            m_peers[static_cast<std::size_t>(m_selectedIndex)].IsOnline &&
            !m_peers[static_cast<std::size_t>(m_selectedIndex)].IsPaired;
    }

    void LanDevicesViewModel::SelectedIndex(std::int32_t value)
    {
        if (value < -1 || (value >= 0 && static_cast<std::size_t>(value) >= m_peers.size())) value = -1;
        if (m_selectedIndex == value) return;
        m_selectedIndex = value;
        Notify(L"SelectedIndex");
        Notify(L"CanPair");
    }

    void LanDevicesViewModel::UpdateDevices(std::vector<::Osmium::Core::LanPeer> peers)
    {
        m_peers = std::move(peers);
        m_devices.Clear();
        for (auto const& peer : m_peers)
        {
            const auto paired = LocalizationService::GetString(peer.IsPaired ? L"Lan_Paired" : L"Lan_Unpaired");
            const auto presence = LocalizationService::GetString(peer.IsOnline ? L"Lan_Online" : L"Lan_Offline");
            m_devices.Append(hstring(std::format(L"{}\n{}:{} · {} · {} · {}", peer.Name, peer.Address,
                peer.Port, paired, presence, peer.Fingerprint.substr(0, 16))));
        }
        m_selectedIndex = m_peers.empty() ? -1 : 0;
        Notify(L"SelectedIndex");
        Notify(L"CanPair");
    }

    IAsyncOperation<hstring> LanDevicesViewModel::BeginPairingAsync()
    {
        if (!CanPair()) co_return hstring{};
        const auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        if (!dispatcher) co_return hstring{};

        const auto peer = m_peers[static_cast<std::size_t>(m_selectedIndex)];
        const auto service = m_service;
        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto weak = get_weak();
        m_isPairing = true;
        Notify(L"IsBusy");
        Notify(L"CanPair");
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

        try { co_await winrt::resume_foreground(dispatcher); }
        catch (...) { co_return hstring{}; }
        auto self = weak.get();
        if (!self) co_return hstring{};
        self->m_isPairing = false;
        self->Notify(L"IsBusy");
        self->Notify(L"CanPair");
        if (cancelled) co_return hstring{};
        if (!prompt)
        {
            self->SetStatus(hstring(LocalizationService::GetString(
                failureKey.empty() ? std::wstring_view(L"Lan_ErrorUnavailable") : std::wstring_view(failureKey))));
            co_return hstring{};
        }

        self->m_pairingPending = true;
        self->Notify(L"CanPair");
        const std::array arguments{prompt->PeerName, prompt->PeerAddress, prompt->Code};
        co_return hstring(LocalizationService::Format(L"Lan_PairOutgoingFmt", arguments));
    }

    IAsyncAction LanDevicesViewModel::CompletePairingAsync(bool approved)
    {
        if (!m_pairingPending || m_isPairing) co_return;
        const auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        if (!dispatcher) co_return;

        const auto service = m_service;
        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto weak = get_weak();
        m_isPairing = true;
        Notify(L"IsBusy");
        Notify(L"CanPair");

        std::wstring failureKey;
        bool cancelled{};
        std::vector<::Osmium::Core::LanPeer> peers;
        co_await winrt::resume_background();
        try { service->CompletePairing(approved, cancellation); }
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
        try { peers = service->GetDevices(); }
        catch (...) { if (failureKey.empty() && !cancelled) failureKey = L"Lan_ErrorStorage"; }

        try { co_await winrt::resume_foreground(dispatcher); }
        catch (...) { co_return; }
        auto self = weak.get();
        if (!self) co_return;
        self->m_pairingPending = false;
        self->m_isPairing = false;
        self->UpdateDevices(std::move(peers));
        if (!cancelled)
        {
            if (!failureKey.empty()) self->SetStatus(hstring(LocalizationService::GetString(failureKey)));
            else self->SetStatus(hstring(LocalizationService::GetString(L"Lan_Paired")));
        }
        else if (self->m_peers.empty())
            self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
        self->Notify(L"IsBusy");
        self->Notify(L"CanPair");
    }

    void LanDevicesViewModel::CancelRefresh() noexcept
    {
        m_scan.request_stop();
        m_service->CancelPairing();
        if (m_pairingPending)
        {
            m_pairingPending = false;
            Notify(L"CanPair");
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

    void LanDevicesViewModel::SetStatus(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void LanDevicesViewModel::Notify(hstring const& name)
    {
        m_propertyChanged(*this, PropertyChangedEventArgs{name});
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
