module;
#include <winsock2.h>
#include <ws2tcpip.h>
module Osmium.Core.StaggeredTcpConnect;

import std;

namespace Osmium::Core
{
    namespace
    {
        constexpr auto StaggerInterval = std::chrono::milliseconds(300);
        constexpr std::size_t MaxParallelSockets = 6;

        struct Candidate final
        {
            sockaddr_storage Address{};
            int Length{};
        };

        struct PendingSocket final
        {
            SOCKET Handle{ INVALID_SOCKET };
            bool Active{};
        };

        std::vector<Candidate> Resolve(std::span<TcpEndpoint const> endpoints)
        {
            std::vector<Candidate> candidates;
            for (auto const& endpoint : endpoints)
            {
                ADDRINFOW hints{};
                hints.ai_family = AF_UNSPEC;
                hints.ai_socktype = SOCK_STREAM;
                hints.ai_protocol = IPPROTO_TCP;
                PADDRINFOW addresses{};
                if (GetAddrInfoW(endpoint.Host.c_str(), nullptr, &hints, &addresses) != 0) continue;
                for (auto address = addresses; address; address = address->ai_next)
                {
                    if (!address->ai_addr || address->ai_addrlen > sizeof(sockaddr_storage)) continue;
                    Candidate candidate;
                    std::memcpy(&candidate.Address, address->ai_addr, address->ai_addrlen);
                    candidate.Length = static_cast<int>(address->ai_addrlen);
                    if (candidate.Address.ss_family == AF_INET)
                        reinterpret_cast<sockaddr_in*>(&candidate.Address)->sin_port = htons(endpoint.Port);
                    else if (candidate.Address.ss_family == AF_INET6)
                        reinterpret_cast<sockaddr_in6*>(&candidate.Address)->sin6_port = htons(endpoint.Port);
                    candidates.push_back(candidate);
                }
                FreeAddrInfoW(addresses);
            }
            return candidates;
        }

        void ClosePending(std::span<PendingSocket> pending) noexcept
        {
            for (auto& item : pending)
            {
                if (item.Handle != INVALID_SOCKET) closesocket(item.Handle);
                item.Handle = INVALID_SOCKET;
                item.Active = false;
            }
        }
    }

    std::optional<std::uintptr_t> ConnectStaggeredTcp(std::span<TcpEndpoint const> endpoints,
        std::chrono::milliseconds timeout, std::stop_token stopToken)
    {
        WSADATA startup{};
        if (WSAStartup(MAKEWORD(2, 2), &startup) != 0) return std::nullopt;
        struct WsaCleanup { ~WsaCleanup() { WSACleanup(); } } cleanup;
        auto candidates = Resolve(endpoints);
        if (candidates.empty()) return std::nullopt;
        std::array<PendingSocket, MaxParallelSockets> pending{};
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        auto nextLaunch = std::chrono::steady_clock::now();
        std::size_t nextCandidate{};

        while (!stopToken.stop_requested())
        {
            auto now = std::chrono::steady_clock::now();
            if (now >= deadline) break;
            std::size_t active{};
            for (auto const& item : pending) active += item.Active;
            while (nextCandidate < candidates.size() && active < MaxParallelSockets && now >= nextLaunch)
            {
                auto free = std::find_if(pending.begin(), pending.end(), [](auto const& item) { return !item.Active; });
                if (free == pending.end()) break;
                const auto& candidate = candidates[nextCandidate++];
                SOCKET socketHandle = socket(candidate.Address.ss_family, SOCK_STREAM, IPPROTO_TCP);
                if (socketHandle == INVALID_SOCKET) continue;
                u_long nonblocking = 1;
                ioctlsocket(socketHandle, FIONBIO, &nonblocking);
                const int result = connect(socketHandle, reinterpret_cast<sockaddr const*>(&candidate.Address), candidate.Length);
                if (result == 0)
                {
                    ClosePending(pending);
                    return static_cast<std::uintptr_t>(socketHandle);
                }
                const int error = WSAGetLastError();
                if (error != WSAEWOULDBLOCK && error != WSAEINPROGRESS && error != WSAEALREADY)
                {
                    closesocket(socketHandle);
                    continue;
                }
                free->Handle = socketHandle;
                free->Active = true;
                ++active;
                nextLaunch = now + StaggerInterval;
                now = std::chrono::steady_clock::now();
            }

            fd_set writeSet{}, errorSet{};
            FD_ZERO(&writeSet); FD_ZERO(&errorSet);
            for (auto const& item : pending) if (item.Active)
            {
                FD_SET(item.Handle, &writeSet);
                FD_SET(item.Handle, &errorSet);
            }
            auto waitUntil = deadline;
            if (nextCandidate < candidates.size() && active < MaxParallelSockets)
                waitUntil = std::min(waitUntil, nextLaunch);
            const auto remaining = std::chrono::duration_cast<std::chrono::microseconds>(waitUntil - std::chrono::steady_clock::now());
            timeval wait{ static_cast<long>(std::max<std::int64_t>(0, remaining.count()) / 1000000),
                static_cast<long>(std::max<std::int64_t>(0, remaining.count()) % 1000000) };
            if (active) select(0, nullptr, &writeSet, &errorSet, &wait);
            else std::this_thread::sleep_for(std::min(std::chrono::milliseconds(25),
                std::chrono::duration_cast<std::chrono::milliseconds>(waitUntil - std::chrono::steady_clock::now())));

            for (auto& item : pending) if (item.Active && (FD_ISSET(item.Handle, &writeSet) || FD_ISSET(item.Handle, &errorSet)))
            {
                int error{};
                int length = sizeof(error);
                if (getsockopt(item.Handle, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == 0 && error == 0)
                {
                    const auto winner = item.Handle;
                    item.Handle = INVALID_SOCKET;
                    item.Active = false;
                    ClosePending(pending);
                    u_long blocking = 0;
                    ioctlsocket(winner, FIONBIO, &blocking);
                    return static_cast<std::uintptr_t>(winner);
                }
                closesocket(item.Handle);
                item.Handle = INVALID_SOCKET;
                item.Active = false;
            }
        }
        ClosePending(pending);
        return std::nullopt;
    }

    void CloseTcpSocket(std::uintptr_t socket) noexcept
    {
        if (socket != static_cast<std::uintptr_t>(INVALID_SOCKET)) closesocket(static_cast<SOCKET>(socket));
    }
}
