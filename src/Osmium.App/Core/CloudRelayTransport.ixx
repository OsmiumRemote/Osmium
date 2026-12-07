export module Osmium.Core.CloudRelayTransport;

import std;
import Osmium.Core.Engine;
import Osmium.Core.LoggingService;
import Osmium.Core.SignalingClient;

export namespace Osmium::Core
{
    struct RelayConnectionInfo final
    {
        std::wstring Endpoint, Location, NodeLabel, Isp;
    };

    class CloudRelayTransport final
    {
    public:
        CloudRelayTransport(Engine& engine, LoggingService& logging, Engine::Transport transport,
            std::wstring endpointLabel = L"Relay");
        ~CloudRelayTransport();
        CloudRelayTransport(CloudRelayTransport const&) = delete;
        CloudRelayTransport& operator=(CloudRelayTransport const&) = delete;

        static std::wstring BuildRelayUri(std::wstring_view signalingOrigin, std::wstring_view relayPath,
            std::wstring_view sessionId, std::wstring_view role, std::wstring_view relayToken,
            std::optional<std::wstring_view> routeId = std::nullopt);
        bool Connect(std::wstring_view relayUri, std::span<std::uint8_t const, 16> sessionToken,
            std::int32_t localRole, std::chrono::milliseconds peerReadyTimeout, SignalingClient* signaling = nullptr,
            RelayFallbackRoute const* route = nullptr, std::wstring_view ticket = {},
            std::stop_token cancellation = {});
        std::optional<RelayConnectionInfo> ConnectionInfo() const;
        std::wstring EndpointLabel() const;
        void Close() noexcept;

    private:
        bool QueuePacket(std::span<std::uint8_t const> bytes, std::int32_t dropGroupId) noexcept;
        bool ReceiveText(std::wstring& text, std::chrono::steady_clock::time_point deadline, std::stop_token cancellation);
        void SendLoop(std::stop_token stopToken);
        void ReceiveLoop(std::stop_token stopToken);
        void HandleText(std::wstring_view text);
        void Log(std::string message) noexcept;

        Engine& engine_;
        LoggingService& logging_;
        Engine::Transport transport_;
        std::wstring endpointLabel_;
        mutable std::mutex mutex_;
        std::condition_variable_any changed_;
        std::deque<std::vector<std::uint8_t>> sendQueue_;
        std::size_t queuedBytes_{};
        void* webSocket_{};
        std::optional<RelayConnectionInfo> connectionInfo_;
        std::optional<RelayFallbackRoute> route_;
        std::array<std::uint8_t, 16> sessionToken_{};
        std::int32_t localRole_{};
        std::atomic_bool connected_{};
        std::atomic_bool peerReady_{};
        std::atomic_bool closed_{};
        std::jthread sender_;
        std::jthread receiver_;
    };
}
