module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

module Osmium.Core.LanRemoteService;

import std;
import Osmium.Core.LanDiscovery;
import Osmium.Core.LanIdentityStore;
import Osmium.Core.LanNames;
import Osmium.Core.LanPairing;
import Osmium.Core.LanProtocol;
import Osmium.Core.LoggingService;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.SettingsService;

namespace Osmium::Core
{
    namespace
    {
        class WinsockSession final
        {
        public:
            WinsockSession()
            {
                WSADATA data{};
                const int result = WSAStartup(MAKEWORD(2, 2), &data);
                if (result != 0) throw std::system_error(result, std::system_category(), "WSAStartup(LAN host)");
            }
            ~WinsockSession()
            {
                WSACleanup();
            }
            WinsockSession(WinsockSession const&) = delete;
            WinsockSession& operator=(WinsockSession const&) = delete;
        };

        class UniqueSocket final
        {
        public:
            UniqueSocket() noexcept = default;
            explicit UniqueSocket(SOCKET value) noexcept : value_(value)
            {
            }
            ~UniqueSocket()
            {
                Reset();
            }
            UniqueSocket(UniqueSocket const&) = delete;
            UniqueSocket& operator=(UniqueSocket const&) = delete;
            UniqueSocket(UniqueSocket&& other) noexcept : value_(std::exchange(other.value_, INVALID_SOCKET))
            {
            }
            UniqueSocket& operator=(UniqueSocket&& other) noexcept
            {
                if (this != &other)
                {
                    Reset();
                    value_ = std::exchange(other.value_, INVALID_SOCKET);
                }
                return *this;
            }
            SOCKET Get() const noexcept
            {
                return value_;
            }
            SOCKET Release() noexcept
            {
                return std::exchange(value_, INVALID_SOCKET);
            }
            void Reset() noexcept
            {
                if (value_ != INVALID_SOCKET) closesocket(std::exchange(value_, INVALID_SOCKET));
            }
        private:
            SOCKET value_{ INVALID_SOCKET };
        };

        [[noreturn]] void ThrowSocketError(char const* operation)
        {
            throw std::system_error(WSAGetLastError(), std::system_category(), operation);
        }

        LanIPv4Address AddressFromSocket(sockaddr_in const& endpoint) noexcept
        {
            const auto number = ntohl(endpoint.sin_addr.s_addr);
            return { static_cast<std::uint8_t>(number >> 24), static_cast<std::uint8_t>(number >> 16),
                static_cast<std::uint8_t>(number >> 8), static_cast<std::uint8_t>(number) };
        }

        class LanRequestLimit final
        {
        public:
            bool TryAccept(LanIPv4Address const& address)
            {
                const auto now = std::chrono::steady_clock::now();
                if (now >= nextWindow_)
                {
                    perAddress_.clear();
                    requestCount_ = 0;
                    nextWindow_ = now + std::chrono::seconds(10);
                }

                const auto number = LanIPv4Number(address);
                auto found = perAddress_.find(number);
                if (requestCount_ >= 24 || (found != perAddress_.end() && found->second >= 6)) return false;
                if (found == perAddress_.end()) found = perAddress_.emplace(number, std::uint8_t{}).first;
                ++requestCount_;
                ++found->second;
                return true;
            }

        private:
            std::map<std::uint32_t, std::uint8_t> perAddress_;
            std::chrono::steady_clock::time_point nextWindow_{};
            std::size_t requestCount_{};
        };

        std::wstring FormatAddress(LanIPv4Address const& address)
        {
            return std::format(L"{}.{}.{}.{}", static_cast<unsigned>(address[0]),
                               static_cast<unsigned>(address[1]), static_cast<unsigned>(address[2]), static_cast<unsigned>(address[3]));
        }
    }

    struct LanRemoteService::Impl final
    {
        struct DetectedPeer final
        {
            LanPeer Peer;
            std::chrono::steady_clock::time_point SeenAt;
        };

        struct PairingMonitor;

        struct PendingPairing final
        {
            std::shared_ptr<LanChannel> Channel;
            LanPeer Peer;
            std::wstring HostName;
            std::chrono::steady_clock::time_point Expires;
            std::shared_ptr<PairingMonitor> Monitor;
        };

        struct PairingMonitor final
        {
            std::mutex Gate;
            std::exception_ptr Failure;
            std::stop_source DialogCancellation;
            std::stop_source PeerMonitorCancellation;
            std::jthread Worker;
            bool Acknowledged{};
        };

        struct IncomingPairing final
        {
            LanPairingPrompt Prompt;
            PairingMonitor Monitor;
            std::mutex Gate;
            std::condition_variable Changed;
            std::optional<bool> Decision;
            bool PromptTaken{};
        };

        static void MonitorPairingConfirmation(LanChannel& channel, PairingMonitor& monitor,
                                               LanDeadline deadline, std::condition_variable* wake = nullptr)
        {
            monitor.Worker = std::jthread([&channel, &monitor, deadline, wake](std::stop_token workerStop)
                                           {
                                               std::stop_callback stopWorker(workerStop, [&monitor]
                                                                             {
                                                                                 monitor.PeerMonitorCancellation.request_stop();
                                                                             });
                                               try
                                               {
                                                   channel.Expect(LanMessage::PairApproved, 0,
                                                                  monitor.PeerMonitorCancellation.get_token(), deadline);
                                                   std::lock_guard lock(monitor.Gate);
                                                   monitor.Acknowledged = true;
                                               }
                                               catch (...)
                                               {
                                                   if (!monitor.PeerMonitorCancellation.stop_requested())
                                                   {
                                                       {
                                                           std::lock_guard lock(monitor.Gate);
                                                           monitor.Failure = std::current_exception();
                                                       }
                                                       monitor.DialogCancellation.request_stop();
                                                   }
                                               }
                                               if (wake) wake->notify_all();
                                           });
        }

        static void MonitorPairingConfirmation(std::shared_ptr<LanChannel> channel, PairingMonitor& monitor,
                                               LanDeadline deadline)
        {
            monitor.Worker = std::jthread([channel = std::move(channel), &monitor, deadline](std::stop_token workerStop)
                                           {
                                               std::stop_callback stopWorker(workerStop, [&monitor]
                                                                             {
                                                                                 monitor.PeerMonitorCancellation.request_stop();
                                                                             });
                                               try
                                               {
                                                   channel->Expect(LanMessage::PairApproved, 0,
                                                                   monitor.PeerMonitorCancellation.get_token(), deadline);
                                                   std::lock_guard lock(monitor.Gate);
                                                   monitor.Acknowledged = true;
                                               }
                                               catch (...)
                                               {
                                                   if (!monitor.PeerMonitorCancellation.stop_requested())
                                                   {
                                                       {
                                                           std::lock_guard lock(monitor.Gate);
                                                           monitor.Failure = std::current_exception();
                                                       }
                                                       monitor.DialogCancellation.request_stop();
                                                   }
                                               }
                                           });
        }

        static std::exception_ptr PairingMonitorFailure(PairingMonitor& monitor)
        {
            std::lock_guard lock(monitor.Gate);
            return monitor.Failure;
        }

        static bool PairingMonitorAcknowledged(PairingMonitor& monitor)
        {
            std::lock_guard lock(monitor.Gate);
            return monitor.Acknowledged;
        }

        static void StopPairingMonitor(PairingMonitor& monitor) noexcept
        {
            monitor.DialogCancellation.request_stop();
            monitor.PeerMonitorCancellation.request_stop();
            monitor.Worker.request_stop();
            if (monitor.Worker.joinable() && monitor.Worker.get_id() != std::this_thread::get_id())
            {
                try { monitor.Worker.join(); } catch (...) {}
            }
        }

        struct HostListener;
        std::wstring CurrentLocalName() const;
        void AcceptLoop(HostListener& host, std::stop_token cancellation);
        void HandleClient(SOCKET socket, std::stop_token cancellation);

        struct HostListener final
        {
            struct ConnectionTask final
            {
                std::atomic_bool Completed{}; // read by the accept loop when reaping this worker
                std::jthread Worker;
            };

            HostListener(std::uint16_t port, std::wstring fingerprint, LoggingService& logging)
                : Tcp(CreateTcpListener(port)), Discovery(CreateDiscoverySocket()), Port(port),
                Fingerprint(std::move(fingerprint)), Log(logging)
            {
            }

            ~HostListener()
            {
                Stop();
            }
            HostListener(HostListener const&) = delete;
            HostListener& operator=(HostListener const&) = delete;

            static UniqueSocket CreateTcpListener(std::uint16_t port)
            {
                UniqueSocket socket{ ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) };
                if (socket.Get() == INVALID_SOCKET) ThrowSocketError("socket(LAN listener)");

                const BOOL exclusive = TRUE;
                if (setsockopt(socket.Get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                               reinterpret_cast<char const*>(&exclusive), sizeof(exclusive)) == SOCKET_ERROR)
                    ThrowSocketError("setsockopt(LAN listener)");
                u_long nonBlocking = 1;
                if (ioctlsocket(socket.Get(), FIONBIO, &nonBlocking) == SOCKET_ERROR)
                    ThrowSocketError("ioctlsocket(LAN listener)");

                sockaddr_in endpoint{};
                endpoint.sin_family = AF_INET;
                endpoint.sin_addr.s_addr = htonl(INADDR_ANY);
                endpoint.sin_port = htons(port);
                if (bind(socket.Get(), reinterpret_cast<sockaddr const*>(&endpoint), sizeof(endpoint)) == SOCKET_ERROR ||
                    listen(socket.Get(), 12) == SOCKET_ERROR)
                    ThrowSocketError("bind/listen(LAN listener)");
                return socket;
            }

            static UniqueSocket CreateDiscoverySocket() noexcept
            {
                UniqueSocket socket{ ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) };
                if (socket.Get() == INVALID_SOCKET) return {};
                const BOOL exclusive = TRUE;
                if (setsockopt(socket.Get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                               reinterpret_cast<char const*>(&exclusive), sizeof(exclusive)) == SOCKET_ERROR) return {};
                u_long nonBlocking = 1;
                if (ioctlsocket(socket.Get(), FIONBIO, &nonBlocking) == SOCKET_ERROR) return {};

                sockaddr_in endpoint{};
                endpoint.sin_family = AF_INET;
                endpoint.sin_addr.s_addr = htonl(INADDR_ANY);
                endpoint.sin_port = htons(static_cast<u_short>(OsmiumSettings::DefaultLanPort));
                if (bind(socket.Get(), reinterpret_cast<sockaddr const*>(&endpoint), sizeof(endpoint)) == SOCKET_ERROR)
                    return {};
                return socket;
            }

            void Start(Impl& owner)
            {
                if (Discovery.Get() == INVALID_SOCKET) Discovery = CreateDiscoverySocket();
                if (Discovery.Get() == INVALID_SOCKET)
                {
                    try
                    {
                        Log.Warn("Could not bind LAN discovery UDP socket");
                    }
                    catch (...)
                    {
                    }
                }
                UpdateDiscoveryResponder(owner.sessions.EffectiveAllowRemoteControl(), owner.CurrentLocalName());
                AcceptWorker = std::jthread([&owner, this](std::stop_token stop)
                                            {
                                                try
                                                {
                                                    owner.AcceptLoop(*this, stop);
                                                }
                                                catch (std::exception const& error)
                                                {
                                                    if (!stop.stop_requested())
                                                        try
                                                        {
                                                            owner.logging.Warn(std::string("LAN listener failed: ") + error.what());
                                                        }
                                                        catch (...)
                                                        {
                                                        }
                                                }
                                                catch (...)
                                                {
                                                    if (!stop.stop_requested())
                                                        try
                                                        {
                                                            owner.logging.Warn("LAN listener stopped after an unknown error");
                                                        }
                                                        catch (...)
                                                        {
                                                        }
                                                }
                                            });
            }

            void UpdateDiscoveryResponder(bool enabled, std::wstring localName)
            {
                std::lock_guard lock(DiscoveryMutex);
                if (DiscoveryWorker.joinable())
                {
                    DiscoveryWorker.request_stop();
                    DiscoveryWorker.join();
                }
                if (!enabled || Discovery.Get() == INVALID_SOCKET) return;

                const auto socketHandle = static_cast<std::uintptr_t>(Discovery.Get());
                const auto port = Port;
                auto fingerprint = Fingerprint;
                auto* log = &Log;
                DiscoveryWorker = std::jthread([socketHandle, port, fingerprint = std::move(fingerprint),
                                               localName = std::move(localName), log](std::stop_token stop) mutable
                                               {
                                                   try
                                                   {
                                                       RunLanDiscoveryResponder(socketHandle, port, std::move(fingerprint), std::move(localName), stop);
                                                   }
                                                   catch (std::exception const& error)
                                                   {
                                                       if (!stop.stop_requested())
                                                           try
                                                           {
                                                               log->Warn(std::string("LAN discovery responder failed: ") + error.what());
                                                           }
                                                           catch (...)
                                                           {
                                                           }
                                                   }
                                                   catch (...)
                                                   {
                                                       if (!stop.stop_requested())
                                                           try
                                                           {
                                                               log->Warn("LAN discovery responder stopped after an unknown error");
                                                           }
                                                           catch (...)
                                                           {
                                                           }
                                                   }
                                               });
            }

            void Stop() noexcept
            {
                if (AcceptWorker.joinable())
                {
                    AcceptWorker.request_stop();
                    AcceptWorker.join();
                }
                UpdateDiscoveryResponder(false, {});
            }

            WinsockSession Winsock; // keep Winsock initialized until both sockets are closed
            UniqueSocket Tcp;
            UniqueSocket Discovery;
            std::uint16_t Port{};
            std::wstring Fingerprint;
            LoggingService& Log;
            std::mutex DiscoveryMutex;
            std::jthread AcceptWorker;
            std::jthread DiscoveryWorker;
        };

        Impl(std::filesystem::path executableDirectory, std::filesystem::path dataDirectory,
             RemoteSessionCoordinator& sessionCoordinator, LoggingService& log, std::wstring deviceName)
            : settings(executableDirectory, dataDirectory, false), sessions(sessionCoordinator), logging(log),
            hostingSettings(settings.ReadSettings()),
            identities(settings.DataDirectory()), localName(SanitizeLanName(deviceName))
        {
        }

        ~Impl()
        {
            Shutdown();
        }

        void Shutdown() noexcept
        {
            {
                std::lock_guard lock(gate);
                if (shuttingDown) return;
                shuttingDown = true;
                shutdownStop.request_stop();
            }
            try
            {
                CompleteIncomingPairing(false);
            }
            catch (...)
            {
            }
            CancelPairing();
            StopHosting();
        }

        void UpdateLocalName(std::wstring deviceName)
        {
            auto sanitized = SanitizeLanName(deviceName);
            std::lock_guard lifecycleLock(hostLifecycle);
            HostListener* current{};
            {
                std::lock_guard lock(gate);
                if (shuttingDown) return;
                localName = std::move(sanitized);
                current = host.get();
            }
            if (current)
                current->UpdateDiscoveryResponder(sessions.EffectiveAllowRemoteControl(), CurrentLocalName());
        }

        std::vector<LanPeer> RefreshDiscovery(std::stop_token cancellation)
        {
            std::stop_source operationSource;
            auto propagateStop = [&operationSource]
                {
                    operationSource.request_stop();
                };
            std::stop_callback callerStop(cancellation, propagateStop);
            std::stop_callback shutdownCallback(shutdownStop.get_token(), propagateStop);
            auto peers = SearchLanPeers(operationSource.get_token());
            auto paired = identities.GetPeers(false);
            std::ranges::sort(paired, {}, &LanTrust::Name);
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(gate);
            Prune(now);
            for (auto& peer : peers)
            {
                if (!detected.contains(peer.Fingerprint) && detected.size() == MaxDiscoveredPeers) continue;
                auto fingerprint = peer.Fingerprint;
                detected.insert_or_assign(std::move(fingerprint), DetectedPeer{ std::move(peer), now });
            }
            return BuildDevices(paired, now);
        }

        std::vector<LanPeer> GetDevices()
        {
            auto paired = identities.GetPeers(false);
            std::ranges::sort(paired, {}, &LanTrust::Name);
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(gate);
            Prune(now);
            return BuildDevices(paired, now);
        }

        std::vector<LanPeer> GetAuthorizedControllers()
        {
            auto controllers = identities.GetPeers(true);
            std::ranges::sort(controllers, {}, &LanTrust::Name);
            std::vector<LanPeer> peers;
            peers.reserve(controllers.size());
            for (auto const& trust : controllers) peers.push_back(FromTrust(trust));
            return peers;
        }

        bool Forget(std::wstring_view fingerprint, bool controller)
        {
            if (sessions.HasActiveHostPipeline()) throw LanRemoteException(L"Lan_ErrorBusy");
            if (!identities.Remove(fingerprint, controller)) return false;
            if (controller) sessions.DisconnectLanController(fingerprint);
            else sessions.DisconnectLanTarget(fingerprint);
            {
                std::lock_guard lock(gate);
                detected.erase(fingerprint);
            }
            return true;
        }

        LanPeer Probe(std::wstring address, std::uint16_t port, std::stop_token cancellation)
        {
            LanIPv4Address parsed{};
            if (port == 0 || !TryParseLanAddress(address, parsed)) throw LanRemoteException(L"Lan_ErrorAddress");
            std::stop_source operationSource;
            auto propagateStop = [&operationSource]
                {
                    operationSource.request_stop();
                };
            std::stop_callback callerStop(cancellation, propagateStop);
            std::stop_callback shutdownCallback(shutdownStop.get_token(), propagateStop);
            const auto operation = operationSource.get_token();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            const auto& identity = identities.GetIdentity();
            auto channel = LanChannel::Connect({ parsed, port }, identity, std::nullopt, operation, deadline);
            channel.Send(LanMessage::Probe, operation, deadline);
            auto nameBytes = channel.Expect(LanMessage::DeviceName, std::nullopt, operation, deadline);
            auto name = DecodeLanName(nameBytes);
            if (!name) throw std::invalid_argument("LAN peer name is invalid");
            const auto fingerprint = channel.PeerFingerprint();
            const auto saved = identities.Find(fingerprint, false);
            const auto remote = channel.Remote();
            LanPeer peer{ fingerprint, saved ? saved->Name : std::move(*name), FormatAddress(remote.Address),
                remote.Port, saved.has_value(), true };
            RememberDetected(peer);
            return peer;
        }

        LanPairingPrompt BeginPairing(LanPeer peer, std::stop_token cancellation)
        {
            std::stop_token serviceCancellation;
            std::wstring deviceName;
            {
                std::lock_guard lock(gate);
                if (shuttingDown) throw std::system_error(std::make_error_code(std::errc::operation_canceled), "LAN service stopped");
                if (pairingActive || pendingPairing) throw LanRemoteException(L"Lan_ErrorBusy");
                pairingActive = true;
                pairingStop = std::stop_source{};
                serviceCancellation = pairingStop.get_token();
                deviceName = localName;
            }

            std::stop_source combinedSource;
            auto propagateStop = [&combinedSource]
                {
                    combinedSource.request_stop();
                };
            std::stop_callback callerStop(cancellation, propagateStop);
            std::stop_callback serviceStop(serviceCancellation, propagateStop);
            std::stop_callback shutdownCallback(shutdownStop.get_token(), propagateStop);
            const auto operation = combinedSource.get_token();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            try
            {
                if (!identities.HasCapacity(peer.Fingerprint, false)) throw LanRemoteException(L"Lan_ErrorTrustFull");
                LanIPv4Address parsed{};
                if (peer.Port == 0 || !TryParseLanAddress(peer.Address, parsed)) throw LanRemoteException(L"Lan_ErrorAddress");
                const auto& identity = identities.GetIdentity();
                auto channel = LanChannel::Connect({ parsed, peer.Port }, identity, peer.Fingerprint, operation, deadline);
                auto localNameBytes = EncodeLanName(deviceName);
                channel.Send(LanMessage::Pair, localNameBytes, operation, deadline);
                auto hostNameBytes = channel.Expect(LanMessage::DeviceName, std::nullopt, operation, deadline);
                auto hostName = DecodeLanName(hostNameBytes);
                if (!hostName) throw std::invalid_argument("LAN host name is invalid");
                auto code = ExchangeLanPairingCode(channel, identity, false, operation, deadline);
                const auto remote = channel.Remote();
                const auto expires = std::chrono::steady_clock::now() + std::chrono::seconds(90);
                auto monitor = std::make_shared<PairingMonitor>();
                PendingPairing pending{ std::make_shared<LanChannel>(std::move(channel)),
                    std::move(peer), std::move(*hostName), expires, monitor };
                LanPairingPrompt prompt{ pending.HostName, FormatAddress(remote.Address) + L":" +
                    std::to_wstring(remote.Port), code, false, expires, monitor->DialogCancellation.get_token() };
                MonitorPairingConfirmation(pending.Channel, *monitor, expires);
                {
                    std::lock_guard lock(gate);
                    if (operation.stop_requested())
                    {
                        StopPairingMonitor(*monitor);
                        throw std::system_error(std::make_error_code(std::errc::operation_canceled),
                                                "LAN pairing cancelled");
                    }
                    pendingPairing.emplace(std::move(pending));
                    pairingActive = false;
                }
                return prompt;
            }
            catch (...)
            {
                std::lock_guard lock(gate);
                pairingActive = false;
                pairingStop = std::stop_source{};
                throw;
            }
        }

        LanPeer CompletePairing(bool approved, std::stop_token cancellation)
        {
            std::optional<PendingPairing> pending;
            std::stop_token serviceCancellation;
            {
                std::lock_guard lock(gate);
                if (shuttingDown) throw std::system_error(std::make_error_code(std::errc::operation_canceled), "LAN service stopped");
                if (pairingActive || !pendingPairing) throw LanRemoteException(L"Lan_ErrorBusy");
                pairingActive = true;
                pending.emplace(std::move(*pendingPairing));
                pendingPairing.reset();
                serviceCancellation = pairingStop.get_token();
            }

            struct PairingReset final
            {
                Impl& Owner;
                std::optional<PendingPairing>& Pending;
                ~PairingReset()
                {
                    if (Pending && Pending->Monitor) StopPairingMonitor(*Pending->Monitor);
                    std::lock_guard lock(Owner.gate);
                    Owner.pairingActive = false;
                    Owner.pairingStop = std::stop_source{};
                }
            } reset{ *this, pending };

            std::stop_source combinedSource;
            auto propagateStop = [&combinedSource]
                {
                    combinedSource.request_stop();
                };
            std::stop_callback callerStop(cancellation, propagateStop);
            std::stop_callback serviceStop(serviceCancellation, propagateStop);
            std::stop_callback shutdownCallback(shutdownStop.get_token(), propagateStop);
            const auto operation = combinedSource.get_token();
            auto& state = *pending;
            std::stop_callback stopPeerMonitor(operation, [monitor = state.Monitor]
                                               {
                                                   monitor->PeerMonitorCancellation.request_stop();
                                               });
            if (operation.stop_requested()) throw std::system_error(
                std::make_error_code(std::errc::operation_canceled), "LAN pairing cancelled");
            if (const auto failure = PairingMonitorFailure(*state.Monitor)) std::rethrow_exception(failure);
            if (std::chrono::steady_clock::now() >= state.Expires) throw LanRemoteException(L"Lan_ErrorTimeout");
            if (!approved)
            {
                StopPairingMonitor(*state.Monitor);
                state.Channel->Reject(LanRejection::Declined, operation, state.Expires);
                throw LanRemoteException(L"Lan_ErrorPairDeclined");
            }
            if (!identities.HasCapacity(state.Peer.Fingerprint, false))
            {
                StopPairingMonitor(*state.Monitor);
                state.Channel->Reject(LanRejection::TrustListFull, operation, state.Expires);
                throw LanRemoteException(L"Lan_ErrorTrustFull");
            }
            state.Channel->Send(LanMessage::PairApproved, operation, state.Expires);
            if (state.Monitor->Worker.joinable()) state.Monitor->Worker.join();
            if (operation.stop_requested()) throw std::system_error(
                std::make_error_code(std::errc::operation_canceled), "LAN pairing cancelled");
            if (const auto failure = PairingMonitorFailure(*state.Monitor)) std::rethrow_exception(failure);
            if (!PairingMonitorAcknowledged(*state.Monitor)) throw LanRemoteException(L"Lan_ErrorTimeout");
            state.Channel->Expect(LanMessage::PairSaved, 0, operation, state.Expires);

            LanTrust trust{ state.Peer.Fingerprint, state.HostName, false, state.Peer.Address, state.Peer.Port };
            if (!identities.TrySave(std::move(trust))) throw LanRemoteException(L"Lan_ErrorTrustFull");
            auto paired = state.Peer;
            paired.Name = state.HostName;
            paired.IsPaired = true;
            paired.IsOnline = true;
            RememberDetected(paired);
            return paired;
        }

        void Connect(LanPeer peer, std::stop_token cancellation)
        {
            const auto trust = identities.Find(peer.Fingerprint, false);
            if (!trust) throw LanRemoteException(L"Lan_ErrorNotPaired");
            LanIPv4Address targetAddress{};
            if (peer.Port == 0 || !TryParseLanAddress(peer.Address, targetAddress))
                throw LanRemoteException(L"Lan_ErrorAddress");

            std::optional<LanEndpoint> savedEndpoint;
            LanIPv4Address savedAddress{};
            if (trust->Port != 0 && TryParseLanAddress(trust->Address, savedAddress))
                savedEndpoint = LanEndpoint{ savedAddress, trust->Port };

            std::stop_source operationSource;
            auto propagateStop = [&operationSource]
                {
                    operationSource.request_stop();
                };
            std::stop_callback callerStop(cancellation, propagateStop);
            std::stop_callback shutdownCallback(shutdownStop.get_token(), propagateStop);
            const auto operation = operationSource.get_token();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            const auto& identity = identities.GetIdentity();
            std::optional<LanChannel> channel;
            try
            {
                channel.emplace(LanChannel::Connect({ targetAddress, peer.Port },
                                                    identity, trust->Fingerprint, operation, deadline));
            }
            catch (...)
            {
                if (!savedEndpoint || (savedEndpoint->Address == targetAddress && savedEndpoint->Port == peer.Port) ||
                    operation.stop_requested()) throw;
                channel.emplace(LanChannel::Connect(*savedEndpoint, identity, trust->Fingerprint, operation, deadline));
            }

            const auto remote = channel->Remote();
            const auto remoteAddress = FormatAddress(remote.Address);
            if (remoteAddress != trust->Address || remote.Port != trust->Port)
                static_cast<void>(identities.UpdateHostAddress(trust->Fingerprint, remoteAddress, remote.Port));
            sessions.RunLanController(std::move(*channel), identities, trust->Name, operation);
        }

        void CancelPairing() noexcept
        {
            std::optional<PendingPairing> abandoned;
            {
                std::lock_guard lock(gate);
                pairingStop.request_stop();
                if (pendingPairing)
                {
                    abandoned.emplace(std::move(*pendingPairing));
                    pendingPairing.reset();
                }
                if (!pairingActive) pairingStop = std::stop_source{};
            }
            if (abandoned && abandoned->Monitor) StopPairingMonitor(*abandoned->Monitor);
        }

        LanHostingState HostingState() const
        {
            {
                std::lock_guard lock(gate);
                if (shuttingDown)
                    return { host != nullptr, hostingSettings.AllowLanRemoteControl, false, false, true, true,
                        host ? host->Port : static_cast<std::uint16_t>(std::clamp(hostingSettings.LanListenPort, 0, 65535)) };
            }
            const bool remoteControlAllowed = sessions.EffectiveAllowRemoteControl();
            const bool hostPipelineBusy = sessions.HasActiveHostPipeline();
            std::lock_guard lock(gate);
            if (shuttingDown)
                return { host != nullptr, hostingSettings.AllowLanRemoteControl, false, false, true, true,
                    host ? host->Port : static_cast<std::uint16_t>(std::clamp(hostingSettings.LanListenPort, 0, 65535)) };
            return { host != nullptr, hostingSettings.AllowLanRemoteControl,
                host && std::chrono::steady_clock::now() < pairingUntil,
                remoteControlAllowed,
                hostPipelineBusy,
                pairingActive || pendingPairing.has_value() || incomingPairing != nullptr,
                host ? host->Port : static_cast<std::uint16_t>(std::clamp(hostingSettings.LanListenPort, 0, 65535)) };
        }

        bool OpenPairingWindow()
        {
            {
                std::lock_guard lock(gate);
                if (shuttingDown) return false;
            }
            if (!sessions.EffectiveAllowRemoteControl() || sessions.HasActiveHostPipeline()) return false;
            std::lock_guard lock(gate);
            if (shuttingDown || !host || pairingUntil > std::chrono::steady_clock::now() || pairingActive ||
                pendingPairing || incomingPairing) return false;
            pairingUntil = std::chrono::steady_clock::now() + std::chrono::seconds(90);
            return true;
        }

        std::optional<LanPairingPrompt> TakeIncomingPairingPrompt()
        {
            std::lock_guard lock(gate);
            if (!incomingPairing || incomingPairing->PromptTaken) return std::nullopt;
            incomingPairing->PromptTaken = true;
            return incomingPairing->Prompt;
        }

        void CompleteIncomingPairing(bool approved)
        {
            std::shared_ptr<IncomingPairing> pending;
            {
                std::lock_guard lock(gate);
                pending = incomingPairing;
            }
            if (!pending) return;
            {
                std::lock_guard lock(pending->Gate);
                if (pending->Decision) return;
                pending->Decision = approved;
            }
            pending->Changed.notify_all();
        }

        void SetHosting(bool enabled, std::uint16_t port)
        {
            if (enabled && port < 1024) throw LanRemoteException(L"Lan_ErrorListenPort");
            std::lock_guard lifecycleLock(hostLifecycle);
            {
                std::lock_guard lock(gate);
                if (shuttingDown) throw LanRemoteException(L"Lan_ErrorBusy");
            }
            const auto previous = HostingState();
            const auto previousSettings = settings.ReadSettings();
            const auto rollbackPort = previous.Port != 0 ? previous.Port :
                static_cast<std::uint16_t>(std::clamp(previousSettings.LanListenPort, 1024, 65535));
            if (sessions.HasActiveHostPipeline())
                throw LanRemoteException(L"Lan_ErrorBusy");
            {
                std::lock_guard lock(gate);
                if (pairingActive || pendingPairing || incomingPairing)
                    throw LanRemoteException(L"Lan_ErrorBusy");
            }
            try
            {
                ReplaceHosting(enabled, port);
            }
            catch (...)
            {
                try
                {
                    ReplaceHosting(previous.IsHosting, rollbackPort);
                }
                catch (...)
                {
                }
                throw LanRemoteException(L"Lan_ErrorListen");
            }

            try
            {
                auto updated = settings.ReadSettings();
                updated.AllowLanRemoteControl = enabled;
                if (port != 0) updated.LanListenPort = port;
                settings.SaveSettings(updated);
                std::lock_guard lock(gate);
                hostingSettings = updated;
            }
            catch (...)
            {
                try
                {
                    ReplaceHosting(previous.IsHosting, rollbackPort);
                }
                catch (...)
                {
                }
                throw LanRemoteException(L"Lan_ErrorStorage");
            }
        }

        void ReplaceHosting(bool enabled, std::uint16_t port)
        {
            {
                std::lock_guard lock(gate);
                if (enabled && host && host->Port == port) return;
            }
            std::unique_ptr<HostListener> next;
            if (enabled) next = std::make_unique<HostListener>(port, identities.GetIdentity().Fingerprint(), logging);

            std::unique_ptr<HostListener> previous;
            {
                std::lock_guard lock(gate);
                previous = std::move(host);
                pairingUntil = {};
            }
            if (previous) previous->Stop();

            HostListener* current{};
            {
                std::lock_guard lock(gate);
                host = std::move(next);
                current = host.get();
            }
            if (current) current->Start(*this);
        }

        void StopHosting() noexcept
        {
            std::lock_guard lifecycleLock(hostLifecycle);
            std::unique_ptr<HostListener> previous;
            {
                std::lock_guard lock(gate);
                previous = std::move(host);
                pairingUntil = {};
            }
            if (previous) previous->Stop();
        }







        void HandleIncomingPairing(LanChannel channel, std::span<std::byte const> nameBytes,
                                   std::stop_token cancellation, LanDeadline handshakeDeadline)
        {
            const auto peerName = DecodeLanName(nameBytes);
            if (!peerName)
            {
                channel.Reject(LanRejection::Unavailable, cancellation, handshakeDeadline);
                return;
            }

            if (!sessions.EffectiveAllowRemoteControl() || sessions.HasActiveHostPipeline())
            {
                channel.Reject(LanRejection::Unavailable, cancellation, handshakeDeadline);
                return;
            }

            const auto now = std::chrono::steady_clock::now();
            bool windowClosed{};
            bool busy{};
            {
                std::lock_guard lock(gate);
                windowClosed = shuttingDown || !host || pairingUntil <= now;
                busy = pairingActive || pendingPairing || incomingPairing;
                if (!windowClosed && !busy)
                {
                    pairingActive = true;
                    pairingUntil = {};
                }
            }
            if (windowClosed)
            {
                channel.Reject(LanRejection::PairingClosed, cancellation, handshakeDeadline);
                return;
            }
            if (busy)
            {
                channel.Reject(LanRejection::Busy, cancellation, handshakeDeadline);
                return;
            }

            std::shared_ptr<IncomingPairing> pending;
            struct PairingReset final
            {
                Impl& Owner;
                std::shared_ptr<IncomingPairing>& Pending;
                ~PairingReset()
                {
                    if (Pending) StopPairingMonitor(Pending->Monitor);
                    std::lock_guard lock(Owner.gate);
                    if (Owner.incomingPairing == Pending) Owner.incomingPairing.reset();
                    Owner.pairingActive = false;
                }
            } reset{ *this, pending };

            const auto fingerprint = channel.PeerFingerprint();
            if (!identities.HasCapacity(fingerprint, true))
            {
                channel.Reject(LanRejection::TrustListFull, cancellation, handshakeDeadline);
                return;
            }

            const auto& identity = identities.GetIdentity();
            auto hostName = EncodeLanName(CurrentLocalName());
            channel.Send(LanMessage::DeviceName, hostName, cancellation, handshakeDeadline);
            const auto code = ExchangeLanPairingCode(channel, identity, true, cancellation, handshakeDeadline);
            const auto remote = channel.Remote();
            const auto approvalDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
            pending = std::make_shared<IncomingPairing>();
            pending->Prompt = { *peerName, FormatAddress(remote.Address), code, true, approvalDeadline,
                pending->Monitor.DialogCancellation.get_token() };
            MonitorPairingConfirmation(channel, pending->Monitor, approvalDeadline, &pending->Changed);
            {
                std::lock_guard lock(gate);
                incomingPairing = pending;
            }

            std::stop_callback cancellationWake(cancellation, [pending]
                                                {
                                                    pending->Monitor.DialogCancellation.request_stop();
                                                    pending->Monitor.PeerMonitorCancellation.request_stop();
                                                    pending->Changed.notify_all();
                                                });
            bool approved{};
            bool decided{};
            {
                std::unique_lock lock(pending->Gate);
                pending->Changed.wait_until(lock, approvalDeadline, [&]
                                            {
                                                return pending->Decision.has_value() || cancellation.stop_requested() ||
                                                    static_cast<bool>(PairingMonitorFailure(pending->Monitor));
                                            });
                decided = pending->Decision.has_value();
                approved = pending->Decision.value_or(false);
            }
            if (cancellation.stop_requested()) return;
            if (const auto failure = PairingMonitorFailure(pending->Monitor)) std::rethrow_exception(failure);
            if (!decided) throw LanRemoteException(L"Lan_ErrorTimeout");
            if (!approved)
            {
                StopPairingMonitor(pending->Monitor);
                channel.Reject(LanRejection::Declined, cancellation, approvalDeadline);
                return;
            }
            if (!sessions.EffectiveAllowRemoteControl() || sessions.HasActiveHostPipeline())
            {
                channel.Reject(LanRejection::Unavailable, cancellation, approvalDeadline);
                return;
            }

            channel.Send(LanMessage::PairApproved, cancellation, approvalDeadline);
            if (pending->Monitor.Worker.joinable()) pending->Monitor.Worker.join();
            if (const auto failure = PairingMonitorFailure(pending->Monitor)) std::rethrow_exception(failure);
            if (!PairingMonitorAcknowledged(pending->Monitor)) throw LanRemoteException(L"Lan_ErrorTimeout");
            LanTrust trust{ fingerprint, *peerName, true, FormatAddress(remote.Address), remote.Port };
            if (!identities.TrySave(std::move(trust)))
            {
                channel.Reject(LanRejection::TrustListFull, cancellation, approvalDeadline);
                return;
            }
            channel.Send(LanMessage::PairSaved, cancellation, approvalDeadline);
        }

        bool AcceptingNewPairs() const
        {
            std::lock_guard lock(gate);
            return !shuttingDown && host && std::chrono::steady_clock::now() < pairingUntil;
        }

        void Prune(std::chrono::steady_clock::time_point now)
        {
            std::erase_if(detected, [&](auto const& entry)
                          {
                              return now - entry.second.SeenAt >= DiscoveryLifetime;
                          });
        }

        void RememberDetected(LanPeer peer)
        {
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(gate);
            Prune(now);
            auto found = detected.find(peer.Fingerprint);
            if (found == detected.end() && detected.size() == MaxDiscoveredPeers)
            {
                const auto oldest = std::ranges::min_element(detected, {},
                                                             [](auto const& entry)
                                                             {
                                                                 return entry.second.SeenAt;
                                                             });
                if (oldest != detected.end()) detected.erase(oldest);
            }
            const auto fingerprint = peer.Fingerprint;
            detected.insert_or_assign(fingerprint, DetectedPeer{ std::move(peer), now });
        }

        std::vector<LanPeer> BuildDevices(std::span<LanTrust const> paired,
                                          std::chrono::steady_clock::time_point now) const
        {
            std::vector<LanPeer> devices;
            devices.reserve(std::min(MaxDiscoveredPeers, paired.size() + detected.size()));
            for (auto const& trust : paired)
            {
                const auto found = detected.find(trust.Fingerprint);
                if (found != detected.end() && now - found->second.SeenAt < DiscoveryLifetime)
                {
                    auto peer = found->second.Peer;
                    peer.Name = trust.Name;
                    peer.IsPaired = true;
                    devices.push_back(std::move(peer));
                }
                else
                {
                    devices.push_back(FromTrust(trust));
                }
            }

            std::vector<DetectedPeer const*> online;
            online.reserve(detected.size());
            for (auto const& [fingerprint, peer] : detected)
                if (now - peer.SeenAt < DiscoveryLifetime) online.push_back(&peer);
            std::ranges::sort(online, {}, [](DetectedPeer const* peer) -> std::wstring_view
                              {
                                  return peer->Peer.Name;
                              });
            for (auto const* peer : online)
            {
                if (devices.size() >= MaxDiscoveredPeers) break;
                if (std::ranges::any_of(paired, [&](LanTrust const& trust)
                                        {
                                            return trust.Fingerprint == peer->Peer.Fingerprint;
                                        })) continue;
                devices.push_back(peer->Peer);
            }
            return devices;
        }

        static LanPeer FromTrust(LanTrust const& trust)
        {
            LanPeer peer;
            peer.Fingerprint = trust.Fingerprint;
            peer.Name = trust.Name;
            peer.Address = trust.Address;
            peer.Port = trust.Port;
            peer.IsPaired = true;
            return peer;
        }

        static constexpr std::size_t MaxDiscoveredPeers = 32;
        static constexpr auto DiscoveryLifetime = std::chrono::seconds(18);
        SettingsService settings;
        RemoteSessionCoordinator& sessions;
        LoggingService& logging;
        OsmiumSettings hostingSettings;
        LanIdentityStore identities;
        std::wstring localName;
        std::mutex hostLifecycle; // serializes listener replacement and shutdown
        mutable std::mutex gate;
        std::map<std::wstring, DetectedPeer, std::less<>> detected;
        std::optional<PendingPairing> pendingPairing;
        std::shared_ptr<IncomingPairing> incomingPairing; // shared by the host worker and App approval dialog
        std::stop_source pairingStop;
        std::stop_source shutdownStop;
        std::unique_ptr<HostListener> host;
        std::chrono::steady_clock::time_point pairingUntil{};
        bool pairingActive{}, shuttingDown{};
    };

    std::wstring LanRemoteService::Impl::CurrentLocalName() const
    {
        std::lock_guard lock(gate);
        return localName;
    }

    void LanRemoteService::Impl::AcceptLoop(LanRemoteService::Impl::HostListener& listener, std::stop_token cancellation)
    {
        constexpr std::size_t MaxInboundConnections = 6;
        std::vector<std::unique_ptr<HostListener::ConnectionTask>> connections;
        connections.reserve(MaxInboundConnections);
        LanRequestLimit requestLimit;
        std::vector<LanNetworkInterface> networks;
        auto nextRefresh = std::chrono::steady_clock::time_point{};

        const auto reapCompleted = [&]
            {
                std::erase_if(connections, [](auto& connection)
                              {
                                  if (!connection->Completed.load(std::memory_order_acquire)) return false;
                                  if (connection->Worker.joinable()) connection->Worker.join();
                                  return true;
                              });
            };

        while (!cancellation.stop_requested())
        {
            reapCompleted();
            WSAPOLLFD descriptor{ listener.Tcp.Get(), POLLRDNORM, 0 };
            const int ready = WSAPoll(&descriptor, 1, 50);
            if (ready == SOCKET_ERROR)
            {
                const int error = WSAGetLastError();
                if (cancellation.stop_requested()) break;
                if (error == WSAEINTR) continue;
                break;
            }
            if (ready == 0 || (descriptor.revents & (POLLRDNORM | POLLERR | POLLHUP | POLLNVAL)) == 0) continue;

            sockaddr_in peerEndpoint{};
            int peerLength = sizeof(peerEndpoint);
            UniqueSocket accepted{ accept(listener.Tcp.Get(), reinterpret_cast<sockaddr*>(&peerEndpoint), &peerLength) };
            if (accepted.Get() == INVALID_SOCKET)
            {
                const int error = WSAGetLastError();
                if (error == WSAEWOULDBLOCK || error == WSAEINTR) continue;
                if (cancellation.stop_requested()) break;
                continue;
            }

            sockaddr_in localEndpoint{};
            int localLength = sizeof(localEndpoint);
            if (getsockname(accepted.Get(), reinterpret_cast<sockaddr*>(&localEndpoint), &localLength) == SOCKET_ERROR ||
                getpeername(accepted.Get(), reinterpret_cast<sockaddr*>(&peerEndpoint), &peerLength) == SOCKET_ERROR)
                continue;

            const auto now = std::chrono::steady_clock::now();
            if (now >= nextRefresh)
            {
                networks = GetLanNetworkInterfaces();
                nextRefresh = now + std::chrono::seconds(2);
            }
            const auto peerAddress = AddressFromSocket(peerEndpoint);
            const auto localAddress = AddressFromSocket(localEndpoint);
            const bool localInterface = std::ranges::any_of(networks, [&](LanNetworkInterface const& network)
                                                            {
                                                                return network.Address == localAddress;
                                                            });
            const bool sameSubnet = std::ranges::any_of(networks, [&](LanNetworkInterface const& network)
                                                        {
                                                            return network.Reaches(peerAddress);
                                                        });
            const bool localPeer = std::ranges::any_of(networks, [&](LanNetworkInterface const& network)
                                                       {
                                                           return network.Address == peerAddress;
                                                       });
            if (!sessions.EffectiveAllowRemoteControl() || !localInterface || !sameSubnet || localPeer ||
                connections.size() >= MaxInboundConnections ||
                !requestLimit.TryAccept(peerAddress)) continue;

            auto connection = std::make_unique<HostListener::ConnectionTask>();
            auto* state = connection.get();
            connection->Worker = std::jthread([this, state, accepted = std::move(accepted), cancellation](std::stop_token workerStop) mutable
                                              {
                                                  std::stop_source operation;
                                                  auto propagateStop = [&operation]
                                                      {
                                                          operation.request_stop();
                                                      };
                                                  std::stop_callback hostStop(cancellation, propagateStop);
                                                  std::stop_callback localStop(workerStop, propagateStop);
                                                  try
                                                  {
                                                      HandleClient(accepted.Release(), operation.get_token());
                                                  }
                                                  catch (std::exception const& error)
                                                  {
                                                      if (!operation.stop_requested())
                                                          try
                                                          {
                                                              logging.Warn(std::string("LAN client request failed: ") + error.what());
                                                          }
                                                          catch (...)
                                                          {
                                                          }
                                                  }
                                                  catch (...)
                                                  {
                                                  }
                                                  state->Completed.store(true, std::memory_order_release);
                                              });
            connections.push_back(std::move(connection));
        }

        for (auto& connection : connections) connection->Worker.request_stop();
        for (auto& connection : connections)
            if (connection->Worker.joinable()) connection->Worker.join();
    }

    void LanRemoteService::Impl::HandleClient(SOCKET socket, std::stop_token cancellation)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
        auto channel = LanChannel::Accept(static_cast<std::uintptr_t>(socket), identities.GetIdentity(), cancellation, deadline);
        auto [type, payload] = channel.Read(cancellation, deadline);
        if (!sessions.EffectiveAllowRemoteControl())
        {
            channel.Reject(LanRejection::Unavailable, cancellation, deadline);
            return;
        }

        if (type == LanMessage::Probe && payload.empty())
        {
            auto name = EncodeLanName(CurrentLocalName());
            channel.Send(LanMessage::DeviceName, name, cancellation, deadline);
            return;
        }
        if (type == LanMessage::Pair && !AcceptingNewPairs())
        {
            channel.Reject(LanRejection::PairingClosed, cancellation, deadline);
            return;
        }
        if (type == LanMessage::Pair)
        {
            HandleIncomingPairing(std::move(channel), payload, cancellation, deadline);
            return;
        }
        if (type == LanMessage::Connect && payload.size() == 2)
        {
            const auto trust = identities.Find(channel.PeerFingerprint(), true);
            if (!trust)
            {
                channel.Reject(LanRejection::NotPaired, cancellation, deadline);
                return;
            }
            sessions.RunLanHost(std::move(channel), std::move(payload), identities, trust->Name, cancellation);
            return;
        }
        channel.Reject(LanRejection::Unavailable, cancellation, deadline);
    }

    LanRemoteService::LanRemoteService(std::filesystem::path executableDirectory, std::filesystem::path dataDirectory,
                                       RemoteSessionCoordinator& sessions, LoggingService& logging, std::wstring localDeviceName)
        : impl_(std::make_unique<Impl>(std::move(executableDirectory), std::move(dataDirectory), sessions, logging,
                                       std::move(localDeviceName)))
    {
    }

    LanRemoteService::~LanRemoteService() = default;

    void LanRemoteService::Shutdown() noexcept
    {
        impl_->Shutdown();
    }

    void LanRemoteService::UpdateLocalName(std::wstring localDeviceName)
    {
        impl_->UpdateLocalName(std::move(localDeviceName));
    }

    void LanRemoteService::SetHosting(bool enabled, std::uint16_t port)
    {
        impl_->SetHosting(enabled, port);
    }

    bool LanRemoteService::OpenPairingWindow()
    {
        return impl_->OpenPairingWindow();
    }

    LanHostingState LanRemoteService::HostingState() const
    {
        return impl_->HostingState();
    }

    std::optional<LanPairingPrompt> LanRemoteService::TakeIncomingPairingPrompt()
    {
        return impl_->TakeIncomingPairingPrompt();
    }

    void LanRemoteService::CompleteIncomingPairing(bool approved)
    {
        impl_->CompleteIncomingPairing(approved);
    }

    std::vector<LanPeer> LanRemoteService::RefreshDiscovery(std::stop_token cancellation)
    {
        return impl_->RefreshDiscovery(cancellation);
    }

    std::vector<LanPeer> LanRemoteService::GetDevices()
    {
        return impl_->GetDevices();
    }

    std::vector<LanPeer> LanRemoteService::GetAuthorizedControllers()
    {
        return impl_->GetAuthorizedControllers();
    }

    bool LanRemoteService::Forget(std::wstring_view fingerprint, bool controller)
    {
        return impl_->Forget(fingerprint, controller);
    }

    LanPeer LanRemoteService::Probe(std::wstring address, std::uint16_t port, std::stop_token cancellation)
    {
        return impl_->Probe(std::move(address), port, cancellation);
    }

    LanPairingPrompt LanRemoteService::BeginPairing(LanPeer peer, std::stop_token cancellation)
    {
        return impl_->BeginPairing(std::move(peer), cancellation);
    }

    LanPeer LanRemoteService::CompletePairing(bool approved, std::stop_token cancellation)
    {
        return impl_->CompletePairing(approved, cancellation);
    }

    void LanRemoteService::Connect(LanPeer peer, std::stop_token cancellation)
    {
        impl_->Connect(std::move(peer), cancellation);
    }

    void LanRemoteService::CancelPairing() noexcept
    {
        impl_->CancelPairing();
    }
}
