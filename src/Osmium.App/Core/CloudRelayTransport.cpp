module;
#include <windows.h>
#include <winhttp.h>

module Osmium.Core.CloudRelayTransport;

import std;
import winrt.base;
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
        : engine_(engine), logging_(logging), transport_(transport), endpointLabel_(std::move(endpointLabel)) { }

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
        { std::scoped_lock lock(mutex_); connectionInfo_.reset(); sendQueue_.clear(); queuedBytes_ = 0; }
        try
        {
            std::wstring uri(relayUri);
            std::wstring host(256, L'\0'), path(4096, L'\0'), extra(2048, L'\0');
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.lpszHostName = host.data(); parts.dwHostNameLength = static_cast<DWORD>(host.size());
            parts.lpszUrlPath = path.data(); parts.dwUrlPathLength = static_cast<DWORD>(path.size());
            parts.lpszExtraInfo = extra.data(); parts.dwExtraInfoLength = static_cast<DWORD>(extra.size());
            if (!WinHttpCrackUrl(uri.c_str(), static_cast<DWORD>(uri.size()), 0, &parts) || parts.dwHostNameLength == 0)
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
            WinHttpSetTimeouts(request.get(), 1000, 1000, 1000, 1000);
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
            std::ranges::copy(sessionToken, sessionToken_.begin());
            localRole_ = localRole;
            if (route)
            {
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
            engine_.SetRelaySendHandler([this](std::span<std::uint8_t const> bytes, std::int32_t droppable)
            { return QueuePacket(bytes, droppable) ? 1 : 0; });
            sender_ = std::jthread([this](std::stop_token stop) { SendLoop(stop); });
            receiver_ = std::jthread([this](std::stop_token stop) { ReceiveLoop(stop); });
            std::unique_lock lock(mutex_);
            const auto deadline = std::chrono::steady_clock::now() + peerReadyTimeout;
            while (!peerReady_ && connected_ && !cancellation.stop_requested())
            {
                if (std::chrono::steady_clock::now() >= deadline) break;
                changed_.wait_for(lock, std::chrono::milliseconds(50));
            }
            if (!peerReady_)
            {
                lock.unlock();
                Close();
                return false;
            }
            RelayConnectionInfo info;
            info.Endpoint = std::wstring(relayUri);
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
    }

    bool CloudRelayTransport::QueuePacket(std::span<std::uint8_t const> bytes, std::int32_t dropGroupId) noexcept
    {
        if (bytes.empty() || bytes.size() > MaxPacketBytes || closed_) return false;
        try
        {
            std::vector<std::uint8_t> packet(bytes.size() + 2);
            packet[0] = static_cast<std::uint8_t>(bytes.size() & 0xff);
            packet[1] = static_cast<std::uint8_t>((bytes.size() >> 8) & 0xff);
            std::ranges::copy(bytes, packet.begin() + 2);
            std::scoped_lock lock(mutex_);
            if (closed_ || !connected_) return false;
            if (queuedBytes_ + packet.size() > 1024 * 1024)
            {
                if (dropGroupId != 0) return true;
                return false;
            }
            queuedBytes_ += packet.size();
            sendQueue_.push_back(std::move(packet));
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
            {
                std::unique_lock lock(mutex_);
                changed_.wait_for(lock, std::chrono::milliseconds(100), [&]
                { return closed_ || stopToken.stop_requested() || !sendQueue_.empty(); });
                if (closed_ || stopToken.stop_requested()) return;
                batch.reserve(MaxBatchPayloadBytes);
                while (!sendQueue_.empty())
                {
                    auto const& front = sendQueue_.front();
                    if (!batch.empty() && batch.size() + front.size() > MaxBatchPayloadBytes) break;
                    if (front.size() > MaxBatchPayloadBytes) { queuedBytes_ -= front.size(); sendQueue_.pop_front(); continue; }
                    batch.insert(batch.end(), front.begin(), front.end());
                    queuedBytes_ -= front.size();
                    sendQueue_.pop_front();
                    if (batch.size() >= MaxBatchPayloadBytes) break;
                }
            }
            if (batch.empty()) continue;
            const auto status = WinHttpWebSocketSend(static_cast<HINTERNET>(webSocket_), WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE,
                batch.data(), static_cast<DWORD>(batch.size()));
            if (status != NO_ERROR)
            {
                Log("Cloud relay send failed");
                connected_ = false;
                changed_.notify_all();
                return;
            }
        }
    }

    void CloudRelayTransport::ReceiveLoop(std::stop_token stopToken)
    {
        std::array<std::byte, 16 * 1024> buffer{};
        std::vector<std::byte> frame;
        while (!stopToken.stop_requested() && connected_ && !closed_)
        {
            DWORD received{};
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
            const DWORD status = WinHttpWebSocketReceive(static_cast<HINTERNET>(webSocket_), buffer.data(),
                static_cast<DWORD>(buffer.size()), &received, &type);
            if (status == ERROR_WINHTTP_TIMEOUT) continue;
            if (status != NO_ERROR || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) break;
            if (type == WINHTTP_WEB_SOCKET_PING_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_PONG_BUFFER_TYPE) continue;
            if (frame.size() + received > MaxIncomingFrameBytes) { frame.clear(); continue; }
            if (received) frame.insert(frame.end(), buffer.begin(), buffer.begin() + received);
            if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE) continue;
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
                catch (...) { }
                frame.clear();
            }
            else if (type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE)
            {
                if (peerReady_ && !frame.empty())
                {
                    if (!engine_.PushTransportRelayBatch(transport_, std::span<std::uint8_t const>(
                        reinterpret_cast<std::uint8_t const*>(frame.data()), frame.size())))
                        Log("Native relay packet delivery failed");
                }
                frame.clear();
            }
        }
        if (!closed_) connected_ = false;
        changed_.notify_all();
    }

    void CloudRelayTransport::HandleText(std::wstring_view text)
    {
        try
        {
            const auto message = winrt::Windows::Data::Json::JsonObject::Parse(winrt::hstring(text));
            if (message.GetNamedString(L"type", L"") != L"relay_peer_ready") return;
            if (route_ && message.GetNamedString(L"routeId", L"") != route_->RouteId) return;
            if (!engine_.EnableTransportRelay(transport_, std::span<std::uint8_t const, 16>(sessionToken_),
                localRole_, endpointLabel_))
            {
                Log("Could not bind the native transport to its cloud relay");
                connected_ = false;
                changed_.notify_all();
                return;
            }
            peerReady_ = true;
            RelayConnectionInfo info;
            info.NodeLabel = route_ && route_->Node ? route_->Node->Label : std::wstring{};
            info.Location = route_ && route_->Node ? route_->Node->Location : std::wstring{};
            info.Isp = route_ && route_->Node ? route_->Node->Isp : std::wstring{};
            { std::scoped_lock lock(mutex_); connectionInfo_ = std::move(info); }
            changed_.notify_all();
        }
        catch (...) { }
    }

    bool CloudRelayTransport::ReceiveText(std::wstring& text, std::chrono::steady_clock::time_point deadline,
        std::stop_token cancellation)
    {
        const auto result = ReadWebSocketText(static_cast<HINTERNET>(webSocket_), deadline, cancellation);
        if (result.empty()) return false;
        text = result;
        return true;
    }

    void CloudRelayTransport::Log(std::string message) noexcept
    {
        try { logging_.Warn(message); } catch (...) { }
    }

    std::optional<RelayConnectionInfo> CloudRelayTransport::ConnectionInfo() const
    {
        std::scoped_lock lock(mutex_);
        return connectionInfo_;
    }

    std::wstring CloudRelayTransport::EndpointLabel() const { return endpointLabel_; }

    void CloudRelayTransport::Close() noexcept
    {
        if (closed_.exchange(true)) return;
        connected_ = false;
        engine_.SetRelaySendHandler({});
        changed_.notify_all();
        sender_.request_stop();
        receiver_.request_stop();
        const auto socket = static_cast<HINTERNET>(webSocket_);
        if (socket)
        {
            WinHttpWebSocketClose(socket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
            WinHttpCloseHandle(socket);
            webSocket_ = nullptr;
        }
        if (sender_.joinable() && sender_.get_id() != std::this_thread::get_id()) sender_.join();
        if (receiver_.joinable() && receiver_.get_id() != std::this_thread::get_id()) receiver_.join();
        std::scoped_lock lock(mutex_);
        sendQueue_.clear();
        queuedBytes_ = 0;
        connectionInfo_.reset();
    }
}
