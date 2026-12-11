module;
#include <windows.h>
#include <winhttp.h>

module Osmium.Core.CloudRelayTransport;

import std;
import winrt_base;
import winrt.Windows.Data.Json;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::size_t MaxPacketBytes = 32768;
        constexpr std::size_t MaxBatchPayloadBytes = 36864;
        constexpr std::size_t MaxIncomingFrameBytes = 131072;

        struct InternetCloser final { void operator()(void* value) const noexcept { if (value) WinHttpCloseHandle(value); } };
        using InternetHandle = std::unique_ptr<void, InternetCloser>;

        std::string Utf8(std::wstring_view value)
        {
            return winrt::to_string(winrt::hstring(value));
        }

        std::wstring PercentEncode(std::wstring_view value)
        {
            const auto text = Utf8(value);
            constexpr wchar_t Hex[] = L"0123456789ABCDEF";
            std::wstring result;
            for (unsigned char c : text)
            {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '_' || c == '.' || c == '~') result.push_back(static_cast<wchar_t>(c));
                else { result.push_back(L'%'); result.push_back(Hex[c >> 4]); result.push_back(Hex[c & 0x0f]); }
            }
            return result;
        }

        std::wstring NormalizeOrigin(std::wstring_view input)
        {
            std::wstring value(input);
            if (value.starts_with(L"wss://")) value.replace(0, 6, L"https://");
            else if (value.starts_with(L"ws://")) value.replace(0, 5, L"http://");
            else if (!value.starts_with(L"http://") && !value.starts_with(L"https://")) value = L"https://" + value;
            return value;
        }

        std::wstring ReadWebSocketText(HINTERNET socket, std::chrono::steady_clock::time_point deadline,
            std::stop_token cancellation)
        {
            std::string body;
            std::array<char, 4096> buffer{};
            while (!cancellation.stop_requested() && std::chrono::steady_clock::now() < deadline)
            {
                DWORD received{};
                WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
                const DWORD status = WinHttpWebSocketReceive(socket, buffer.data(), static_cast<DWORD>(buffer.size()), &received, &type);
                if (status == ERROR_WINHTTP_TIMEOUT) continue;
                if (status != NO_ERROR || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) return {};
                if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
                {
                    if (body.size() + received > 4096) return {};
                    body.append(buffer.data(), received);
                    if (type != WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) continue;
                    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body.data(),
                        static_cast<int>(body.size()), nullptr, 0);
                    if (length <= 0) return {};
                    std::wstring result(static_cast<std::size_t>(length), L'\0');
                    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body.data(), static_cast<int>(body.size()), result.data(), length);
                    return result;
                }
                return {};
            }
            return {};
        }
    }

    CloudRelayTransport::CloudRelayTransport(Engine& engine, LoggingService& logging,
        Engine::Transport transport, std::wstring endpointLabel)
        : engine_(engine), logging_(logging), transport_(std::move(transport)), endpointLabel_(std::move(endpointLabel)) { }

    void CloudRelayTransport::ConfigureAdvancedTuning(int maxVideoQueueKb, int maxSendWindowKb, int silenceTimeoutMs) noexcept
    {
        advancedMaxVideoQueueBytes_.store(std::clamp(maxVideoQueueKb, 128, 2048) * 1024, std::memory_order_release);
        advancedMaxSendWindowBytes_.store(std::clamp(maxSendWindowKb, 256, 4096) * 1024, std::memory_order_release);
        advancedSilenceTimeoutMs_.store(std::clamp(silenceTimeoutMs, 2000, 15000), std::memory_order_release);
    }

    int CloudRelayTransport::AdvancedSilenceTimeoutMs() noexcept
    {
        return advancedSilenceTimeoutMs_.load(std::memory_order_acquire);
    }

    bool CloudRelayTransport::IsSilent() const noexcept
    {
        if (closed_ || !connected_) return false;
        const auto lastReceive = lastReceiveTick_.load(std::memory_order_acquire);
        return lastReceive != 0 && GetTickCount64() - static_cast<ULONGLONG>(lastReceive) >=
            static_cast<ULONGLONG>(AdvancedSilenceTimeoutMs());
    }

    CloudRelayTransport::~CloudRelayTransport() { Close(); }

    std::wstring CloudRelayTransport::BuildRelayUri(std::wstring_view signalingOrigin, std::wstring_view relayPath,
        std::wstring_view sessionId, std::wstring_view role, std::wstring_view relayToken,
        std::optional<std::wstring_view> routeId)
    {
        std::wstring rawPath(relayPath);
        if (rawPath.empty()) rawPath = L"/relay";
        const auto admission = routeId && !routeId->empty()
            ? L"routeId=" + PercentEncode(*routeId) : L"token=" + PercentEncode(relayToken);
        const auto query = L"sessionId=" + PercentEncode(sessionId) + L"&role=" + PercentEncode(role) + L"&" + admission + L"&flow=1";
        const auto absolute = rawPath.starts_with(L"ws://") || rawPath.starts_with(L"wss://") ||
            rawPath.starts_with(L"http://") || rawPath.starts_with(L"https://");
        if (!absolute)
        {
            auto origin = NormalizeOrigin(signalingOrigin);
            std::wstring path = rawPath.starts_with(L"/") ? rawPath : L"/" + rawPath;
            const auto queryOffset = origin.find_first_of(L"?#");
            if (queryOffset != std::wstring::npos) origin.resize(queryOffset);
            const auto originSlash = origin.find(L'/', origin.find(L"://") + 3);
            if (originSlash != std::wstring::npos) origin.resize(originSlash);
            const auto scheme = origin.starts_with(L"https://") ? L"wss://" : L"ws://";
            origin.replace(0, origin.find(L"://") + 3, scheme);
            return origin + path + L"?" + query;
        }
        if (rawPath.starts_with(L"https://")) rawPath.replace(0, 8, L"wss://");
        else if (rawPath.starts_with(L"http://")) rawPath.replace(0, 7, L"ws://");
        const auto marker = rawPath.find(L"://");
        const auto slash = rawPath.find(L'/', marker + 3);
        const auto host = slash == std::wstring::npos ? rawPath : rawPath.substr(0, slash);
        auto path = slash == std::wstring::npos ? L"/relay" : rawPath.substr(slash);
        const auto queryAt = path.find_first_of(L"?#");
        if (queryAt != std::wstring::npos) path.resize(queryAt);
        if (path.empty() || path == L"/") path = L"/relay";
        return host + path + L"?" + query;
    }

    bool CloudRelayTransport::Connect(std::wstring_view relayUri, std::span<std::uint8_t const, 16> sessionToken,
        std::int32_t localRole, std::chrono::milliseconds peerReadyTimeout, SignalingClient* signaling,
        RelayFallbackRoute const* route, std::wstring_view ticket, std::stop_token cancellation)
    {
        Close();
        closed_ = false;
        peerReady_ = false;
        route_.reset();
        flowControl_ = false;
        pendingAckBytes_ = 0;
        receivedBytes_ = lastAckBytes_ = 0;
        lastAckTick_ = 0;
        lastReceiveTick_ = GetTickCount64();
        sendWindow_.Reset(advancedMaxSendWindowBytes_.load(std::memory_order_acquire));
        { std::scoped_lock lock(mutex_); connectionInfo_.reset(); ClearQueues(); }
        try
        {
            auto uri = NormalizeOrigin(relayUri);
            if (cancellation.stop_requested()) return false;
            std::wstring host(256, L'\0'), path(4096, L'\0'), extra(2048, L'\0');
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.lpszHostName = host.data(); parts.dwHostNameLength = static_cast<DWORD>(host.size());
            parts.lpszUrlPath = path.data(); parts.dwUrlPathLength = static_cast<DWORD>(path.size());
            parts.lpszExtraInfo = extra.data(); parts.dwExtraInfoLength = static_cast<DWORD>(extra.size());
            if (!WinHttpCrackUrl(uri.c_str(), static_cast<DWORD>(uri.size()), 0, &parts) || parts.dwHostNameLength == 0 ||
                (parts.nScheme != INTERNET_SCHEME_HTTPS && parts.nScheme != INTERNET_SCHEME_HTTP) ||
                (route && parts.nScheme != INTERNET_SCHEME_HTTPS))
                throw std::runtime_error("Invalid relay URL");
            host.resize(parts.dwHostNameLength); path.resize(parts.dwUrlPathLength); extra.resize(parts.dwExtraInfoLength);
            const auto access = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
            InternetHandle session(WinHttpOpen(L"Osmium", access, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
            if (!session) throw std::system_error(GetLastError(), std::system_category(), "WinHTTP initialization failed");
            InternetHandle connection(WinHttpConnect(session.get(), host.c_str(), parts.nPort, 0));
            if (!connection) throw std::system_error(GetLastError(), std::system_category(), "Relay connection failed");
            auto requestPath = path + extra;
            if (requestPath.empty()) requestPath = L"/relay";
            InternetHandle request(WinHttpOpenRequest(connection.get(), L"GET", requestPath.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
            if (!request) throw std::system_error(GetLastError(), std::system_category(), "Relay request creation failed");
            WinHttpSetTimeouts(request.get(), 8000, 8000, 8000, 1000);
            if (!ticket.empty())
            {
                const auto authorization = L"Authorization: Bearer " + std::wstring(ticket);
                if (!WinHttpAddRequestHeaders(request.get(), authorization.c_str(), static_cast<DWORD>(authorization.size()), WINHTTP_ADDREQ_FLAG_ADD))
                    throw std::system_error(GetLastError(), std::system_category(), "Relay authorization header failed");
            }
            if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) ||
                !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
                !WinHttpReceiveResponse(request.get(), nullptr)) throw std::system_error(GetLastError(), std::system_category(), "Relay WebSocket upgrade failed");
            InternetHandle webSocket(WinHttpWebSocketCompleteUpgrade(request.get(), 0));
            if (!webSocket) throw std::system_error(GetLastError(), std::system_category(), "Relay WebSocket creation failed");
            webSocket_ = webSocket.release();
            httpConnection_ = connection.release();
            httpSession_ = session.release();
            std::ranges::copy(sessionToken, sessionToken_.begin());
            localRole_ = localRole;
            if (route)
            {
                if (route->RouteId.empty() || ticket.empty()) throw std::runtime_error("Missing relay admission");
                const auto challengeText = ReadWebSocketText(static_cast<HINTERNET>(webSocket_),
                    std::chrono::steady_clock::now() + std::chrono::seconds(15), cancellation);
                if (challengeText.empty() || !signaling) throw std::runtime_error("Relay authentication challenge was not received");
                const auto challenge = winrt::Windows::Data::Json::JsonObject::Parse(winrt::hstring(challengeText));
                if (challenge.GetNamedString(L"type", L"") != L"relay_auth_challenge" ||
                    challenge.GetNamedString(L"routeId", L"") != route->RouteId) throw std::runtime_error("Relay authentication challenge mismatch");
                const auto proof = challenge.GetNamedString(L"proof", L"");
                if (proof.size() != 64 || !signaling->VerifyRelayProof(*route, proof, cancellation))
                    throw std::runtime_error("Relay node authentication failed");
                route_ = *route;
            }
            connected_ = true;
            sender_ = std::jthread([this](std::stop_token stop)
            {
                try { SendLoop(stop); }
                catch (...) { connected_ = false; changed_.notify_all(); }
            });
            receiver_ = std::jthread([this](std::stop_token stop)
            {
                try
                {
                    winrt::init_apartment(winrt::apartment_type::multi_threaded);
                    try { ReceiveLoop(stop); } catch (...) { connected_ = false; changed_.notify_all(); }
                    winrt::uninit_apartment();
                }
                catch (...) { connected_ = false; changed_.notify_all(); }
            });
            std::unique_lock lock(mutex_);
            const auto deadline = std::chrono::steady_clock::now() + peerReadyTimeout;
            while (!peerReady_ && connected_ && !cancellation.stop_requested())
            {
                if (std::chrono::steady_clock::now() >= deadline) break;
                changed_.wait_for(lock, std::chrono::milliseconds(50));
            }
            if (!peerReady_ || cancellation.stop_requested())
            {
                lock.unlock();
                Close();
                return false;
            }
            RelayConnectionInfo info;
            info.Endpoint = (parts.nScheme == INTERNET_SCHEME_HTTPS ? L"wss://" : L"ws://") + host + L":" + std::to_wstring(parts.nPort);
            if (route && route->Node)
            {
                info.Location = route->Node->Location;
                info.NodeLabel = route->Node->Label;
                info.Isp = route->Node->Isp;
            }
            connectionInfo_ = std::move(info);
            return true;
        }
        catch (std::exception const& error)
        {
            Log(error.what());
            Close();
            return false;
        }
        catch (...)
        {
            Log("Relay connection failed");
            Close();
            return false;
        }
    }

    void CloudRelayTransport::ClearQueues()
    {
        controlQueue_.clear();
        audioQueue_.clear();
        videoQueue_.clear();
        controlBytes_ = videoBytes_ = 0;
        droppedVideoGroup_ = 0;
    }

    bool CloudRelayTransport::QueuePacket(std::span<std::uint8_t const> bytes, std::int32_t group) noexcept
    {
        if (bytes.empty() || bytes.size() > MaxPacketBytes || closed_ || !connected_) return false;
        try
        {
            Packet packet;
            packet.Bytes.resize(bytes.size() + 2);
            packet.Bytes[0] = static_cast<std::uint8_t>(bytes.size() & 0xff);
            packet.Bytes[1] = static_cast<std::uint8_t>((bytes.size() >> 8) & 0xff);
            std::ranges::copy(bytes, packet.Bytes.begin() + 2);
            packet.Group = group;
            packet.QueuedAt = GetTickCount64();
            std::scoped_lock lock(mutex_);
            if (closed_ || !connected_) return false;
            if (group == 0)
            {
                // Never silently drop input, control messages or auxiliary data.
                if (controlBytes_ + packet.Bytes.size() > 16 * 1024 * 1024) return false;
                controlBytes_ += packet.Bytes.size();
                controlQueue_.push_back(std::move(packet));
            }
            else if (group == -1)
            {
                while (audioQueue_.size() >= 8) audioQueue_.pop_front();
                audioQueue_.push_back(std::move(packet));
            }
            else
            {
                const bool keyFrame = group <= -2;
                if (!keyFrame && group == droppedVideoGroup_) return true;
                const auto maxVideoBytes = static_cast<std::size_t>(advancedMaxVideoQueueBytes_.load(std::memory_order_acquire));
                const auto limit = keyFrame ? maxVideoBytes * 2 : maxVideoBytes;
                while (videoBytes_ + packet.Bytes.size() > limit && !videoQueue_.empty())
                {
                    const auto oldestGroup = videoQueue_.front().Group;
                    if (oldestGroup <= -2 && (!keyFrame || oldestGroup == group))
                    {
                        if (!keyFrame) { droppedVideoGroup_ = group; return true; }
                        break;
                    }
                    if (oldestGroup > 0) droppedVideoGroup_ = oldestGroup;
                    while (!videoQueue_.empty() && videoQueue_.front().Group == oldestGroup)
                    {
                        videoBytes_ -= videoQueue_.front().Bytes.size();
                        videoQueue_.pop_front();
                    }
                    if (oldestGroup == group) return true;
                }
                videoBytes_ += packet.Bytes.size();
                videoQueue_.push_back(std::move(packet));
            }
            changed_.notify_all();
            return true;
        }
        catch (...) { return false; }
    }

    void CloudRelayTransport::SendLoop(std::stop_token stopToken)
    {
        while (!stopToken.stop_requested() && connected_ && !closed_)
        {
            std::vector<std::uint8_t> batch;
            std::int64_t acknowledgement{};
            {
                std::unique_lock lock(mutex_);
                changed_.wait_for(lock, std::chrono::milliseconds(50), [&]
                {
                    if (closed_ || stopToken.stop_requested() || !connected_) return true;
                    if (!peerReady_) return false;
                    if (pendingAckBytes_ || !controlQueue_.empty() || !audioQueue_.empty()) return true;
                    return !videoQueue_.empty() && (!flowControl_ || localRole_ != 2 ||
                        sendWindow_.Available() >= static_cast<int>(videoQueue_.front().Bytes.size()));
                });
                if (closed_ || stopToken.stop_requested() || !connected_) return;
                if (!peerReady_) continue;
                acknowledgement = pendingAckBytes_.exchange(0);
                batch.reserve(MaxBatchPayloadBytes);
                auto take = [&batch](std::deque<Packet>& queue, std::size_t* bytes)
                {
                    if (queue.empty() || batch.size() + queue.front().Bytes.size() > MaxBatchPayloadBytes) return false;
                    auto const& packet = queue.front().Bytes;
                    batch.insert(batch.end(), packet.begin(), packet.end());
                    if (bytes) *bytes -= packet.size();
                    queue.pop_front();
                    return true;
                };
                while (take(controlQueue_, &controlBytes_)) {}
                while (controlQueue_.empty() && take(audioQueue_, nullptr)) {}
                while (controlQueue_.empty() && audioQueue_.empty() && !videoQueue_.empty())
                {
                    auto const& packet = videoQueue_.front();
                    if (packet.Group > 0 && (packet.Group == droppedVideoGroup_ ||
                        (flowControl_ && GetTickCount64() - packet.QueuedAt > 300)))
                    {
                        droppedVideoGroup_ = packet.Group;
                        videoBytes_ -= packet.Bytes.size();
                        videoQueue_.pop_front();
                        continue;
                    }
                    if (flowControl_ && localRole_ == 2 && static_cast<int>(batch.size() + packet.Bytes.size()) > sendWindow_.Available()) break;
                    if (!take(videoQueue_, &videoBytes_)) break;
                }
            }
            const auto socket = static_cast<HINTERNET>(webSocket_);
            if (acknowledgement > 0)
            {
                auto ack = std::string("{\"type\":\"relay_ack\",\"bytes\":") + std::to_string(acknowledgement) + "}";
                if (WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                    ack.data(), static_cast<DWORD>(ack.size())) != NO_ERROR)
                {
                    connected_ = false;
                    changed_.notify_all();
                    return;
                }
            }
            if (batch.empty()) continue;
            sendWindow_.Sent(static_cast<int>(batch.size()));
            if (WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE,
                batch.data(), static_cast<DWORD>(batch.size())) != NO_ERROR)
            {
                Log("Cloud relay send failed");
                connected_ = false;
                changed_.notify_all();
                return;
            }
        }
    }

    bool CloudRelayTransport::BindNative()
    {
        if (peerReady_) return true;
        // Bind this relay object to its own native transport. The callback context is borrowed;
        // Close() must drain native invocations before this object can be destroyed.
        // 这是实例隔离（instance isolation），每条 Relay 只投递到自己的发送队列。
        if (closed_ || !engine_.EnableTransportRelay(transport_, std::span<std::uint8_t const, 16>(sessionToken_),
            localRole_, endpointLabel_,
            [](void* context, std::uint8_t const* data, std::int32_t length, std::int32_t group) noexcept -> std::int32_t
            {
                if (!data || length <= 0) return 0;
                auto& relay = *static_cast<CloudRelayTransport*>(context);
                return relay.QueuePacket({data, static_cast<std::size_t>(length)}, group) ? 1 : 0;
            }, this))
        {
            Log("Could not bind the native transport to its cloud relay");
            connected_ = false;
            changed_.notify_all();
            return false;
        }
        peerReady_ = true;
        changed_.notify_all();
        return true;
    }

    void CloudRelayTransport::RecordReceivedBatch(std::size_t bytes)
    {
        receivedBytes_ += static_cast<std::int64_t>(bytes);
        if (localRole_ == 2 || !flowControl_) return;
        const auto now = GetTickCount64();
        if (now - lastAckTick_ < 20 && receivedBytes_ - lastAckBytes_ < 32 * 1024) return;
        lastAckTick_ = now;
        lastAckBytes_ = receivedBytes_;
        pendingAckBytes_.store(receivedBytes_, std::memory_order_release);
        changed_.notify_all();
    }

    void CloudRelayTransport::ReceiveLoop(std::stop_token stopToken)
    {
        std::array<std::byte, 16 * 1024> buffer{};
        std::vector<std::byte> frame;
        bool overflow{};
        while (!stopToken.stop_requested() && connected_ && !closed_)
        {
            DWORD received{};
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
            const auto status = WinHttpWebSocketReceive(static_cast<HINTERNET>(webSocket_), buffer.data(),
                static_cast<DWORD>(buffer.size()), &received, &type);
            if (status == ERROR_WINHTTP_TIMEOUT) continue;
            if (status != NO_ERROR || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) break;
            lastReceiveTick_ = GetTickCount64();
            if (!overflow)
            {
                if (frame.size() + received > MaxIncomingFrameBytes) { frame.clear(); overflow = true; }
                else if (received) frame.insert(frame.end(), buffer.begin(), buffer.begin() + received);
            }
            if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE) continue;
            if (overflow) { overflow = false; frame.clear(); continue; }
            if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
            {
                try
                {
                    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                        reinterpret_cast<char const*>(frame.data()), static_cast<int>(frame.size()), nullptr, 0);
                    if (count > 0)
                    {
                        std::wstring text(static_cast<std::size_t>(count), L'\0');
                        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<char const*>(frame.data()),
                            static_cast<int>(frame.size()), text.data(), count);
                        HandleText(text);
                    }
                }
                catch (...) {}
            }
            else if (type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE && frame.size() >= 10)
            {
                if (route_ && !peerReady_) break; // authenticated allocations require a matching peer-ready message
                if (!BindNative()) break;
                RecordReceivedBatch(frame.size());
                if (!closed_ && !engine_.PushTransportRelayBatch(transport_, std::span<std::uint8_t const>(
                    reinterpret_cast<std::uint8_t const*>(frame.data()), frame.size())))
                    Log("Native relay packet delivery failed");
            }
            frame.clear();
        }
        connected_ = false;
        changed_.notify_all();
    }

    void CloudRelayTransport::HandleText(std::wstring_view text)
    {
        try
        {
            const auto message = winrt::Windows::Data::Json::JsonObject::Parse(winrt::hstring(text));
            const auto type = message.GetNamedString(L"type", L"");
            if (type == L"relay_peer_ready")
            {
                if (route_ && message.GetNamedString(L"routeId", L"") != route_->RouteId) return;
                flowControl_ = message.GetNamedBoolean(L"flowControl", false);
                BindNative();
            }
            else if (type == L"relay_ack" && localRole_ == 2 && flowControl_)
            {
                const double bytes = message.GetNamedNumber(L"bytes", -1);
                if (std::isfinite(bytes) && bytes >= 0 && bytes < 9007199254740992.0 && std::floor(bytes) == bytes &&
                    sendWindow_.Acknowledge(static_cast<std::int64_t>(bytes), static_cast<std::int64_t>(GetTickCount64())))
                    changed_.notify_all();
            }
        }
        catch (...) {}
    }

    void CloudRelayTransport::Log(std::string message) noexcept
    {
        try { logging_.Warn(message); } catch (...) {}
    }

    std::optional<RelayConnectionInfo> CloudRelayTransport::ConnectionInfo() const
    {
        std::scoped_lock lock(mutex_);
        return connectionInfo_;
    }

    std::wstring CloudRelayTransport::EndpointLabel() const
    {
        std::scoped_lock lock(mutex_);
        return connectionInfo_ && !connectionInfo_->Location.empty() ? connectionInfo_->Location + L" (" + endpointLabel_ + L")" : endpointLabel_;
    }

    void CloudRelayTransport::Close() noexcept
    {
        if (closed_.exchange(true)) return;
        connected_ = false;
        changed_.notify_all();
        sender_.request_stop();
        receiver_.request_stop();
        // Keep the handle value stable while sender and receiver are unwinding.
        if (webSocket_) WinHttpCloseHandle(static_cast<HINTERNET>(webSocket_));
        if (sender_.joinable()) sender_.join();
        if (receiver_.joinable()) receiver_.join();
        // The relay workers are stopped first; this native drain then guarantees no send-thread
        // callback still dereferences `this` when the CloudRelayTransport owner releases it.
        engine_.ClearTransportRelaySendContext(transport_, this);
        webSocket_ = nullptr;
        if (httpConnection_) WinHttpCloseHandle(static_cast<HINTERNET>(std::exchange(httpConnection_, nullptr)));
        if (httpSession_) WinHttpCloseHandle(static_cast<HINTERNET>(std::exchange(httpSession_, nullptr)));
        std::scoped_lock lock(mutex_);
        ClearQueues();
        connectionInfo_.reset();
    }
}
