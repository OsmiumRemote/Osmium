module;
#include <winsock2.h>
#include <ws2tcpip.h>

module Osmium.Core.PortMappingBridge;

import std;
import Osmium.Core.AuxTransferTypes;
import winrt_base;
import Osmium.Core.PortMappingProtocol;
import Osmium.Core.PortMappingTypes;

namespace Osmium::Core
{
    namespace
    {
        void EnsureWinsock()
        {
            static const int result = [] { WSADATA data{}; return WSAStartup(MAKEWORD(2, 2), &data); }();
            if (result != 0) throw std::system_error(result, std::system_category(), "WSAStartup failed");
        }

        void CloseSocket(std::atomic<SOCKET>& socket) noexcept
        {
            const auto value = socket.exchange(INVALID_SOCKET, std::memory_order_acq_rel);
            if (value != INVALID_SOCKET) { shutdown(value, SD_BOTH); closesocket(value); }
        }

        std::vector<std::byte> PortPayload(std::uint16_t port)
        {
            return {static_cast<std::byte>(port & 0xff), static_cast<std::byte>(port >> 8)};
        }

        std::vector<std::byte> StatusPayload(std::uint8_t status) { return {static_cast<std::byte>(status)}; }
    }

    struct PortMappingBridge::Impl final
    {
        struct Mapping final
        {
            PortMappingRule Rule;
            std::uint32_t Id{};
            std::atomic<SOCKET> Listener{INVALID_SOCKET};
            std::atomic<int> Approval{-1};
            std::atomic_bool Listening{};
            bool Shell{};
            std::stop_source Stop;
        };

        struct Connection final
        {
            std::uint32_t Id{}, RuleId{};
            std::atomic<SOCKET> Socket{INVALID_SOCKET};
            std::atomic<int> Ready{-1};
            std::atomic_bool RemoteEnded{};
            std::mutex Mutex;
            std::condition_variable Changed;
            std::deque<std::vector<std::byte>> Writes;
            bool WriteEnded{};
        };

        struct HostRule final { std::wstring Address; int Port{}; bool Shell{}; };
        struct Worker final { std::shared_ptr<std::atomic_bool> Done; std::jthread Thread; };

        Impl(bool host, PacketSender send, Approval approve, Approval approveShell)
            : IsHost(host), Send(std::move(send)), Approve(std::move(approve)), ApproveShell(std::move(approveShell)), NextId(host ? 2u : 1u)
        {
            EnsureWinsock();
        }

        bool IsHost{};
        PacketSender Send;
        Approval Approve;
        Approval ApproveShell;
        mutable std::mutex Mutex;
        std::vector<std::shared_ptr<Mapping>> Mappings;
        std::unordered_map<std::uint32_t, std::shared_ptr<Mapping>> ClientMappings;
        std::unordered_map<std::uint32_t, HostRule> HostRules;
        std::unordered_map<std::uint32_t, std::shared_ptr<Connection>> Connections;
        std::vector<Worker> Workers;
        std::uint32_t NextId{};
        std::optional<std::uint32_t> PendingApproval;
        std::optional<std::uint32_t> ShellRule;
        bool ApprovalVisible{};
        bool Stopped{};

        std::uint32_t AllocateId()
        {
            std::scoped_lock lock(Mutex);
            if (NextId == 0) NextId = IsHost ? 2u : 1u;
            const auto result = NextId;
            NextId += 2;
            return result;
        }

        bool SendCommand(PortMappingCommand command, std::uint32_t id, std::span<std::byte const> payload = {}) noexcept
        {
            try { return Send && Send(EncodePortMappingPacket(command, id, payload)); }
            catch (...) { return false; }
        }

        void AddWorker(std::function<void(std::stop_token)> body)
        {
            std::scoped_lock lock(Mutex);
            if (Stopped) return;
            std::erase_if(Workers, [](Worker const& worker) { return worker.Done->load(std::memory_order_acquire); });
            auto done = std::make_shared<std::atomic_bool>();
            std::jthread thread([task = std::move(body), done](std::stop_token stop)
            {
                try { task(stop); }
                catch (...) { }
                done->store(true, std::memory_order_release);
            });
            Workers.push_back({std::move(done), std::move(thread)});
        }

        std::shared_ptr<Mapping> FindMapping(winrt::guid const& id) const
        {
            std::scoped_lock lock(Mutex);
            const auto found = std::ranges::find_if(Mappings, [&](auto const& mapping) { return mapping->Rule.Id == id; });
            return found == Mappings.end() ? nullptr : *found;
        }

        void CloseConnection(std::uint32_t id, bool notifyPeer)
        {
            std::shared_ptr<Connection> connection;
            {
                std::scoped_lock lock(Mutex);
                const auto found = Connections.find(id);
                if (found == Connections.end()) return;
                connection = found->second;
                Connections.erase(found);
            }
            CloseSocket(connection->Socket);
            connection->Changed.notify_all();
            if (notifyPeer) SendCommand(PortMappingCommand::Reset, id);
        }

        void CloseRule(std::uint32_t id)
        {
            std::vector<std::uint32_t> close;
            {
                std::scoped_lock lock(Mutex);
                HostRules.erase(id);
                if (PendingApproval == id) PendingApproval.reset();
                if (ShellRule == id) ShellRule.reset();
                for (auto const& [connectionId, connection] : Connections)
                    if (connection->RuleId == id) close.push_back(connectionId);
            }
            for (const auto connectionId : close) CloseConnection(connectionId, false);
        }

        void StartAcceptLoop(std::shared_ptr<Mapping> const& mapping)
        {
            AddWorker([this, mapping](std::stop_token stop)
            {
                while (!stop.stop_requested() && !mapping->Stop.stop_requested())
                {
                    const auto listener = mapping->Listener.load(std::memory_order_acquire);
                    if (listener == INVALID_SOCKET) break;
                    SOCKET client = accept(listener, nullptr, nullptr);
                    if (client == INVALID_SOCKET) break;
                    bool admitted{};
                    std::uint32_t connectionId{};
                    auto connection = std::make_shared<Connection>();
                    {
                        std::scoped_lock lock(Mutex);
                        if (!Stopped && !mapping->Stop.stop_requested() && Connections.size() < 16)
                        {
                            admitted = true;
                        connectionId = NextId;
                        NextId += 2;
                        if (NextId == 0) NextId = IsHost ? 2u : 1u;
                            connection->Id = connectionId;
                            connection->RuleId = mapping->Id;
                            connection->Socket.store(client, std::memory_order_release);
                            Connections.emplace(connectionId, connection);
                        }
                    }
                    if (!admitted) { closesocket(client); continue; }
                    std::array<std::byte, 4> rule{};
                    rule[0] = static_cast<std::byte>(mapping->Id & 0xff);
                    rule[1] = static_cast<std::byte>((mapping->Id >> 8) & 0xff);
                    rule[2] = static_cast<std::byte>((mapping->Id >> 16) & 0xff);
                    rule[3] = static_cast<std::byte>((mapping->Id >> 24) & 0xff);
                    if (!SendCommand(PortMappingCommand::Open, connectionId, rule))
                    {
                        CloseConnection(connectionId, false);
                        continue;
                    }
                    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
                    while (!stop.stop_requested() && !mapping->Stop.stop_requested() &&
                        connection->Ready.load(std::memory_order_acquire) < 0 && std::chrono::steady_clock::now() < deadline)
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    if (connection->Ready.load(std::memory_order_acquire) != 0)
                    {
                        CloseConnection(connectionId, true);
                        continue;
                    }
                    StartConnectionWorkers(connection);
                    if (mapping->Shell)
                    {
                        mapping->Listening = false;
                        CloseSocket(mapping->Listener);
                        SendCommand(PortMappingCommand::Stop, mapping->Id);
                        break;
                    }
                }
                mapping->Listening = false;
            });
        }

        void StartConnectionWorkers(std::shared_ptr<Connection> const& connection)
        {
            AddWorker([this, connection](std::stop_token stop)
            {
                std::array<std::byte, MaxPortPacketBytes - 5> buffer{};
                while (!stop.stop_requested())
                {
                    const auto socket = connection->Socket.load(std::memory_order_acquire);
                    if (socket == INVALID_SOCKET) break;
                    const int count = recv(socket, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
                    if (count == 0) break;
                    if (count == SOCKET_ERROR) { CloseConnection(connection->Id, true); return; }
                    if (!SendCommand(PortMappingCommand::Data, connection->Id,
                        std::span<std::byte const>(buffer.data(), static_cast<std::size_t>(count))))
                    { CloseConnection(connection->Id, true); return; }
                }
                SendCommand(PortMappingCommand::End, connection->Id);
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(12);
                while (!stop.stop_requested() && !connection->RemoteEnded && std::chrono::steady_clock::now() < deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(25));
                CloseConnection(connection->Id, !connection->RemoteEnded);
            });
            AddWorker([connection](std::stop_token stop)
            {
                for (;;)
                {
                    std::vector<std::byte> bytes;
                    bool finish{};
                    {
                        std::unique_lock lock(connection->Mutex);
                        connection->Changed.wait_for(lock, std::chrono::milliseconds(50), [&]
                        { return stop.stop_requested() || !connection->Writes.empty() || connection->WriteEnded; });
                        if (stop.stop_requested()) return;
                        if (!connection->Writes.empty())
                        {
                            bytes = std::move(connection->Writes.front());
                            connection->Writes.pop_front();
                        }
                        else finish = connection->WriteEnded;
                    }
                    const auto socket = connection->Socket.load(std::memory_order_acquire);
                    if (socket == INVALID_SOCKET) return;
                    if (finish) { shutdown(socket, SD_SEND); return; }
                    std::size_t offset{};
                    while (offset < bytes.size())
                    {
                        const int sent = send(socket, reinterpret_cast<char const*>(bytes.data() + offset),
                            static_cast<int>(bytes.size() - offset), 0);
                        if (sent == SOCKET_ERROR || sent == 0) { CloseSocket(connection->Socket); return; }
                        offset += static_cast<std::size_t>(sent);
                    }
                }
            });
        }

        void BeginHostConnection(std::uint32_t id, std::uint32_t ruleId)
        {
            HostRule rule;
            auto connection = std::make_shared<Connection>();
            {
                std::scoped_lock lock(Mutex);
                const auto found = HostRules.find(ruleId);
                if (Stopped || found == HostRules.end() || Connections.size() >= 16)
                {
                    SendCommand(PortMappingCommand::Opened, id, StatusPayload(2));
                    return;
                }
                rule = found->second;
                connection->Id = id;
                connection->RuleId = ruleId;
                Connections.emplace(id, connection);
                if (rule.Shell) { HostRules.erase(found); ShellRule.reset(); }
            }
            AddWorker([this, connection, rule = std::move(rule), id](std::stop_token stop)
            {
                addrinfo hints{};
                hints.ai_socktype = SOCK_STREAM;
                hints.ai_family = AF_UNSPEC;
                addrinfo* addresses{};
                auto host = winrt::to_string(winrt::hstring(rule.Address));
                const auto port = std::to_string(rule.Port);
                if (getaddrinfo(host.c_str(), port.c_str(), &hints, &addresses) != 0)
                {
                    SendCommand(PortMappingCommand::Opened, id, StatusPayload(2));
                    CloseConnection(id, false);
                    return;
                }
                SOCKET connected = INVALID_SOCKET;
                for (auto address = addresses; address && !stop.stop_requested(); address = address->ai_next)
                {
                    SOCKET attempt = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
                    if (attempt == INVALID_SOCKET) continue;
                    u_long nonblocking = 1;
                    ioctlsocket(attempt, FIONBIO, &nonblocking);
                    const int result = connect(attempt, address->ai_addr, static_cast<int>(address->ai_addrlen));
                    if (result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
                    {
                        fd_set writeSet; FD_ZERO(&writeSet); FD_SET(attempt, &writeSet);
                        timeval timeout{7, 0};
                        if (select(0, nullptr, &writeSet, nullptr, &timeout) > 0)
                        {
                            int error{}; int length = sizeof(error);
                            getsockopt(attempt, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
                            if (error == 0) connected = attempt;
                        }
                    }
                    else if (result == 0) connected = attempt;
                    if (connected != INVALID_SOCKET)
                    {
                        nonblocking = 0; ioctlsocket(connected, FIONBIO, &nonblocking);
                        break;
                    }
                    closesocket(attempt);
                }
                freeaddrinfo(addresses);
                if (connected == INVALID_SOCKET)
                {
                    SendCommand(PortMappingCommand::Opened, id, StatusPayload(2));
                    CloseConnection(id, false);
                    return;
                }
                connection->Socket.store(connected, std::memory_order_release);
                if (!SendCommand(PortMappingCommand::Opened, id, StatusPayload(0)))
                {
                    CloseConnection(id, false);
                    return;
                }
                StartConnectionWorkers(connection);
            });
        }

        void ReceiveHost(PortMappingPacket const& packet)
        {
            switch (packet.Command)
            {
            case PortMappingCommand::Allow:
            case PortMappingCommand::AllowShell:
            {
                const bool shell = packet.Command == PortMappingCommand::AllowShell;
                if ((!shell && packet.Payload.size() < 3) || (shell && !packet.Payload.empty())) return;
                std::wstring address = L"127.0.0.1";
                int port = 22;
                if (!shell)
                {
                    port = std::to_integer<unsigned>(packet.Payload[0]) | (std::to_integer<unsigned>(packet.Payload[1]) << 8);
                    auto narrow = std::string(packet.Payload.size() - 2, '\0');
                    for (std::size_t i = 2; i < packet.Payload.size(); ++i) narrow[i - 2] = static_cast<char>(std::to_integer<unsigned char>(packet.Payload[i]));
                    const auto decodedAddress = winrt::to_hstring(narrow);
                    address.assign(decodedAddress.c_str(), decodedAddress.size());
                    if (port < 1 || port > 65535 || !IsValidPortMappingAddress(address)) return;
                }
                bool admit{};
                {
                    std::scoped_lock lock(Mutex);
                    admit = !Stopped && !ApprovalVisible && HostRules.size() < 32 && !HostRules.contains(packet.Id) &&
                        (!shell || (!ShellRule && ApproveShell));
                    if (admit) { ApprovalVisible = true; PendingApproval = packet.Id; }
                }
                if (!admit) { SendCommand(PortMappingCommand::Allowed, packet.Id, StatusPayload(2)); return; }
                AddWorker([this, packetId = packet.Id, address = std::move(address), port, shell](std::stop_token stop)
                {
                    bool allowed{};
                    try { allowed = shell ? (ApproveShell && ApproveShell(address, port, stop)) : (Approve && Approve(address, port, stop)); }
                    catch (...) { allowed = false; }
                    {
                        std::scoped_lock lock(Mutex);
                        ApprovalVisible = false;
                        if (Stopped || PendingApproval != packetId) return;
                        PendingApproval.reset();
                        if (allowed)
                        {
                            HostRules[packetId] = {address, port, shell};
                            if (shell) ShellRule = packetId;
                        }
                    }
                    SendCommand(PortMappingCommand::Allowed, packetId, StatusPayload(allowed ? 0 : 1));
                });
                return;
            }
            case PortMappingCommand::Stop: CloseRule(packet.Id); return;
            case PortMappingCommand::Open:
                if (packet.Payload.size() != 4) return;
                BeginHostConnection(packet.Id, static_cast<std::uint32_t>(std::to_integer<unsigned>(packet.Payload[0]) |
                    (std::to_integer<unsigned>(packet.Payload[1]) << 8) | (std::to_integer<unsigned>(packet.Payload[2]) << 16) |
                    (std::to_integer<unsigned>(packet.Payload[3]) << 24)));
                return;
            case PortMappingCommand::Reset: CloseConnection(packet.Id, false); return;
            default: break;
            }
            std::shared_ptr<Connection> connection;
            { std::scoped_lock lock(Mutex); if (auto found = Connections.find(packet.Id); found != Connections.end()) connection = found->second; }
            if (!connection) return;
            if (packet.Command == PortMappingCommand::Data)
            {
                std::scoped_lock lock(connection->Mutex);
                connection->Writes.push_back(packet.Payload);
                connection->Changed.notify_all();
            }
            else if (packet.Command == PortMappingCommand::End)
            {
                connection->RemoteEnded = true;
                { std::scoped_lock lock(connection->Mutex); connection->WriteEnded = true; }
                connection->Changed.notify_all();
            }
        }

        void ReceiveClient(PortMappingPacket const& packet)
        {
            if (packet.Command == PortMappingCommand::Allowed && packet.Payload.size() == 1)
            {
                std::shared_ptr<Mapping> mapping;
                { std::scoped_lock lock(Mutex); if (auto found = ClientMappings.find(packet.Id); found != ClientMappings.end()) mapping = found->second; }
                if (mapping) mapping->Approval = std::to_integer<int>(packet.Payload[0]);
                return;
            }
            if (packet.Command == PortMappingCommand::Opened && packet.Payload.size() == 1)
            {
                std::shared_ptr<Connection> connection;
                { std::scoped_lock lock(Mutex); if (auto found = Connections.find(packet.Id); found != Connections.end()) connection = found->second; }
                if (connection) { connection->Ready = std::to_integer<int>(packet.Payload[0]); connection->Changed.notify_all(); }
                return;
            }
            if (packet.Command == PortMappingCommand::Stop)
            {
                std::shared_ptr<Mapping> mapping;
                {
                    std::scoped_lock lock(Mutex);
                    const auto found = std::ranges::find_if(Mappings, [&](auto const& item) { return item->Id == packet.Id; });
                    if (found != Mappings.end()) mapping = *found;
                }
                if (mapping) StopMapping(mapping, false);
                else CloseRule(packet.Id);
                return;
            }
            if (packet.Command == PortMappingCommand::Reset) { CloseConnection(packet.Id, false); return; }
            std::shared_ptr<Connection> connection;
            { std::scoped_lock lock(Mutex); if (auto found = Connections.find(packet.Id); found != Connections.end()) connection = found->second; }
            if (!connection) return;
            if (packet.Command == PortMappingCommand::Data)
            {
                std::scoped_lock lock(connection->Mutex);
                connection->Writes.push_back(packet.Payload);
                connection->Changed.notify_all();
            }
            else if (packet.Command == PortMappingCommand::End)
            {
                connection->RemoteEnded = true;
                { std::scoped_lock lock(connection->Mutex); connection->WriteEnded = true; }
                connection->Changed.notify_all();
            }
        }

        void StopMapping(std::shared_ptr<Mapping> const& mapping, bool notify)
        {
            std::vector<std::uint32_t> ids;
            {
                std::scoped_lock lock(Mutex);
                if (std::erase_if(Mappings, [&](auto const& item) { return item == mapping; }) == 0) return;
                mapping->Stop.request_stop();
                mapping->Listening = false;
                CloseSocket(mapping->Listener);
                ClientMappings.erase(mapping->Id);
                for (auto const& [id, connection] : Connections) if (connection->RuleId == mapping->Id) ids.push_back(id);
            }
            for (auto id : ids) CloseConnection(id, false);
            if (notify) SendCommand(PortMappingCommand::Stop, mapping->Id);
        }

        void Shutdown() noexcept
        {
            std::vector<std::shared_ptr<Mapping>> mappings;
            std::vector<std::uint32_t> connectionIds;
            {
                std::scoped_lock lock(Mutex);
                if (Stopped) return;
                Stopped = true;
                mappings = Mappings;
                for (auto const& [id, connection] : Connections) connectionIds.push_back(id);
            }
            for (auto const& mapping : mappings) StopMapping(mapping, false);
            for (auto id : connectionIds) CloseConnection(id, false);
            for (auto& worker : Workers) worker.Thread.request_stop();
            Workers.clear();
        }
    };

    PortMappingBridge::PortMappingBridge(bool isHost, PacketSender sender, Approval approve, Approval approveShell)
        : impl_(std::make_unique<Impl>(isHost, std::move(sender), std::move(approve), std::move(approveShell))) { }
    PortMappingBridge::~PortMappingBridge() { Stop(); }

    PortMappingError PortMappingBridge::StartMapping(PortMappingRule const& rule, std::uint16_t* boundLocalPort,
        std::stop_token cancellation)
    {
        auto& state = *impl_;
        if (state.IsHost) return PortMappingError::SessionEnded;
        if (cancellation.stop_requested()) return PortMappingError::MappingClosed;
        const bool shell = rule.LocalPort == 0;
        if ((!shell && (rule.LocalPort < 1 || rule.LocalPort > 65535)) || rule.TargetPort < 1 ||
            rule.TargetPort > 65535 || !IsValidPortMappingAddress(rule.TargetAddress)) return PortMappingError::InvalidAddress;
        auto mapping = std::make_shared<Impl::Mapping>();
        mapping->Rule = rule;
        mapping->Shell = shell;
        mapping->Id = state.AllocateId();
        {
            std::scoped_lock lock(state.Mutex);
            if (state.Stopped) return PortMappingError::SessionEnded;
            if (std::ranges::any_of(state.Mappings, [&](auto const& entry) { return entry->Rule.Id == rule.Id; })) return PortMappingError::RuleInUse;
            state.Mappings.push_back(mapping);
            state.ClientMappings[mapping->Id] = mapping;
        }
        std::vector<std::byte> payload;
        if (!shell)
        {
            payload = PortPayload(static_cast<std::uint16_t>(rule.TargetPort));
            const auto address = winrt::to_string(winrt::hstring(rule.TargetAddress));
            for (unsigned char ch : address) payload.push_back(static_cast<std::byte>(ch));
        }
        if (!state.SendCommand(shell ? PortMappingCommand::AllowShell : PortMappingCommand::Allow, mapping->Id, payload))
        {
            state.StopMapping(mapping, false);
            return shell ? PortMappingError::ShellUnavailable : PortMappingError::MappingUnavailable;
        }
        if (cancellation.stop_requested() || mapping->Stop.stop_requested())
        {
            const bool alreadyStopped = mapping->Stop.stop_requested();
            state.StopMapping(mapping, true);
            // A concurrent stop may have preceded the allow packet.
            if (alreadyStopped) state.SendCommand(PortMappingCommand::Stop, mapping->Id);
            return PortMappingError::MappingClosed;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!cancellation.stop_requested() && !mapping->Stop.stop_requested() && mapping->Approval.load() < 0 &&
            std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (cancellation.stop_requested() || mapping->Stop.stop_requested() || mapping->Approval.load() < 0)
        {
            const bool cancelled = cancellation.stop_requested() || mapping->Stop.stop_requested();
            state.StopMapping(mapping, true);
            return cancelled ? PortMappingError::MappingClosed : PortMappingError::ApprovalTimeout;
        }
        const auto approval = mapping->Approval.load();
        if (approval != 0)
        {
            state.StopMapping(mapping, false);
            return shell ? (approval == 1 ? PortMappingError::ShellDenied : PortMappingError::ShellBusy)
                : (approval == 1 ? PortMappingError::MappingDenied : PortMappingError::MappingBusy);
        }
        SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) { state.StopMapping(mapping, true); return PortMappingError::LocalListenFailed; }
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(static_cast<u_short>(rule.LocalPort));
        if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR || listen(listener, 16) == SOCKET_ERROR)
        {
            const auto error = WSAGetLastError();
            closesocket(listener);
            state.StopMapping(mapping, true);
            return error == WSAEADDRINUSE ? PortMappingError::LocalPortInUse : PortMappingError::LocalListenFailed;
        }
        int addressLength = sizeof(address);
        getsockname(listener, reinterpret_cast<sockaddr*>(&address), &addressLength);
        bool published{};
        {
            std::scoped_lock lock(state.Mutex);
            if (!state.Stopped && !mapping->Stop.stop_requested() && !cancellation.stop_requested())
            {
                mapping->Listener.store(listener);
                mapping->Listening = true;
                published = true;
            }
        }
        if (!published)
        {
            closesocket(listener);
            state.StopMapping(mapping, true);
            return PortMappingError::MappingClosed;
        }
        if (boundLocalPort) *boundLocalPort = ntohs(address.sin_port);
        state.StartAcceptLoop(mapping);
        return PortMappingError::None;
    }

    void PortMappingBridge::StopMapping(winrt::guid const& ruleId) noexcept
    {
        auto mapping = impl_->FindMapping(ruleId);
        if (mapping) impl_->StopMapping(mapping, true);
    }

    bool PortMappingBridge::IsActive(winrt::guid const& ruleId) const noexcept
    {
        auto mapping = impl_->FindMapping(ruleId);
        return mapping && mapping->Listening;
    }

    bool PortMappingBridge::IsPending(winrt::guid const& ruleId) const noexcept
    {
        auto mapping = impl_->FindMapping(ruleId);
        return mapping && !mapping->Listening && mapping->Approval < 0;
    }

    void PortMappingBridge::HandlePacket(std::span<std::byte const> bytes) noexcept
    {
        if (auto packet = DecodePortMappingPacket(bytes))
        {
            try { if (impl_->IsHost) impl_->ReceiveHost(*packet); else impl_->ReceiveClient(*packet); }
            catch (...) { }
        }
    }

    void PortMappingBridge::Stop() noexcept { if (impl_) impl_->Shutdown(); }
}
