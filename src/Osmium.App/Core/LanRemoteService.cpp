module Osmium.Core.LanRemoteService;

import std;
import Osmium.Core.LanDiscovery;
import Osmium.Core.LanIdentityStore;
import Osmium.Core.LanNames;
import Osmium.Core.LanPairing;
import Osmium.Core.LanProtocol;

namespace Osmium::Core
{
    namespace
    {
        std::wstring FormatAddress(LanIPv4Address const& address)
        {
            return std::format(L"{}.{}.{}.{}", static_cast<unsigned>(address[0]),
                static_cast<unsigned>(address[1]), static_cast<unsigned>(address[2]), static_cast<unsigned>(address[3]));
        }
    }

    struct LanRemoteService::Impl final
    {
        struct DetectedPeer final
        {
            LanPeer Peer;
            std::chrono::steady_clock::time_point SeenAt;
        };

        struct PendingPairing final
        {
            LanChannel Channel;
            LanPeer Peer;
            std::wstring HostName;
            std::chrono::steady_clock::time_point Expires;
        };

        Impl(std::filesystem::path dataDirectory, std::wstring deviceName)
            : identities(std::move(dataDirectory)), localName(SanitizeLanName(deviceName))
        {
        }

        std::vector<LanPeer> RefreshDiscovery(std::stop_token cancellation)
        {
            auto peers = SearchLanPeers(cancellation);
            auto paired = identities.GetPeers(false);
            std::ranges::sort(paired, {}, &LanTrust::Name);
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(gate);
            Prune(now);
            for (auto& peer : peers)
            {
                if (!detected.contains(peer.Fingerprint) && detected.size() == MaxDiscoveredPeers) continue;
                auto fingerprint = peer.Fingerprint;
                detected.insert_or_assign(std::move(fingerprint), DetectedPeer{std::move(peer), now});
            }
            return BuildDevices(paired, now);
        }

        std::vector<LanPeer> GetDevices()
        {
            auto paired = identities.GetPeers(false);
            std::ranges::sort(paired, {}, &LanTrust::Name);
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(gate);
            Prune(now);
            return BuildDevices(paired, now);
        }

        std::vector<LanPeer> GetAuthorizedControllers()
        {
            auto controllers = identities.GetPeers(true);
            std::ranges::sort(controllers, {}, &LanTrust::Name);
            std::vector<LanPeer> peers;
            peers.reserve(controllers.size());
            for (auto const& trust : controllers) peers.push_back(FromTrust(trust));
            return peers;
        }

        LanPeer Probe(std::wstring address, std::uint16_t port, std::stop_token cancellation)
        {
            LanIPv4Address parsed{};
            if (port == 0 || !TryParseLanAddress(address, parsed)) throw LanRemoteException(L"Lan_ErrorAddress");
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            const auto& identity = identities.GetIdentity();
            auto channel = LanChannel::Connect({parsed, port}, identity, std::nullopt, cancellation, deadline);
            channel.Send(LanMessage::Probe, cancellation, deadline);
            auto nameBytes = channel.Expect(LanMessage::DeviceName, std::nullopt, cancellation, deadline);
            auto name = DecodeLanName(nameBytes);
            if (!name) throw std::invalid_argument("LAN peer name is invalid");
            const auto fingerprint = channel.PeerFingerprint();
            const auto saved = identities.Find(fingerprint, false);
            const auto remote = channel.Remote();
            LanPeer peer{fingerprint, saved ? saved->Name : std::move(*name), FormatAddress(remote.Address),
                remote.Port, saved.has_value(), true};
            RememberDetected(peer);
            return peer;
        }

        LanPairingPrompt BeginPairing(LanPeer peer, std::stop_token cancellation)
        {
            std::stop_token serviceCancellation;
            {
                std::lock_guard lock(gate);
                if (pairingActive || pendingPairing) throw LanRemoteException(L"Lan_ErrorBusy");
                pairingActive = true;
                pairingStop = std::stop_source{};
                serviceCancellation = pairingStop.get_token();
            }

            std::stop_source combinedSource;
            auto propagateStop = [&combinedSource] { combinedSource.request_stop(); };
            std::stop_callback callerStop(cancellation, propagateStop);
            std::stop_callback serviceStop(serviceCancellation, propagateStop);
            const auto operation = combinedSource.get_token();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            try
            {
                if (!identities.HasCapacity(peer.Fingerprint, false)) throw LanRemoteException(L"Lan_ErrorTrustFull");
                LanIPv4Address parsed{};
                if (peer.Port == 0 || !TryParseLanAddress(peer.Address, parsed)) throw LanRemoteException(L"Lan_ErrorAddress");
                const auto& identity = identities.GetIdentity();
                auto channel = LanChannel::Connect({parsed, peer.Port}, identity, peer.Fingerprint, operation, deadline);
                auto localNameBytes = EncodeLanName(localName);
                channel.Send(LanMessage::Pair, localNameBytes, operation, deadline);
                auto hostNameBytes = channel.Expect(LanMessage::DeviceName, std::nullopt, operation, deadline);
                auto hostName = DecodeLanName(hostNameBytes);
                if (!hostName) throw std::invalid_argument("LAN host name is invalid");
                auto code = ExchangeLanPairingCode(channel, identity, false, operation, deadline);
                const auto remote = channel.Remote();
                LanPairingPrompt prompt{*hostName, FormatAddress(remote.Address) + L":" +
                    std::to_wstring(remote.Port), code, false};
                PendingPairing pending{std::move(channel), std::move(peer), std::move(*hostName),
                    std::chrono::steady_clock::now() + std::chrono::seconds(90)};
                {
                    std::lock_guard lock(gate);
                    if (operation.stop_requested()) throw std::system_error(
                        std::make_error_code(std::errc::operation_canceled), "LAN pairing cancelled");
                    pendingPairing.emplace(std::move(pending));
                    pairingActive = false;
                }
                return prompt;
            }
            catch (...)
            {
                std::lock_guard lock(gate);
                pairingActive = false;
                pairingStop = std::stop_source{};
                throw;
            }
        }

        LanPeer CompletePairing(bool approved, std::stop_token cancellation)
        {
            std::optional<PendingPairing> pending;
            std::stop_token serviceCancellation;
            {
                std::lock_guard lock(gate);
                if (pairingActive || !pendingPairing) throw LanRemoteException(L"Lan_ErrorBusy");
                pairingActive = true;
                pending.emplace(std::move(*pendingPairing));
                pendingPairing.reset();
                serviceCancellation = pairingStop.get_token();
            }

            struct PairingReset final
            {
                Impl& Owner;
                ~PairingReset()
                {
                    std::lock_guard lock(Owner.gate);
                    Owner.pairingActive = false;
                    Owner.pairingStop = std::stop_source{};
                }
            } reset{*this};

            std::stop_source combinedSource;
            auto propagateStop = [&combinedSource] { combinedSource.request_stop(); };
            std::stop_callback callerStop(cancellation, propagateStop);
            std::stop_callback serviceStop(serviceCancellation, propagateStop);
            const auto operation = combinedSource.get_token();
            auto& state = *pending;
            if (operation.stop_requested()) throw std::system_error(
                std::make_error_code(std::errc::operation_canceled), "LAN pairing cancelled");
            if (std::chrono::steady_clock::now() >= state.Expires) throw LanRemoteException(L"Lan_ErrorTimeout");
            if (!approved)
            {
                state.Channel.Reject(LanRejection::Declined, operation, state.Expires);
                throw LanRemoteException(L"Lan_ErrorPairDeclined");
            }
            if (!identities.HasCapacity(state.Peer.Fingerprint, false))
            {
                state.Channel.Reject(LanRejection::TrustListFull, operation, state.Expires);
                throw LanRemoteException(L"Lan_ErrorTrustFull");
            }
            state.Channel.Send(LanMessage::PairApproved, operation, state.Expires);
            state.Channel.Expect(LanMessage::PairApproved, 0, operation, state.Expires);
            state.Channel.Expect(LanMessage::PairSaved, 0, operation, state.Expires);

            LanTrust trust{state.Peer.Fingerprint, state.HostName, false, state.Peer.Address, state.Peer.Port};
            if (!identities.TrySave(std::move(trust))) throw LanRemoteException(L"Lan_ErrorTrustFull");
            auto paired = state.Peer;
            paired.Name = state.HostName;
            paired.IsPaired = true;
            paired.IsOnline = true;
            RememberDetected(paired);
            return paired;
        }

        void CancelPairing() noexcept
        {
            std::optional<PendingPairing> abandoned;
            {
                std::lock_guard lock(gate);
                pairingStop.request_stop();
                if (pendingPairing)
                {
                    abandoned.emplace(std::move(*pendingPairing));
                    pendingPairing.reset();
                }
                if (!pairingActive) pairingStop = std::stop_source{};
            }
        }

        void Prune(std::chrono::steady_clock::time_point now)
        {
            std::erase_if(detected, [&](auto const& entry)
            {
                return now - entry.second.SeenAt >= DiscoveryLifetime;
            });
        }

        void RememberDetected(LanPeer peer)
        {
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(gate);
            Prune(now);
            auto found = detected.find(peer.Fingerprint);
            if (found == detected.end() && detected.size() == MaxDiscoveredPeers)
            {
                const auto oldest = std::ranges::min_element(detected, {},
                    [](auto const& entry) { return entry.second.SeenAt; });
                if (oldest != detected.end()) detected.erase(oldest);
            }
            const auto fingerprint = peer.Fingerprint;
            detected.insert_or_assign(fingerprint, DetectedPeer{std::move(peer), now});
        }

        std::vector<LanPeer> BuildDevices(std::span<LanTrust const> paired,
            std::chrono::steady_clock::time_point now) const
        {
            std::vector<LanPeer> devices;
            devices.reserve(std::min(MaxDiscoveredPeers, paired.size() + detected.size()));
            for (auto const& trust : paired)
            {
                const auto found = detected.find(trust.Fingerprint);
                if (found != detected.end() && now - found->second.SeenAt < DiscoveryLifetime)
                {
                    auto peer = found->second.Peer;
                    peer.Name = trust.Name;
                    peer.IsPaired = true;
                    devices.push_back(std::move(peer));
                }
                else
                {
                    devices.push_back(FromTrust(trust));
                }
            }

            std::vector<DetectedPeer const*> online;
            online.reserve(detected.size());
            for (auto const& [fingerprint, peer] : detected)
                if (now - peer.SeenAt < DiscoveryLifetime) online.push_back(&peer);
            std::ranges::sort(online, {}, [](DetectedPeer const* peer) -> std::wstring_view { return peer->Peer.Name; });
            for (auto const* peer : online)
            {
                if (devices.size() >= MaxDiscoveredPeers) break;
                if (std::ranges::any_of(paired, [&](LanTrust const& trust)
                    { return trust.Fingerprint == peer->Peer.Fingerprint; })) continue;
                devices.push_back(peer->Peer);
            }
            return devices;
        }

        static LanPeer FromTrust(LanTrust const& trust)
        {
            LanPeer peer;
            peer.Fingerprint = trust.Fingerprint;
            peer.Name = trust.Name;
            peer.Address = trust.Address;
            peer.Port = trust.Port;
            peer.IsPaired = true;
            return peer;
        }

        static constexpr std::size_t MaxDiscoveredPeers = 32;
        static constexpr auto DiscoveryLifetime = std::chrono::seconds(18);
        LanIdentityStore identities;
        std::wstring localName;
        std::mutex gate;
        std::map<std::wstring, DetectedPeer, std::less<>> detected;
        std::optional<PendingPairing> pendingPairing;
        std::stop_source pairingStop;
        bool pairingActive{};
    };

    LanRemoteService::LanRemoteService(std::filesystem::path dataDirectory, std::wstring localDeviceName)
        : impl_(std::make_unique<Impl>(std::move(dataDirectory), std::move(localDeviceName)))
    {
    }

    LanRemoteService::~LanRemoteService() = default;

    std::vector<LanPeer> LanRemoteService::RefreshDiscovery(std::stop_token cancellation)
    {
        return impl_->RefreshDiscovery(cancellation);
    }

    std::vector<LanPeer> LanRemoteService::GetDevices()
    {
        return impl_->GetDevices();
    }

    std::vector<LanPeer> LanRemoteService::GetAuthorizedControllers()
    {
        return impl_->GetAuthorizedControllers();
    }

    LanPeer LanRemoteService::Probe(std::wstring address, std::uint16_t port, std::stop_token cancellation)
    {
        return impl_->Probe(std::move(address), port, cancellation);
    }

    LanPairingPrompt LanRemoteService::BeginPairing(LanPeer peer, std::stop_token cancellation)
    {
        return impl_->BeginPairing(std::move(peer), cancellation);
    }

    LanPeer LanRemoteService::CompletePairing(bool approved, std::stop_token cancellation)
    {
        return impl_->CompletePairing(approved, cancellation);
    }

    void LanRemoteService::CancelPairing() noexcept
    {
        impl_->CancelPairing();
    }
}
