// WebSocketClient.cpp — minimal RFC6455 client (Linux host port of
// AppleHost.mm toolchain). See WebSocketClient.h for scope.

#include "WebSocketClient.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/md.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace osmium {
namespace linux_host {

namespace {

constexpr char kWsGuid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

void LogWarn(const char* fmt, ...) {
    std::fprintf(stderr, "[osmium-ws] ");
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

std::string Base64Encode(const uint8_t* data, size_t len) {
    size_t outLen = 0;
    mbedtls_base64_encode(nullptr, 0, &outLen, data, len);
    std::string out(outLen, '\0');
    if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(&out[0]), out.size(), &outLen,
                              data, len) != 0) {
        return {};
    }
    out.resize(outLen);
    while (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::string Sha1Base64(const std::string& input) {
    unsigned char digest[20]{};
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA1);
    if (!info || mbedtls_md(info, reinterpret_cast<const unsigned char*>(input.data()),
                            input.size(), digest) != 0) {
        return {};
    }
    return Base64Encode(digest, sizeof(digest));
}

struct Url {
    bool tls = false;
    std::string host;
    uint16_t port = 0;
    std::string target;  // path + query
};

bool ParseUrl(const std::string& url, Url& out) {
    std::string rest;
    if (url.rfind("wss://", 0) == 0) {
        out.tls = true;
        out.port = 443;
        rest = url.substr(6);
    } else if (url.rfind("ws://", 0) == 0) {
        out.tls = false;
        out.port = 80;
        rest = url.substr(5);
    } else {
        return false;
    }
    size_t slash = rest.find('/');
    std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    out.target = slash == std::string::npos ? "/" : rest.substr(slash);
    // Strip credentials if any; keep host:port (IPv6 in brackets allowed).
    const size_t at = authority.rfind('@');
    if (at != std::string::npos) authority = authority.substr(at + 1);
    if (!authority.empty() && authority.front() == '[') {
        const size_t close = authority.find(']');
        if (close == std::string::npos) return false;
        out.host = authority.substr(1, close - 1);
        if (close + 1 < authority.size() && authority[close + 1] == ':') {
            out.port = static_cast<uint16_t>(std::atoi(authority.c_str() + close + 2));
        }
    } else {
        const size_t colon = authority.rfind(':');
        if (colon != std::string::npos && authority.find(':') == colon) {
            out.host = authority.substr(0, colon);
            out.port = static_cast<uint16_t>(std::atoi(authority.c_str() + colon + 1));
        } else {
            out.host = authority;
        }
    }
    return !out.host.empty() && out.port != 0;
}

std::string ToLower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

uint64_t NowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

}  // namespace

struct WebSocketClient::Impl {
    int fd = -1;
    bool tls = false;
    bool open = false;
    bool closeSent = false;
    std::string lastError;

    mbedtls_net_context netCtx;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctrDrbg;
    mbedtls_x509_crt caCrt;
    bool tlsReady = false;

    std::vector<uint8_t> rxBuffer;  // raw unread bytes
    std::vector<uint8_t> fragBuffer;
    uint8_t fragOpcode = 0;

    void SetError(const std::string& e) {
        if (lastError.empty()) lastError = e;
    }

    bool WaitFd(short events, int timeoutMs) {
        if (fd < 0) return false;
        pollfd pfd{fd, events, 0};
        const int rc = ::poll(&pfd, 1, timeoutMs);
        return rc > 0 && (pfd.revents & events) != 0;
    }

    bool TcpConnect(const Url& url, int timeoutMs) {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* res = nullptr;
        const std::string port = std::to_string(url.port);
        if (::getaddrinfo(url.host.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
            SetError("dns lookup failed: " + url.host);
            return false;
        }
        for (addrinfo* ai = res; ai; ai = ai->ai_next) {
            const int s = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
            if (s < 0) continue;
            ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK);
            const int rc = ::connect(s, ai->ai_addr, ai->ai_addrlen);
            if (rc != 0 && errno != EINPROGRESS) {
                ::close(s);
                continue;
            }
            if (rc != 0 && !WaitFdOn(s, POLLOUT, timeoutMs)) {
                ::close(s);
                continue;
            }
            if (rc != 0) {
                int err = 0;
                socklen_t len = sizeof(err);
                ::getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len);
                if (err != 0) {
                    ::close(s);
                    continue;
                }
            }
            ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) & ~O_NONBLOCK);
            int one = 1;
            ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
            fd = s;
            break;
        }
        ::freeaddrinfo(res);
        if (fd < 0) {
            SetError("tcp connect failed: " + url.host);
            return false;
        }
        return true;
    }

    static bool WaitFdOn(int sock, short events, int timeoutMs) {
        pollfd pfd{sock, events, 0};
        return ::poll(&pfd, 1, timeoutMs) > 0 && (pfd.revents & events) != 0;
    }

    bool TlsHandshake(const Url& url, int timeoutMs) {
        (void)timeoutMs;
        mbedtls_net_init(&netCtx);
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&conf);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&ctrDrbg);
        mbedtls_x509_crt_init(&caCrt);
        if (mbedtls_ctr_drbg_seed(&ctrDrbg, mbedtls_entropy_func, &entropy, nullptr, 0) != 0) {
            SetError("mbedtls ctr_drbg seed failed");
            return false;
        }
        netCtx.fd = fd;
        if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
            SetError("mbedtls config defaults failed");
            return false;
        }
        // Verify against the system CA bundle when present; otherwise fall
        // back to no verification with a warning (daemon MVP).
        const char* bundle = "/etc/ssl/certs/ca-certificates.crt";
        int verify = MBEDTLS_SSL_VERIFY_NONE;
        if (::access(bundle, R_OK) == 0 &&
            mbedtls_x509_crt_parse_file(&caCrt, bundle) == 0) {
            mbedtls_ssl_conf_ca_chain(&conf, &caCrt, nullptr);
            verify = MBEDTLS_SSL_VERIFY_REQUIRED;
        } else {
            LogWarn("no system CA bundle; TLS peer verification disabled");
        }
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctrDrbg);
        mbedtls_ssl_conf_authmode(&conf, verify);
        if (mbedtls_ssl_setup(&ssl, &conf) != 0) {
            SetError("mbedtls ssl setup failed");
            return false;
        }
        mbedtls_ssl_set_hostname(&ssl, url.host.c_str());
        mbedtls_ssl_set_bio(&ssl, &netCtx, mbedtls_net_send, mbedtls_net_recv, nullptr);
        int rc = 0;
        while ((rc = mbedtls_ssl_handshake(&ssl)) != 0) {
            if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
                char buf[128]{};
                mbedtls_strerror(rc, buf, sizeof(buf));
                SetError(std::string("tls handshake failed: ") + buf);
                return false;
            }
        }
        tls = true;
        tlsReady = true;
        return true;
    }

    bool RawWrite(const uint8_t* data, size_t len) {
        size_t written = 0;
        while (written < len) {
            int rc = 0;
            if (tlsReady) {
                rc = mbedtls_ssl_write(&ssl, data + written, len - written);
                if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            } else {
                rc = static_cast<int>(::send(fd, data + written, len - written, MSG_NOSIGNAL));
                if (rc < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            }
            if (rc <= 0) {
                SetError("socket write failed");
                return false;
            }
            written += static_cast<size_t>(rc);
        }
        return true;
    }

    // Returns bytes read, 0 on timeout, -1 on closed/error.
    int RawRead(uint8_t* out, size_t cap, int timeoutMs) {
        if (!WaitFd(POLLIN, timeoutMs)) return 0;
        int rc = 0;
        if (tlsReady) {
            rc = mbedtls_ssl_read(&ssl, out, cap);
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
        } else {
            rc = static_cast<int>(::recv(fd, out, cap, 0));
            if (rc < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
        }
        return rc;
    }

    bool ReadExact(std::vector<uint8_t>& acc, size_t need, int timeoutMs) {
        const uint64_t deadline = NowMs() + static_cast<uint64_t>(std::max(timeoutMs, 0));
        while (acc.size() < need) {
            const int64_t left = static_cast<int64_t>(deadline) - static_cast<int64_t>(NowMs());
            if (left <= 0) return false;
            uint8_t buf[16384];
            const int n = RawRead(buf, sizeof(buf), static_cast<int>(left));
            if (n < 0) return false;
            if (n == 0) continue;
            acc.insert(acc.end(), buf, buf + n);
        }
        return true;
    }

    bool SendFrame(uint8_t opcode, const uint8_t* payload, size_t len) {
        std::vector<uint8_t> frame;
        frame.reserve(len + 14);
        frame.push_back(static_cast<uint8_t>(0x80 | (opcode & 0x0F)));  // FIN + opcode
        const uint8_t maskBit = 0x80;
        if (len < 126) {
            frame.push_back(static_cast<uint8_t>(maskBit | len));
        } else if (len <= 0xFFFF) {
            frame.push_back(maskBit | 126);
            frame.push_back(static_cast<uint8_t>(len >> 8));
            frame.push_back(static_cast<uint8_t>(len & 0xFF));
        } else {
            frame.push_back(maskBit | 127);
            for (int i = 7; i >= 0; --i) {
                frame.push_back(static_cast<uint8_t>((static_cast<uint64_t>(len) >> (i * 8)) & 0xFF));
            }
        }
        uint8_t mask[4]{};
        std::random_device rd;
        for (uint8_t& b : mask) b = static_cast<uint8_t>(rd());
        frame.insert(frame.end(), mask, mask + 4);
        for (size_t i = 0; i < len; ++i) {
            frame.push_back(static_cast<uint8_t>(payload[i] ^ mask[i % 4]));
        }
        return RawWrite(frame.data(), frame.size());
    }

    bool SendClose() {
        if (closeSent || fd < 0) return true;
        closeSent = true;
        const uint8_t code[2] = {0x03, 0xE8};  // 1000 normal closure
        return SendFrame(0x08, code, 2);
    }

    void Shutdown() {
        open = false;
        if (fd >= 0 && tlsReady) {
            mbedtls_ssl_close_notify(&ssl);
        }
        SendClose();
        if (tlsReady) {
            mbedtls_net_free(&netCtx);  // also closes fd
            mbedtls_ssl_free(&ssl);
            mbedtls_ssl_config_free(&conf);
            mbedtls_ctr_drbg_free(&ctrDrbg);
            mbedtls_entropy_free(&entropy);
            mbedtls_x509_crt_free(&caCrt);
            tlsReady = false;
            fd = -1;
        }
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
};

WebSocketClient::WebSocketClient() : impl_(new Impl()) {}

WebSocketClient::~WebSocketClient() {
    Close();
    delete impl_;
    impl_ = nullptr;
}

bool WebSocketClient::Connect(const std::string& url, int timeoutMs) {
    Close();
    impl_->lastError.clear();
    Url parsed;
    if (!ParseUrl(url, parsed)) {
        impl_->SetError("bad websocket url: " + url);
        return false;
    }
    if (!impl_->TcpConnect(parsed, timeoutMs)) return false;
    if (parsed.tls && !impl_->TlsHandshake(parsed, timeoutMs)) {
        impl_->Shutdown();
        return false;
    }

    uint8_t keyRaw[16]{};
    std::random_device rd;
    for (uint8_t& b : keyRaw) b = static_cast<uint8_t>(rd());
    const std::string key = Base64Encode(keyRaw, sizeof(keyRaw));
    const std::string hostHeader = parsed.host + ":" + std::to_string(parsed.port);
    const std::string request =
        "GET " + parsed.target + " HTTP/1.1\r\n"
        "Host: " + hostHeader + "\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: " + key + "\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "User-Agent: osmium-linux-daemon\r\n"
        "\r\n";
    if (!impl_->RawWrite(reinterpret_cast<const uint8_t*>(request.data()), request.size())) {
        impl_->Shutdown();
        return false;
    }

    std::string response;
    const uint64_t deadline = NowMs() + static_cast<uint64_t>(std::max(timeoutMs, 0));
    while (response.find("\r\n\r\n") == std::string::npos) {
        if (static_cast<int64_t>(deadline) - static_cast<int64_t>(NowMs()) <= 0) {
            impl_->SetError("handshake response timeout");
            impl_->Shutdown();
            return false;
        }
        uint8_t buf[4096];
        const int n = impl_->RawRead(buf, sizeof(buf), 250);
        if (n < 0) {
            impl_->SetError("handshake read failed");
            impl_->Shutdown();
            return false;
        }
        if (n > 0) response.append(reinterpret_cast<char*>(buf), static_cast<size_t>(n));
        if (response.size() > 65536) {
            impl_->SetError("handshake response too large");
            impl_->Shutdown();
            return false;
        }
    }
    if (response.rfind("HTTP/1.1 101", 0) != 0 && response.rfind("HTTP/1.0 101", 0) != 0) {
        impl_->SetError("unexpected handshake status: " + response.substr(0, 32));
        impl_->Shutdown();
        return false;
    }
    std::string accept;
    size_t pos = 0;
    while (pos < response.size()) {
        size_t eol = response.find("\r\n", pos);
        if (eol == std::string::npos) break;
        std::string line = response.substr(pos, eol - pos);
        pos = eol + 2;
        const size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = ToLower(line.substr(0, colon));
        size_t vstart = colon + 1;
        while (vstart < line.size() && line[vstart] == ' ') ++vstart;
        if (name == "sec-websocket-accept") accept = line.substr(vstart);
    }
    const std::string expected = Sha1Base64(key + kWsGuid);
    if (accept != expected) {
        impl_->SetError("bad Sec-WebSocket-Accept");
        impl_->Shutdown();
        return false;
    }
    impl_->open = true;
    return true;
}

bool WebSocketClient::IsOpen() const { return impl_->open; }

const std::string& WebSocketClient::lastError() const { return impl_->lastError; }

bool WebSocketClient::SendText(const std::string& text) {
    if (!impl_->open) return false;
    return impl_->SendFrame(0x1, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

bool WebSocketClient::SendBinary(const uint8_t* data, size_t len) {
    if (!impl_->open) return false;
    return impl_->SendFrame(0x2, data, len);
}

WebSocketClient::MsgType WebSocketClient::Poll(int timeoutMs, std::vector<uint8_t>& outPayload) {
    outPayload.clear();
    if (!impl_->open) return MsgType::Closed;
    const uint64_t deadline = NowMs() + static_cast<uint64_t>(std::max(timeoutMs, 0));
    for (;;) {
        const int64_t left = static_cast<int64_t>(deadline) - static_cast<int64_t>(NowMs());
        // Parse a complete frame from the buffered bytes first.
        std::vector<uint8_t>& acc = impl_->rxBuffer;
        if (acc.size() >= 2) {
            const bool fin = (acc[0] & 0x80) != 0;
            const uint8_t opcode = acc[0] & 0x0F;
            const bool masked = (acc[1] & 0x80) != 0;
            uint64_t payloadLen = acc[1] & 0x7F;
            size_t headerLen = 2;
            if (payloadLen == 126) {
                if (acc.size() < 4) goto readMore;
                payloadLen = (static_cast<uint64_t>(acc[2]) << 8) | acc[3];
                headerLen = 4;
            } else if (payloadLen == 127) {
                if (acc.size() < 10) goto readMore;
                payloadLen = 0;
                for (int i = 0; i < 8; ++i) payloadLen = (payloadLen << 8) | acc[2 + i];
                headerLen = 10;
            }
            if (payloadLen > 64 * 1024 * 1024) {
                impl_->SetError("frame too large");
                impl_->Shutdown();
                return MsgType::Closed;
            }
            {
                const size_t maskLen = masked ? 4 : 0;
                const size_t total = headerLen + maskLen + static_cast<size_t>(payloadLen);
                if (acc.size() < total) goto readMore;
                uint8_t* payload = acc.data() + headerLen + maskLen;
                if (masked) {
                    const uint8_t* mask = acc.data() + headerLen;
                    for (size_t i = 0; i < payloadLen; ++i) payload[i] ^= mask[i % 4];
                }
                std::vector<uint8_t> data(payload, payload + payloadLen);
                acc.erase(acc.begin(), acc.begin() + static_cast<long>(total));

                switch (opcode) {
                    case 0x0:  // continuation
                    case 0x1:
                    case 0x2: {
                        const bool text = opcode == 0x1 || impl_->fragOpcode == 0x1;
                        if (opcode != 0x0) {
                            impl_->fragOpcode = opcode;
                            impl_->fragBuffer.clear();
                        }
                        impl_->fragBuffer.insert(impl_->fragBuffer.end(), data.begin(), data.end());
                        if (fin) {
                            outPayload.swap(impl_->fragBuffer);
                            impl_->fragBuffer.clear();
                            impl_->fragOpcode = 0;
                            return text ? MsgType::Text : MsgType::Binary;
                        }
                        break;
                    }
                    case 0x8:  // close
                        impl_->SendClose();
                        impl_->Shutdown();
                        return MsgType::Closed;
                    case 0x9:  // ping -> pong
                        impl_->SendFrame(0xA, data.data(), data.size());
                        break;
                    case 0xA:  // pong
                        break;
                    default:
                        impl_->SetError("unsupported frame opcode");
                        impl_->Shutdown();
                        return MsgType::Closed;
                }
                continue;  // more buffered frames may follow
            }
        }
    readMore:
        if (left < 0) return MsgType::None;
        uint8_t buf[16384];
        const int n = impl_->RawRead(buf, sizeof(buf), static_cast<int>(std::max<int64_t>(left, 1)));
        if (n < 0) {
            impl_->Shutdown();
            return MsgType::Closed;
        }
        if (n == 0) {
            if (NowMs() >= deadline) return MsgType::None;
            continue;
        }
        acc.insert(acc.end(), buf, buf + n);
    }
}

void WebSocketClient::Close() {
    if (impl_->fd < 0 && !impl_->open) return;
    impl_->Shutdown();
}

}  // namespace linux_host
}  // namespace osmium
