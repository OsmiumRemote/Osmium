export module Osmium.Core.LanRemoteService;

import std;
export import Osmium.Core.LanDiscovery;

export namespace Osmium::Core
{
    struct LanPairingPrompt final
    {
        std::wstring PeerName;
        std::wstring PeerAddress;
        std::wstring Code;
        bool Incoming{};
    };

    class LanRemoteService final
    {
    public:
        LanRemoteService(std::filesystem::path dataDirectory, std::wstring localDeviceName);
        ~LanRemoteService();
        LanRemoteService(LanRemoteService const&) = delete;
        LanRemoteService& operator=(LanRemoteService const&) = delete;

        std::vector<LanPeer> RefreshDiscovery(std::stop_token cancellation = {});
        std::vector<LanPeer> GetDevices();
        std::vector<LanPeer> GetAuthorizedControllers();
        LanPeer Probe(std::wstring address, std::uint16_t port, std::stop_token cancellation);
        LanPairingPrompt BeginPairing(LanPeer peer, std::stop_token cancellation);
        LanPeer CompletePairing(bool approved, std::stop_token cancellation);
        void CancelPairing() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
