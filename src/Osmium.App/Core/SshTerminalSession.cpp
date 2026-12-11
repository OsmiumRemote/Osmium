module;
#include <winsock2.h>
#include <ws2tcpip.h>
#include <libssh2.h>
#include <wincrypt.h>

module Osmium.Core.SshTerminalSession;

import std;
import winrt_base;

namespace Osmium::Core
{
    namespace
    {
        void EnsureSshRuntime()
        {
            static std::once_flag once;
            static int wsaResult{};
            static int sshResult{};
            std::call_once(once, []
            {
                WSADATA data{};
                wsaResult = WSAStartup(MAKEWORD(2, 2), &data);
                if (wsaResult == 0) sshResult = libssh2_init(0);
            });
            if (wsaResult != 0) throw std::system_error(wsaResult, std::system_category(), "WSAStartup failed");
            if (sshResult != 0) throw std::runtime_error("SSH runtime initialization failed");
        }

        bool WaitForSocket(SOCKET socket, LIBSSH2_SESSION* session, std::stop_token cancellation,
            std::chrono::steady_clock::time_point deadline)
        {
            while (!cancellation.stop_requested() && std::chrono::steady_clock::now() < deadline)
            {
                const auto directions = libssh2_session_block_directions(session);
                fd_set reads, writes;
                FD_ZERO(&reads); FD_ZERO(&writes);
                if (directions & LIBSSH2_SESSION_BLOCK_INBOUND) FD_SET(socket, &reads);
                if (directions & LIBSSH2_SESSION_BLOCK_OUTBOUND) FD_SET(socket, &writes);
                if (!FD_ISSET(socket, &reads) && !FD_ISSET(socket, &writes))
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    continue;
                }
                timeval timeout{0, 100'000};
                const int result = select(0, &reads, &writes, nullptr, &timeout);
                if (result > 0) return true;
                if (result == SOCKET_ERROR) return false;
            }
            return false;
        }

        SOCKET ConnectLoopback(std::uint16_t port, std::stop_token cancellation)
        {
            SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (socket == INVALID_SOCKET) throw std::system_error(WSAGetLastError(), std::system_category(), "Socket creation failed");
            u_long nonblocking = 1;
            ioctlsocket(socket, FIONBIO, &nonblocking);
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = htons(port);
            const int result = connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address));
            if (result == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK)
            {
                const auto error = WSAGetLastError(); closesocket(socket);
                throw std::system_error(error, std::system_category(), "SSH tunnel connect failed");
            }
            fd_set writes; FD_ZERO(&writes); FD_SET(socket, &writes);
            timeval timeout{10, 0};
            if (select(0, nullptr, &writes, nullptr, &timeout) <= 0 || cancellation.stop_requested())
            {
                closesocket(socket);
                throw std::runtime_error("SSH tunnel connection timed out");
            }
            int connectError{}; int connectErrorSize = sizeof(connectError);
            if (getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&connectError), &connectErrorSize) == SOCKET_ERROR || connectError != 0)
            {
                closesocket(socket);
                throw std::system_error(connectError ? connectError : WSAGetLastError(), std::system_category(), "SSH tunnel connect failed");
            }
            nonblocking = 0;
            ioctlsocket(socket, FIONBIO, &nonblocking);
            BOOL noDelay = TRUE;
            setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char const*>(&noDelay), sizeof(noDelay));
            return socket;
        }

        std::wstring FormatHostFingerprint(LIBSSH2_SESSION* session)
        {
            const auto* hash = libssh2_hostkey_hash(session, LIBSSH2_HOSTKEY_HASH_SHA256);
            if (!hash) throw std::runtime_error("SSH server did not provide a host key");
            DWORD length{};
            if (!CryptBinaryToStringA(reinterpret_cast<BYTE const*>(hash), 32, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &length))
                throw std::runtime_error("Could not format the SSH host key");
            std::string encoded(length, '\0');
            if (!CryptBinaryToStringA(reinterpret_cast<BYTE const*>(hash), 32, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded.data(), &length))
                throw std::runtime_error("Could not format the SSH host key");
            if (length && encoded[length - 1] == '\0') encoded.resize(length - 1);
            while (!encoded.empty() && encoded.back() == '=') encoded.pop_back();
            return L"SHA256:" + std::wstring(encoded.begin(), encoded.end());
        }
    }

    struct SshTerminalSession::Impl final
    {
        mutable std::mutex Mutex;
        std::mutex QueueMutex;
        std::deque<std::vector<std::byte>> InputQueue;
        std::uint64_t QueuedBytes{};
        std::optional<std::pair<std::uint32_t, std::uint32_t>> PendingResize;
        OutputHandler Output;
        std::jthread Worker;
        std::atomic<SOCKET> Socket{INVALID_SOCKET};
        LIBSSH2_SESSION* Session{};
        LIBSSH2_CHANNEL* Channel{};
        std::atomic_bool Connected{};
        std::wstring Error;
        std::wstring Fingerprint;
    };

    SshTerminalSession::SshTerminalSession() : impl_(std::make_unique<Impl>()) { }
    SshTerminalSession::~SshTerminalSession() { Stop(); }

    bool SshTerminalSession::Connect(std::uint16_t localPort, std::wstring_view username,
        std::wstring_view password, std::wstring_view privateKeyPem, std::wstring_view privateKeyPassphrase,
        std::wstring_view trustedHostFingerprint, OutputHandler output, HostKeyApproval approveHostKey,
        std::stop_token cancellation)
    {
        Stop();
        if (!localPort || username.empty()) return false;
        { std::scoped_lock lock(impl_->Mutex); impl_->Error.clear(); impl_->Fingerprint.clear(); }
        SOCKET socket = INVALID_SOCKET;
        LIBSSH2_SESSION* session{};
        LIBSSH2_CHANNEL* channel{};
        try
        {
            EnsureSshRuntime();
            socket = ConnectLoopback(localPort, cancellation);
            session = libssh2_session_init_ex(nullptr, nullptr, nullptr, nullptr);
            if (!session) throw std::runtime_error("Could not create an SSH session");
            libssh2_session_set_blocking(session, 0);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
            int handshake{};
            do
            {
                handshake = libssh2_session_handshake(session, socket);
                if (handshake == LIBSSH2_ERROR_EAGAIN && !WaitForSocket(socket, session, cancellation, deadline))
                    throw std::runtime_error("SSH handshake timed out");
            } while (handshake == LIBSSH2_ERROR_EAGAIN);
            if (handshake != 0) throw std::runtime_error("SSH handshake failed");
            if (cancellation.stop_requested()) throw std::runtime_error("SSH connection cancelled");
            const auto fingerprint = FormatHostFingerprint(session);
            if (!trustedHostFingerprint.empty())
            {
                if (fingerprint != trustedHostFingerprint) throw std::runtime_error("SSH host key changed");
            }
            else if (!approveHostKey || !approveHostKey(fingerprint, cancellation))
                throw std::runtime_error("SSH host key was not trusted");

            const auto user = winrt::to_string(winrt::hstring(username));
            int auth{};
            if (!privateKeyPem.empty())
            {
                const auto key = winrt::to_string(winrt::hstring(privateKeyPem));
                const auto passphrase = winrt::to_string(winrt::hstring(privateKeyPassphrase));
                do
                {
                    auth = libssh2_userauth_publickey_frommemory(session, user.data(), static_cast<std::size_t>(user.size()),
                        nullptr, 0, key.data(), key.size(), passphrase.empty() ? nullptr : passphrase.c_str());
                    if (auth == LIBSSH2_ERROR_EAGAIN && !WaitForSocket(socket, session, cancellation, deadline))
                        throw std::runtime_error("SSH key authentication timed out");
                } while (auth == LIBSSH2_ERROR_EAGAIN);
            }
            else
            {
                const auto secret = winrt::to_string(winrt::hstring(password));
                do
                {
                    auth = libssh2_userauth_password_ex(session, user.data(), static_cast<unsigned int>(user.size()),
                        secret.data(), static_cast<unsigned int>(secret.size()), nullptr);
                    if (auth == LIBSSH2_ERROR_EAGAIN && !WaitForSocket(socket, session, cancellation, deadline))
                        throw std::runtime_error("SSH password authentication timed out");
                } while (auth == LIBSSH2_ERROR_EAGAIN);
            }
            if (auth != 0) throw std::runtime_error("SSH authentication failed");

            do
            {
                channel = libssh2_channel_open_session(session);
                if (!channel && libssh2_session_last_errno(session) == LIBSSH2_ERROR_EAGAIN &&
                    !WaitForSocket(socket, session, cancellation, deadline)) throw std::runtime_error("SSH channel open timed out");
            } while (!channel && libssh2_session_last_errno(session) == LIBSSH2_ERROR_EAGAIN);
            if (!channel) throw std::runtime_error("Could not open an SSH channel");
            do
            {
                constexpr char TerminalType[] = "xterm-256color";
                const int result = libssh2_channel_request_pty_ex(channel, TerminalType,
                    static_cast<unsigned int>(sizeof(TerminalType) - 1), nullptr, 0, 80, 24, 0, 0);
                if (result == LIBSSH2_ERROR_EAGAIN && !WaitForSocket(socket, session, cancellation, deadline))
                    throw std::runtime_error("SSH terminal setup timed out");
                if (result == 0) break;
                if (result != LIBSSH2_ERROR_EAGAIN) throw std::runtime_error("SSH terminal setup failed");
            } while (true);
            int shellResult{};
            do
            {
                shellResult = libssh2_channel_process_startup(channel, "shell", 5, nullptr, 0);
                if (shellResult == LIBSSH2_ERROR_EAGAIN && !WaitForSocket(socket, session, cancellation, deadline))
                    throw std::runtime_error("SSH shell startup timed out");
            } while (shellResult == LIBSSH2_ERROR_EAGAIN);
            if (shellResult != 0) throw std::runtime_error("Could not start a remote shell");

            impl_->Socket.store(socket, std::memory_order_release);
            impl_->Session = session;
            impl_->Channel = channel;
            socket = INVALID_SOCKET;
            session = nullptr;
            channel = nullptr;
            impl_->Output = std::move(output);
            impl_->Fingerprint = fingerprint;
            impl_->Connected = true;
            impl_->Worker = std::jthread([this](std::stop_token stop) { Run(stop); });
            return true;
        }
        catch (std::exception const& error)
        {
            if (channel) { libssh2_channel_close(channel); libssh2_channel_free(channel); }
            if (session) { libssh2_session_disconnect(session, "failed"); libssh2_session_free(session); }
            if (socket != INVALID_SOCKET) closesocket(socket);
            std::scoped_lock lock(impl_->Mutex);
            impl_->Error = winrt::to_hstring(error.what()).c_str();
            return false;
        }
    }

    bool SshTerminalSession::Write(std::span<std::byte const> bytes)
    {
        if (!impl_->Connected || bytes.empty() || bytes.size() > 128 * 1024) return false;
        std::scoped_lock lock(impl_->QueueMutex);
        if (impl_->QueuedBytes + bytes.size() > 512 * 1024) return false;
        impl_->InputQueue.emplace_back(bytes.begin(), bytes.end());
        impl_->QueuedBytes += bytes.size();
        return true;
    }

    void SshTerminalSession::Resize(std::uint32_t columns, std::uint32_t rows)
    {
        if (!impl_->Connected) return;
        std::scoped_lock lock(impl_->QueueMutex);
        impl_->PendingResize = {std::clamp(columns, 2u, 1000u), std::clamp(rows, 2u, 600u)};
    }

    void SshTerminalSession::Run(std::stop_token stop)
    {
        auto* channel = impl_->Channel;
        auto* session = impl_->Session;
        const auto socket = impl_->Socket.load(std::memory_order_acquire);
        std::array<std::byte, 8192> buffer{};
        while (!stop.stop_requested() && socket != INVALID_SOCKET && channel)
        {
            std::optional<std::pair<std::uint32_t, std::uint32_t>> resize;
            std::vector<std::byte> input;
            {
                std::scoped_lock lock(impl_->QueueMutex);
                resize = std::exchange(impl_->PendingResize, std::nullopt);
                if (!impl_->InputQueue.empty())
                {
                    input = std::move(impl_->InputQueue.front());
                    impl_->QueuedBytes -= input.size();
                    impl_->InputQueue.pop_front();
                }
            }
            if (resize)
            {
                int result;
                do
                {
                    result = libssh2_channel_request_pty_size_ex(channel, static_cast<int>(resize->first),
                        static_cast<int>(resize->second), 0, 0);
                    if (result == LIBSSH2_ERROR_EAGAIN) WaitForSocket(socket, session, stop,
                        std::chrono::steady_clock::now() + std::chrono::milliseconds(250));
                } while (result == LIBSSH2_ERROR_EAGAIN && !stop.stop_requested());
            }
            if (!input.empty())
            {
                std::size_t offset{};
                while (offset < input.size() && !stop.stop_requested())
                {
                    const auto count = libssh2_channel_write_ex(channel, 0,
                        reinterpret_cast<char const*>(input.data() + offset), input.size() - offset);
                    if (count == LIBSSH2_ERROR_EAGAIN)
                    {
                        WaitForSocket(socket, session, stop, std::chrono::steady_clock::now() + std::chrono::milliseconds(250));
                        continue;
                    }
                    if (count <= 0) { Stop(); return; }
                    offset += static_cast<std::size_t>(count);
                }
            }
            const auto received = libssh2_channel_read_ex(channel, 0, reinterpret_cast<char*>(buffer.data()), buffer.size());
            if (received > 0)
            {
                try
                {
                    if (impl_->Output) impl_->Output(std::span<std::byte const>(buffer.data(), static_cast<std::size_t>(received)));
                }
                catch (...) { }
                continue;
            }
            if (received == 0 && libssh2_channel_eof(channel)) break;
            if (received == LIBSSH2_ERROR_EAGAIN)
            {
                WaitForSocket(socket, session, stop, std::chrono::steady_clock::now() + std::chrono::milliseconds(100));
                continue;
            }
            if (received < 0) break;
        }
        impl_->Connected = false;
    }

    void SshTerminalSession::Stop() noexcept
    {
        if (!impl_) return;
        impl_->Connected = false;
        impl_->Worker.request_stop();
        const auto socket = impl_->Socket.load(std::memory_order_acquire);
        if (socket != INVALID_SOCKET) shutdown(socket, SD_BOTH);
        if (impl_->Worker.joinable() && impl_->Worker.get_id() != std::this_thread::get_id()) impl_->Worker.join();
        if (impl_->Channel) { libssh2_channel_send_eof(impl_->Channel); libssh2_channel_close(impl_->Channel); libssh2_channel_free(impl_->Channel); impl_->Channel = nullptr; }
        if (impl_->Session) { libssh2_session_disconnect(impl_->Session, "closed"); libssh2_session_free(impl_->Session); impl_->Session = nullptr; }
        const auto finalSocket = impl_->Socket.exchange(INVALID_SOCKET, std::memory_order_acq_rel);
        if (finalSocket != INVALID_SOCKET) closesocket(finalSocket);
    }

    bool SshTerminalSession::IsConnected() const noexcept { return impl_->Connected.load(std::memory_order_acquire); }
    std::wstring SshTerminalSession::LastError() const { std::scoped_lock lock(impl_->Mutex); return impl_->Error; }
    std::wstring SshTerminalSession::HostFingerprint() const { std::scoped_lock lock(impl_->Mutex); return impl_->Fingerprint; }
}
