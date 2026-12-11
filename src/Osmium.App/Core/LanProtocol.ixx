export module Osmium.Core.LanProtocol;

import std;
export import Osmium.Core.LanNetwork;
export import Osmium.Core.LanIdentityStore;

export namespace Osmium::Core
{
    enum class LanMessage : std::uint8_t
    {
        Probe = 1,
        DeviceName,
        Pair,
        Commitment,
        Reveal,
        PairApproved,
        PairSaved,
        Connect,
        MediaOffer,
        Ready,
        Established,
        Rejected
    };

    enum class LanRejection : std::uint8_t
    {
        PairingClosed = 1,
        Declined,
        NotPaired,
        Busy,
        Unavailable,
        TrustListFull
    };

    struct LanEndpoint final
    {
        LanIPv4Address Address{};
        std::uint16_t Port{};
    };

    using LanDeadline = std::chrono::steady_clock::time_point;

    class LanRemoteException final : public std::runtime_error
    {
    public:
        explicit LanRemoteException(std::wstring resourceKey);
        std::wstring const& ResourceKey() const noexcept { return resourceKey_; }
    private:
        std::wstring resourceKey_;
    };

    class LanChannel final
    {
    public:
        LanChannel() = default;
        ~LanChannel();
        LanChannel(LanChannel const&) = delete;
        LanChannel& operator=(LanChannel const&) = delete;
        LanChannel(LanChannel&&) noexcept;
        LanChannel& operator=(LanChannel&&) noexcept;

        static LanChannel Connect(LanEndpoint target, LanIdentity const& identity,
            std::optional<std::wstring> expectedFingerprint, std::stop_token cancellation,
            LanDeadline deadline = LanDeadline::max());
        // Takes ownership of the accepted socket, including on handshake failure.
        static LanChannel Accept(std::uintptr_t socketHandle, LanIdentity const& identity,
            std::stop_token cancellation, LanDeadline deadline = LanDeadline::max());

        LanEndpoint Local() const;
        LanEndpoint Remote() const;
        std::wstring PeerFingerprint() const;
        void Send(LanMessage type, std::span<std::byte const> payload, std::stop_token cancellation,
            LanDeadline deadline = LanDeadline::max());
        void Send(LanMessage type, std::stop_token cancellation, LanDeadline deadline = LanDeadline::max());
        void Reject(LanRejection reason, std::stop_token cancellation, LanDeadline deadline = LanDeadline::max());
        std::pair<LanMessage, std::vector<std::byte>> Read(std::stop_token cancellation,
            LanDeadline deadline = LanDeadline::max());
        std::vector<std::byte> Expect(LanMessage type, std::optional<std::size_t> length,
            std::stop_token cancellation, LanDeadline deadline = LanDeadline::max());
        void WaitForClose(std::stop_token cancellation, LanDeadline deadline = LanDeadline::max());

    private:
        struct Impl;
        explicit LanChannel(std::unique_ptr<Impl> implementation) noexcept;
        std::unique_ptr<Impl> impl_;
    };
}
