export module Osmium.Core.DirectRelayRecovery;

import std;
import winrt_base;
import Osmium.Core.Engine;
import Osmium.Core.SignalingClient;
import Osmium.Core.CloudRelayTransport;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.LoggingService;

export namespace Osmium::Core
{
    // Owns the relay socket and recovery worker, never the native transport.
    // Stop must complete before the coordinator destroys the transport.
    class DirectRelayRecovery final
    {
        using Clock = std::chrono::steady_clock;
        struct EffectiveSettings final
        {
            RemoteConnectionMode ConnectionMode{ RemoteConnectionMode::Auto };
            int P2pPunchTimeoutMs{ 1800 }, P2pMaxAttempts{ 2 };
            bool KcpAllowed{ true }, RelayAutoUpgrade{ true };
            int RelayUpgradeInitialDelayMs{ 1000 }, RelayUpgradeIntervalMs{ 15000 };
            int RelayConnectTimeoutMs{ 12000 };
        };

        static EffectiveSettings BuildSettings(OsmiumSettings const& settings) noexcept
        {
            return { settings.ConnectionMode, settings.EffectiveP2pPunchTimeoutMs(), settings.EffectiveP2pMaxAttempts(),
                settings.EffectiveKcpAllowed(), settings.EffectiveRelayAutoUpgrade(settings.ConnectionMode == RemoteConnectionMode::RelayOnly),
                settings.EffectiveRelayUpgradeInitialDelayMs(), settings.EffectiveRelayUpgradeIntervalMs(),
                settings.EffectiveRelayConnectTimeoutMs() };
        }
    public:
        DirectRelayRecovery(Engine& engine, SignalingClient& signaling, LoggingService& logging,
            Engine::Transport transport, std::wstring sessionId, std::span<std::uint8_t const> token,
            int role, OsmiumSettings settings, std::shared_ptr<std::atomic_bool> automaticFallback = {})
            : engine_(engine), signaling_(signaling), logging_(logging), transport_(std::move(transport)),
              sessionId_(std::move(sessionId)), role_(role), settings_(BuildSettings(settings)),
              automaticFallback_(automaticFallback ? std::move(automaticFallback) :
                  std::make_shared<std::atomic_bool>(settings.AutomaticRelayFallback))
        {
            if (token.size() != token_.size()) throw std::invalid_argument("Invalid session token");
            std::ranges::copy(token, token_.begin());
        }

        ~DirectRelayRecovery() { Stop(); }
        DirectRelayRecovery(DirectRelayRecovery const&) = delete;
        DirectRelayRecovery& operator=(DirectRelayRecovery const&) = delete;

        void Offer(RelayFallbackRoute const& route)
        {
            if (route.Channel != L"video" || cancellation_.stop_requested()) return;
            {
                std::lock_guard lock(mutex_);
                if (route.Queued) queued_ = true;
                else
                {
                    if (offers_.size() == 4) offers_.pop_front();
                    offers_.push_back(route);
                }
            }
            changed_.notify_all();
        }

        void BridgeHints(int delay, bool sameNetwork, bool kcp)
        {
            std::lock_guard lock(mutex_);
            punchDelay_ = delay;
            sameNetwork_ = sameNetwork;
            kcp_ = kcp;
        }

        void UpdateSettings(OsmiumSettings const& settings)
        {
            {
                std::lock_guard lock(mutex_);
                settings_ = BuildSettings(settings);
                engine_.SetTransportKcp(transport_, kcp_ && settings_.KcpAllowed && engine_.TransportRoute(transport_) != 4);
            }
            changed_.notify_all();
        }

        bool Establish(std::wstring_view candidates, bool relayOnly)
        {
            EffectiveSettings settings;
            {
                std::lock_guard lock(mutex_);
                settings = settings_;
                relayOnly_ = relayOnly;
                const auto mode = settings.ConnectionMode;
                relayAllowed_ = mode == RemoteConnectionMode::Auto || mode == RemoteConnectionMode::RelayOnly || (relayOnly && role_ == 1);
                engine_.ConfigurePunchHint(transport_, punchDelay_, sameNetwork_);
                engine_.SetTransportKcp(transport_, kcp_ && settings.KcpAllowed && engine_.TransportRoute(transport_) != 4);
            }
            if (relayOnly && !relayAllowed_) return false;
            if (!relayOnly)
            {
                for (int attempt = 0; attempt < settings.P2pMaxAttempts && !cancellation_.stop_requested(); ++attempt)
                {
                    if (engine_.ConnectPeer(transport_, token_, role_, candidates,
                        settings.P2pPunchTimeoutMs)) return true;
                }
            }
            if (!relayAllowed_ && role_ == 1)
            {
                std::unique_lock lock(mutex_);
                changed_.wait_until(lock, cancellation_.get_token(), created_ + std::chrono::seconds(35),
                    [] { return false; });
                relayAllowed_ = true;
            }
            return relayAllowed_ && !cancellation_.stop_requested() && WaitForRelay();
        }

        void Start()
        {
            if (recovery_.joinable() || !relayAllowed_ || cancellation_.stop_requested()) return;
            recovery_ = std::jthread([this](std::stop_token stop)
            {
                try
                {
                    winrt::init_apartment(winrt::apartment_type::multi_threaded);
                    try { Run(stop); }
                    catch (std::exception const& error) { logging_.Warn(std::string("Relay recovery failed: ") + error.what()); }
                    catch (...) { logging_.Warn("Relay recovery failed"); }
                    winrt::uninit_apartment();
                }
                catch (...) {}
            });
        }

        void SetAutomaticRelayFallback(bool enabled) noexcept
        {
            automaticFallback_->store(enabled, std::memory_order_release);
            try { engine_.SetAutomaticRelayFallback(transport_, enabled); } catch (...) {}
            changed_.notify_all();
        }

        void Cancel() noexcept
        {
            cancellation_.request_stop();
            changed_.notify_all();
        }

        void Stop() noexcept
        {
            Cancel();
            if (recovery_.joinable())
            {
                recovery_.request_stop();
                recovery_.join();
            }
            if (relay_) relay_->Close();
            relay_.reset();
        }

    private:
        bool ConnectOffer(RelayFallbackRoute const& route)
        {
            const auto settings = SettingsSnapshot();
            if (cancellation_.stop_requested() || route.Unavailable || route.RelayToken.empty()) return false;
            if (route.Replacement) // The old route must remain active until a switch-commit handshake exists.
            {
                signaling_.SendRelayRouteStatus(route, L"failed");
                return false;
            }
            const bool authenticated = !route.RouteId.empty();
            const auto uri = CloudRelayTransport::BuildRelayUri(signaling_.ServerUrl(), route.RelayPath,
                sessionId_, role_ == 1 ? L"client" : L"host", route.RelayToken,
                authenticated ? std::optional<std::wstring_view>(route.RouteId) : std::nullopt);
            auto relay = std::make_unique<CloudRelayTransport>(engine_, logging_, transport_, L"Relay");
            const auto timeout = std::chrono::milliseconds(settings.RelayConnectTimeoutMs);
            if (!relay->Connect(uri, token_, role_, timeout, &signaling_, authenticated ? &route : nullptr,
                authenticated ? std::wstring_view(route.RelayToken) : std::wstring_view{}, cancellation_.get_token()))
            {
                relay->Close();
                if (authenticated) signaling_.SendRelayRouteStatus(route, L"failed");
                return false;
            }
            relay_ = std::move(relay);
            activeRoute_ = route;
            if (authenticated) signaling_.SendRelayRouteStatus(route, L"ready");
            const auto [host, port] = signaling_.StunEndpoint();
            engine_.ConfigureRelayUpgrade(transport_, settings.RelayAutoUpgrade && !relayOnly_, host, port,
                settings.RelayUpgradeInitialDelayMs, settings.RelayUpgradeIntervalMs);
            return true;
        }

        std::optional<RelayFallbackRoute> TakeOffer()
        {
            std::lock_guard lock(mutex_);
            if (offers_.empty()) return std::nullopt;
            auto route = std::move(offers_.front());
            offers_.pop_front();
            return route;
        }

        bool WaitForRelay()
        {
            const auto start = Clock::now();
            auto nextRequest = start;
            while (!cancellation_.stop_requested())
            {
                if (auto route = TakeOffer())
                {
                    if (route->Unavailable) return false;
                    if (ConnectOffer(*route)) return true;
                }
                const auto now = Clock::now();
                {
                    std::lock_guard lock(mutex_);
                    if (now - start >= (queued_ ? std::chrono::seconds(135) : std::chrono::seconds(30))) return false;
                }
                if (now >= nextRequest)
                {
                    signaling_.SendRelayFallback(sessionId_, L"video");
                    nextRequest = now + std::chrono::seconds(6);
                }
                std::unique_lock lock(mutex_);
                changed_.wait_for(lock, cancellation_.get_token(), std::chrono::milliseconds(200),
                    [this] { return !offers_.empty(); });
            }
            return false;
        }

        void Run(std::stop_token stop)
        {
            auto nextRequest = Clock::now();
            while (!stop.stop_requested() && !cancellation_.stop_requested())
            {
                const auto nativeState = engine_.DirectRecoveryState(transport_);
                const auto now = Clock::now();
                if (relay_ && (!relay_->IsConnected() || relay_->IsSilent()))
                {
                    if (relay_->IsConnected()) logging_.Warn("Cloud relay became silent; requesting a replacement route");
                    relay_->Close();
                    relay_.reset();
                    if (activeRoute_ && !activeRoute_->RouteId.empty())
                        signaling_.SendRelayRouteStatus(*activeRoute_, L"failed");
                    activeRoute_.reset();
                    if (!WaitForRelay()) return;
                }
                else if (!relay_ && (role_ == 2 || (nativeState == 2 && automaticFallback_->load(std::memory_order_acquire))))
                {
                    if (auto route = TakeOffer()) ConnectOffer(*route);
                    if (!relay_ && role_ == 1 && automaticFallback_->load(std::memory_order_acquire) &&
                        nativeState == 2 && signaling_.IsConnected() && now >= nextRequest)
                    {
                        signaling_.SendRelayFallback(sessionId_, L"video");
                        nextRequest = now + std::chrono::seconds(4);
                    }
                }
                else if (relay_)
                {
                    if (auto route = TakeOffer(); route && route->Replacement)
                        signaling_.SendRelayRouteStatus(*route, L"failed");
                }
                if (!relay_ && nativeState == 0) return;
                std::unique_lock lock(mutex_);
                changed_.wait_for(lock, cancellation_.get_token(), std::chrono::milliseconds(200), [] { return false; });
            }
        }

        Engine& engine_;
        SignalingClient& signaling_;
        LoggingService& logging_;
        Engine::Transport transport_;
        std::wstring sessionId_;
        std::array<std::uint8_t, 16> token_{};
        int role_;
        EffectiveSettings settings_;
        Clock::time_point created_{Clock::now()};
        std::stop_source cancellation_;
        std::mutex mutex_;
        std::condition_variable_any changed_;
        std::deque<RelayFallbackRoute> offers_;
        bool queued_{};
        int punchDelay_{};
        bool sameNetwork_{}, kcp_{};
        bool relayOnly_{}, relayAllowed_{};
        std::shared_ptr<std::atomic_bool> automaticFallback_;
        std::unique_ptr<CloudRelayTransport> relay_;
        std::optional<RelayFallbackRoute> activeRoute_;
        std::jthread recovery_;

        EffectiveSettings SettingsSnapshot()
        {
            std::lock_guard lock(mutex_);
            return settings_;
        }
    };
}
