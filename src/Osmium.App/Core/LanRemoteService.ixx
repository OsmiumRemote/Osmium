export module Osmium.Core.LanRemoteService;

import std;
export import Osmium.Core.LanDiscovery;

export namespace Osmium::Core
{
    class LanRemoteService final
    {
    public:
        explicit LanRemoteService(std::filesystem::path dataDirectory);
        ~LanRemoteService();
        LanRemoteService(LanRemoteService const&) = delete;
        LanRemoteService& operator=(LanRemoteService const&) = delete;

        std::vector<LanPeer> RefreshDiscovery(std::stop_token cancellation = {});
        std::vector<LanPeer> GetDevices();
        std::vector<LanPeer> GetAuthorizedControllers();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
