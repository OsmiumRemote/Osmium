export module Osmium.Core.StaggeredTcpConnect;

import std;

export namespace Osmium::Core
{
    struct TcpEndpoint final
    {
        std::wstring Host;
        std::uint16_t Port{};
    };

    std::optional<std::uintptr_t> ConnectStaggeredTcp(std::span<TcpEndpoint const> endpoints,
        std::chrono::milliseconds timeout, std::stop_token stopToken = {});
    void CloseTcpSocket(std::uintptr_t socket) noexcept;
}
