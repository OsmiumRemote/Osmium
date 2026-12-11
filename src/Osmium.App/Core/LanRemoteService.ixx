export module Osmium.Core.LanRemoteService;

import std;
export import Osmium.Core.LanDiscovery;
export import Osmium.Core.RemoteSessionCoordinator;
export import Osmium.Core.LoggingService;

export namespace Osmium::Core
{
    struct LanHostingState final
    {
        bool IsHosting{};
        bool ConfiguredEnabled{};
        bool AcceptingNewPairs{};
        bool RemoteControlAllowed{};
        bool HostPipelineBusy{};
        bool PairingBusy{};
        std::uint16_t Port{};
    };

    struct LanPairingPrompt final
    {
        std::wstring PeerName;
        std::wstring PeerAddress;
        std::wstring Code;
        bool Incoming{};
        std::chrono::steady_clock::time_point Expires{};
        std::stop_token Cancellation;
    };

    class LanRemoteService final
    {
    public:
        LanRemoteService(std::filesystem::path executableDirectory, std::filesystem::path dataDirectory,
                         RemoteSessionCoordinator& sessions, LoggingService& logging, std::wstring localDeviceName);
        ~LanRemoteService();
        LanRemoteService(LanRemoteService const&) = delete;
        LanRemoteService& operator=(LanRemoteService const&) = delete;

        void Shutdown() noexcept;
        void SetHosting(bool enabled, std::uint16_t port);
        bool OpenPairingWindow();
        LanHostingState HostingState() const;
        std::optional<LanPairingPrompt> TakeIncomingPairingPrompt();
        void CompleteIncomingPairing(bool approved);
        void UpdateLocalName(std::wstring localDeviceName);
        std::vector<LanPeer> RefreshDiscovery(std::stop_token cancellation = {});
        std::vector<LanPeer> GetDevices();
        std::vector<LanPeer> GetAuthorizedControllers();
        bool Forget(std::wstring_view fingerprint, bool controller);
        LanPeer Probe(std::wstring address, std::uint16_t port, std::stop_token cancellation);
        LanPairingPrompt BeginPairing(LanPeer peer, std::stop_token cancellation);
        LanPeer CompletePairing(bool approved, std::stop_token cancellation);
        void Connect(LanPeer peer, std::stop_token cancellation);
        void CancelPairing() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
