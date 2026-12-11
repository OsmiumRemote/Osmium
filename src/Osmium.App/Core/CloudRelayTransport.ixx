export module Osmium.Core.CloudRelayTransport;

import std;
import Osmium.Core.Engine;
import Osmium.Core.LoggingService;
import Osmium.Core.SignalingClient;
import Osmium.Core.RelaySendWindow;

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
        bool IsConnected() const noexcept { return connected_ && peerReady_ && !closed_; }
        bool IsSilent() const noexcept;
        static void ConfigureAdvancedTuning(int maxVideoQueueKb, int maxSendWindowKb, int silenceTimeoutMs) noexcept;
        static int AdvancedSilenceTimeoutMs() noexcept;
        std::int64_t LastReceiveTick() const noexcept { return lastReceiveTick_.load(std::memory_order_relaxed); }
        void Close() noexcept;

    private:
        struct Packet
        {
            std::vector<std::uint8_t> Bytes;
            int Group{};
            std::uint64_t QueuedAt{};
        };

        bool QueuePacket(std::span<std::uint8_t const> bytes, std::int32_t dropGroupId) noexcept;
        bool BindNative();
        void SendLoop(std::stop_token stopToken);
        void ReceiveLoop(std::stop_token stopToken);
        void HandleText(std::wstring_view text);
        void RecordReceivedBatch(std::size_t bytes);
        void Log(std::string message) noexcept;
        void ClearQueues();

        Engine& engine_;
        LoggingService& logging_;
        Engine::Transport transport_;
        std::wstring endpointLabel_;
        static inline std::atomic<int> advancedMaxVideoQueueBytes_{ 512 * 1024 };
        static inline std::atomic<int> advancedMaxSendWindowBytes_{ 1024 * 1024 };
        static inline std::atomic<int> advancedSilenceTimeoutMs_{ 4000 };
        mutable std::mutex mutex_;
        std::condition_variable_any changed_;
        std::deque<Packet> controlQueue_, audioQueue_, videoQueue_;
        std::size_t controlBytes_{}, videoBytes_{};
        int droppedVideoGroup_{};
        RelaySendWindow sendWindow_;
        std::atomic_bool flowControl_{};
        std::atomic<std::int64_t> pendingAckBytes_{};
        std::int64_t receivedBytes_{}, lastAckBytes_{};
        std::uint64_t lastAckTick_{};
        std::atomic<std::int64_t> lastReceiveTick_{};
        void* httpSession_{};
        void* httpConnection_{};
        void* webSocket_{};
        std::optional<RelayConnectionInfo> connectionInfo_;
        std::optional<RelayFallbackRoute> route_;
        std::array<std::uint8_t, 16> sessionToken_{};
        std::int32_t localRole_{};
        std::atomic_bool connected_{};
        std::atomic_bool peerReady_{};
        std::atomic_bool closed_{true};
        std::jthread sender_;
        std::jthread receiver_;
    };
}
