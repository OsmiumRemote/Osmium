module Osmium.Core.LanRemoteService;

import std;
import Osmium.Core.LanDiscovery;
import Osmium.Core.LanIdentityStore;

namespace Osmium::Core
{
    struct LanRemoteService::Impl final
    {
        struct DetectedPeer final
        {
            LanPeer Peer;
            std::chrono::steady_clock::time_point SeenAt;
        };

        explicit Impl(std::filesystem::path dataDirectory) : identities(std::move(dataDirectory)) { }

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

        void Prune(std::chrono::steady_clock::time_point now)
        {
            std::erase_if(detected, [&](auto const& entry)
            {
                return now - entry.second.SeenAt >= DiscoveryLifetime;
            });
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
        std::mutex gate;
        std::map<std::wstring, DetectedPeer, std::less<>> detected;
    };

    LanRemoteService::LanRemoteService(std::filesystem::path dataDirectory)
        : impl_(std::make_unique<Impl>(std::move(dataDirectory)))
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
}
