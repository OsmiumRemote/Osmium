// LinuxDaemon.cpp — Linux host port of AppleHost.mm: the daemon shell that
// registers this machine on the Osmium signaling server, answers client
// connect requests (ECDH P-256 + authTag challenge), establishes the media
// transport and hands it to the OsmiumLinux_* host engine
// (linux/engine/LinuxHost.cpp = the AppleHost.mm session loop: capture,
// encode, VideoChunk send, input injection).
//
// Session orchestration mirrors mac/lib/services/session/
// host_session_controller.dart::_connect; signaling message shapes mirror
// mac/lib/services/signaling/signaling_client.dart (see SignalingClient.h).
// Session material derivation is mobile/.../MobileCrypto.h::
// DeriveSessionMaterial (vector baseline: mac/macos/engine/tests/
// HostProtocolTest.cpp).
//
// CLI:
//   osmium-linux-daemon --signaling <url> --name <display name>
//        [--device-id <id>] [--code <access code>] [--fixed-code <code>]
//        [--stun <host:port>] [--view-only] [--relay-only]
//        [--log-level debug|info|warn|error]
//
// Without --code a temporary 6-character access code is generated and printed;
// the remote user types it into the client. Ctrl-C / SIGTERM shuts down
// cleanly: active host is stopped (uinput keys released, capture stopped) and
// session_end is signaled.

#include "LinuxClipboard.h"
#include "LinuxHost.h"
#include "MobileCrypto.h"
#include "MobileTransport.h"
#include "OsmiumProtocol.h"
#include "SignalingClient.h"

#include <fstream>
#include <sys/stat.h>
#include "WebSocketClient.h"

#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace proto = osmium::proto;
using namespace osmium::mobile;
using namespace osmium::linux_host;

namespace {

std::atomic<bool> g_stop{false};

void OnSignal(int) { g_stop.store(true); }

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };
std::atomic<int> g_logLevel{static_cast<int>(LogLevel::Info)};

void Log(LogLevel level, const char* fmt, ...) {
    if (static_cast<int>(level) < g_logLevel.load()) return;
    static const char* kTag[] = {"debug", "info ", "warn ", "error"};
    std::fprintf(stderr, "[osmium-linux-daemon][%s] ", kTag[static_cast<int>(level)]);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

uint64_t NowMs() { return MobileTransport::NowMillis(); }

void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

void SecureZero(void* p, size_t n) {
    volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
    while (n--) *v++ = 0;
}

std::string RandomCode() {
    // 6 chars, uppercase alnum (same shape as the desktop hosts' codes).
    static const char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    std::string out;
    for (int i = 0; i < 6; ++i) {
        const uint8_t byte = static_cast<uint8_t>(std::rand());
        out += kAlphabet[byte % (sizeof(kAlphabet) - 1)];
    }
    return out;
}

// sessionId is a 32-hex string; the sessionToken16 is its raw bytes
// (host_session_controller.dart::_connect).
bool SessionTokenFromId(const std::string& sessionId, uint8_t out16[16]) {
    if (sessionId.size() != 32) return false;
    for (size_t i = 0; i < 16; ++i) {
        unsigned value = 0;
        for (int k = 0; k < 2; ++k) {
            const char c = sessionId[i * 2 + k];
            unsigned digit = 0;
            if (c >= '0' && c <= '9') digit = static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') digit = static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') digit = static_cast<unsigned>(c - 'A' + 10);
            else return false;
            value = (value << 4) | digit;
        }
        out16[i] = static_cast<uint8_t>(value);
    }
    return true;
}

std::string UrlEncode(const std::string& s) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 0x0F];
        }
    }
    return out;
}

// buildRelayUri() from services/session/relay_packets.dart:
// <scheme://host[:port]><relayPath>?sessionId=..&role=host&token=..&flow=1
std::string BuildRelayUri(const std::string& serverUrl, const std::string& relayPath,
                          const std::string& sessionId, const std::string& relayToken) {
    std::string base = serverUrl;
    std::string scheme;
    for (const char* prefix : {"wss://", "ws://", "https://", "http://"}) {
        if (base.rfind(prefix, 0) == 0) {
            scheme = std::string(prefix).substr(0, base.find("://"));
            if (scheme == "http") scheme = "ws";
            if (scheme == "https") scheme = "wss";
            base = base.substr(std::strlen(prefix));
            break;
        }
    }
    if (scheme.empty()) {
        scheme = "wss";
    }
    const size_t slash = base.find('/');
    std::string authority = slash == std::string::npos ? base : base.substr(0, slash);
    std::string path = relayPath.empty() ? "/relay" : relayPath;
    if (path.find("://") != std::string::npos) {
        // relayPath is a full URL; keep its scheme/authority and only fix the
        // query (per buildRelayUri).  Detect the full URL BEFORE any "/" prefixing,
        // otherwise prepending "/" masks the scheme and the authority is lost.
        const size_t q = path.find('?');
        if (q != std::string::npos) path = path.substr(0, q);
        for (const char* prefix : {"wss://", "ws://", "https://", "http://"}) {
            if (path.rfind(prefix, 0) == 0) {
                const std::string p = prefix;
                scheme = (p == "ws://" || p == "http://") ? "ws" : "wss";
                std::string rest = path.substr(p.size());
                const size_t s2 = rest.find('/');
                authority = s2 == std::string::npos ? rest : rest.substr(0, s2);
                path = s2 == std::string::npos ? "/relay" : rest.substr(s2);
                break;
            }
        }
    } else if (path[0] != '/') {
        path = "/" + path;
    }
    return scheme + "://" + authority + path + "?sessionId=" + UrlEncode(sessionId) +
        "&role=host&token=" + UrlEncode(relayToken) + "&flow=1";
}

// ---------------------------------------------------------------------------
// Relay pump: the relay media channel is a WebSocket carrying 2-byte-LE
// length-prefixed transport batches both ways (_HostRelay in
// host_session_controller.dart + relay_packets.dart::pollRelayBatch).
// ---------------------------------------------------------------------------

class RelayPump {
   public:
    ~RelayPump() { Stop(); }

    bool Start(const std::string& serverUrl, const std::string& relayPath,
               const std::string& sessionId, const std::string& relayToken,
               MobileTransport* transport, const uint8_t sessionToken16[16]) {
        Stop();
        transport_ = transport;
        std::memcpy(token16_, sessionToken16, sizeof(token16_));
        uri_ = BuildRelayUri(serverUrl, relayPath, sessionId, relayToken);
        running_.store(true);
        thread_ = std::thread([this] { Run(); });
        // Wait for relay_peer_ready (12s budget per _HostRelay.open).
        const uint64_t deadline = NowMs() + 12000;
        while (NowMs() < deadline && running_.load() && !ready_.load()) {
            SleepMs(20);
        }
        return ready_.load() && running_.load();
    }

    void Stop() {
        running_.store(false);
        if (thread_.joinable()) thread_.join();
        ws_.Close();
        ready_.store(false);
    }

    bool connected() const { return running_.load() && ready_.load(); }

   private:
    void Run() {
        if (!ws_.Connect(uri_, 8000)) {
            Log(LogLevel::Warn, "relay connect failed: %s", ws_.lastError().c_str());
            running_.store(false);
            return;
        }
        Log(LogLevel::Info, "relay socket open: %s", uri_.c_str());
        bool bound = false;
        bool flow = false;
        uint64_t sent = 0, acked = 0, received = 0;
        std::vector<uint8_t> payload;
        while (running_.load() && ws_.IsOpen() && !g_stop.load()) {
            const auto msg = ws_.Poll(5, payload);
            if (msg == WebSocketClient::MsgType::Closed) break;
            if (msg == WebSocketClient::MsgType::Text) {
                const std::string text(payload.begin(), payload.end());
                if (text.find("\"relay_peer_ready\"") != std::string::npos) {
                    if (text.find("\"flowControl\":true") != std::string::npos ||
                        text.find("\"flowControl\": true") != std::string::npos) {
                        flow = true;
                    }
                    if (!bound) {
                        bound = transport_->EnableRelay(token16_, "osmium-linux-daemon");
                        if (!bound) Log(LogLevel::Warn, "EnableRelay failed");
                    }
                    ready_.store(true);
                } else if (text.find("\"relay_ack\"") != std::string::npos) {
                    const size_t pos = text.find("\"bytes\":");
                    if (pos != std::string::npos) {
                        const uint64_t value = std::strtoull(text.c_str() + pos + 8, nullptr, 10);
                        if (value > acked && value <= sent) acked = value;
                    }
                }
            } else if (msg == WebSocketClient::MsgType::Binary && !payload.empty()) {
                if (!bound) {
                    bound = transport_->EnableRelay(token16_, "osmium-linux-daemon");
                    ready_.store(true);
                }
                transport_->PushRelayBatch(payload.data(), payload.size());
                received += payload.size();
                if (flow) {
                    ws_.SendText("{\"type\":\"relay_ack\",\"bytes\":" + std::to_string(received) +
                                 "}");
                }
            }
            if (bound && (!flow || sent - acked < 768 * 1024)) {
                // pollRelayBatch(): up to 48 packets / 32 KB per websocket
                // binary frame, each prefixed with a 2-byte LE length.
                std::vector<uint8_t> batch;
                int count = 0;
                while (count < 48 && batch.size() < 32 * 1024) {
                    uint8_t buf[65536];
                    int32_t droppable = 0;
                    const int32_t len = transport_->PollRelayOutgoing(
                        buf, static_cast<int32_t>(sizeof(buf)), &droppable);
                    if (len <= 0) break;
                    batch.push_back(static_cast<uint8_t>(len & 0xFF));
                    batch.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
                    batch.insert(batch.end(), buf, buf + len);
                    ++count;
                }
                if (!batch.empty()) {
                    if (ws_.SendBinary(batch.data(), batch.size())) sent += batch.size();
                }
            }
        }
        Log(LogLevel::Info, "relay socket closed (sent=%llu received=%llu)",
            static_cast<unsigned long long>(sent), static_cast<unsigned long long>(received));
        ready_.store(false);
        running_.store(false);
    }

    MobileTransport* transport_ = nullptr;
    uint8_t token16_[16]{};
    std::string uri_;
    WebSocketClient ws_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> ready_{false};
};

// ---------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------

struct Options {
    SignalingClient::Config signaling;
    std::string accessCode;
    std::string fixedCode;
    std::string stunHost;
    int stunPort = 0;
    bool viewOnly = false;
    bool relayOnly = false;

    // ---- video/session settings (parity with Windows RemoteSessionProfile) ----
    // 0 = engine default. See AppleHost / Windows OsmiumSettings for semantics.
    int displayIndex = 0;   // HostDisplayIndex
    int maxWidth = 0;       // HostMaxWidth
    int maxHeight = 0;      // HostMaxHeight
    int maxFps = 0;         // Fps
    int maxBitrateKbps = 0; // BitrateKbps (kbps)
    int codec = 0;          // VideoCodecPreference (0=default, 1=H264, 2=HEVC, 3=AV1)
    int encoder = 0;        // HardwarePreference (0=auto, 1=hardware, 2=software)
    int udpVideoMtu = 0;    // udpVideoMtu (0=default)

    // ---- toggles (parity with Windows OsmiumSettings) ----
    bool audioMuted = false;   // --no-audio  (mute audio capture)
    bool hideCursor = false;   // --no-cursor (hide the remote cursor)
    bool clipboardDisabled = false;  // --no-clipboard (SharedClipboard parity)

    // ---- gamepad mapping (Windows gamepad quick settings) ----
    bool gamepadSwapFaces = false;      // --gamepad-swap-faces
    bool gamepadSwapTriggers = false;   // --gamepad-swap-triggers
    int gamepadDeadzonePercent = 0;     // --gamepad-deadzone 0..40

    // ---- access approval (Windows RequireApprovalDialog parity) ----
    bool requireApproval = false;   // --require-approval
    int approvalTimeoutSec = 60;    // --approval-timeout

    // ---- client-mic playback (Windows VirtualMic) ----
    bool micPlayback = false;       // --mic-playback
    bool privacyScreen = false;     // --privacy-screen (allow remote cover)

    // ---- file transfer (Windows HostAllowFileTransfer) ----
    bool fileTransfer = false;      // --file-transfer
    std::string sendFile;           // --send-file <path> (sent once per session)
    size_t maxFileMb = 512;         // --max-file-mb

    // ---- HDR / YUV 4:4:4 (Windows Set_Hdr / Set_Yuv444) ----
    bool hdr = false;               // --hdr
    bool yuv444 = false;            // --yuv444

    // ---- NAT punching (Windows ConservativeNatPunch) ----
    bool conservativeNat = false;   // --conservative-nat
    bool bypassLocalProxy = false;  // --bypass-local-proxy

    // ---- audio channel config (Windows AudioChannelConfig) ----
    int audioChannels = 2;          // --audio-channels 1|2
};

void PrintUsage() {
    std::fprintf(stderr,
        "osmium-linux-daemon — Osmium Linux host (the controlled side)\n"
        "usage: osmium-linux-daemon [options]\n"
        "  --signaling <url>   signaling server (default wss://api.osmiumremote.org)\n"
        "  --name <name>       device display name (default \"Osmium Linux Host\")\n"
        "  --device-id <id>    6-12 char device id (default: generated)\n"
        "  --code <code>       temporary access code (default: generated, printed)\n"
        "  --fixed-code <code> optional fixed access code, accepted alongside --code\n"
        "  --stun <host:port>  STUN override (default: server-advertised)\n"
        "  --view-only         reject input injection for this host\n"
        "  --relay-only        skip direct P2P, always bridge through the relay\n"
        "  --display <n>       capture display index (default 0)\n"
        "  --max-width <px>    cap the encoded width  (default: engine/native)\n"
        "  --max-height <px>   cap the encoded height (default: engine/native)\n"
        "  --max-fps <n>       cap the capture/encode frame rate (default: engine)\n"
        "  --max-bitrate <kbps> cap the video bitrate in kbps (default: engine)\n"
        "  --codec <h264|hevc|av1> preferred video codec (default: engine)\n"
        "  --encoder <auto|hardware|software> encoder preference (default: auto)\n"
        "  --udp-mtu <bytes>   UDP video MTU (default: engine)\n"
        "  --no-audio          mute audio capture (default: audio on)\n"
        "  --no-cursor         hide the remote cursor (default: shown)\n"
        "  --no-clipboard      disable clipboard sync (default: enabled)\n"
        "  --gamepad-swap-faces    swap A/B and X/Y on the virtual pad\n"
        "  --gamepad-swap-triggers swap the left/right analog triggers\n"
        "  --gamepad-deadzone <pct> stick deadzone 0..40 (default 0)\n"
        "  --mic-playback      render the peer's microphone on the local sink\n"
        "  --privacy-screen    allow the peer to show a privacy cover\n"
        "  --file-transfer     allow receiving files from the peer   (default: off)\n"
        "  --send-file <path>  send this file once per session       (implies --file-transfer)\n"
        "  --max-file-mb <n>   file transfer size cap 1..4096        (default 512)\n"
        "  --hdr               capture in HDR 10-bit (HEVC Main10)\n"
        "  --yuv444            capture in YUV 4:4:4 chroma\n"
        "  --conservative-nat  lower P2P probe concurrency (flaky routers)\n"
        "  --bypass-local-proxy  ignore http(s)_proxy/ALL_PROXY for this process\n"
        "  --audio-channels <n>  1 (mono) or 2 (stereo); 5.1/7.1 unsupported\n"
        "  --require-approval  ask the host UI to approve each incoming session\n"
        "  --approval-timeout <s> approval window 5..600 (default 60)\n"
        "  --log-level <lvl>   debug|info|warn|error (default info)\n");
}

bool ParseArgs(int argc, char** argv, Options& opts) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing value for %s\n", name);
                return nullptr;
            }
            return argv[++i];
        };
        if (arg == "--signaling") {
            const char* v = next("--signaling");
            if (!v) return false;
            opts.signaling.url = v;
        } else if (arg == "--name") {
            const char* v = next("--name");
            if (!v) return false;
            opts.signaling.deviceName = v;
        } else if (arg == "--device-id") {
            const char* v = next("--device-id");
            if (!v) return false;
            opts.signaling.deviceId = v;
        } else if (arg == "--code") {
            const char* v = next("--code");
            if (!v) return false;
            opts.accessCode = v;
        } else if (arg == "--fixed-code") {
            const char* v = next("--fixed-code");
            if (!v) return false;
            opts.fixedCode = v;
        } else if (arg == "--stun") {
            const char* v = next("--stun");
            if (!v) return false;
            std::string stun = v;
            const size_t colon = stun.rfind(':');
            if (colon != std::string::npos) {
                opts.stunHost = stun.substr(0, colon);
                opts.stunPort = std::atoi(stun.c_str() + colon + 1);
            } else {
                opts.stunHost = stun;
                opts.stunPort = 3478;
            }
        } else if (arg == "--display") {
            const char* v = next("--display");
            if (!v) return false;
            opts.displayIndex = std::atoi(v);
        } else if (arg == "--max-width") {
            const char* v = next("--max-width");
            if (!v) return false;
            opts.maxWidth = std::atoi(v);
        } else if (arg == "--max-height") {
            const char* v = next("--max-height");
            if (!v) return false;
            opts.maxHeight = std::atoi(v);
        } else if (arg == "--max-fps") {
            const char* v = next("--max-fps");
            if (!v) return false;
            opts.maxFps = std::atoi(v);
        } else if (arg == "--max-bitrate") {
            const char* v = next("--max-bitrate");
            if (!v) return false;
            opts.maxBitrateKbps = std::atoi(v);
        } else if (arg == "--codec") {
            const char* v = next("--codec");
            if (!v) return false;
            // h264|hevc|av1 (or numeric 1|2|3). Unknown names are rejected, not
            // silently treated as 0/default.
            std::string c = v;
            for (auto& ch : c) ch = static_cast<char>(std::tolower(ch));
            if (c == "h264" || c == "1") opts.codec = 1;
            else if (c == "hevc" || c == "h265" || c == "2") opts.codec = 2;
            else if (c == "av1" || c == "3") opts.codec = 3;
            else { std::fprintf(stderr, "--codec must be h264|hevc|av1\n"); return false; }
        } else if (arg == "--encoder") {
            const char* v = next("--encoder");
            if (!v) return false;
            // auto|hardware|software (or numeric 0|1|2).
            std::string e = v;
            for (auto& ch : e) ch = static_cast<char>(std::tolower(ch));
            if (e == "auto" || e == "0") opts.encoder = 0;
            else if (e == "hardware" || e == "hw" || e == "1") opts.encoder = 1;
            else if (e == "software" || e == "sw" || e == "2") opts.encoder = 2;
            else { std::fprintf(stderr, "--encoder must be auto|hardware|software\n"); return false; }
        } else if (arg == "--udp-mtu") {
            const char* v = next("--udp-mtu");
            if (!v) return false;
            opts.udpVideoMtu = std::atoi(v);
        } else if (arg == "--no-audio") {
            opts.audioMuted = true;
        } else if (arg == "--no-cursor") {
            opts.hideCursor = true;
        } else if (arg == "--no-clipboard") {
            opts.clipboardDisabled = true;
        } else if (arg == "--mic-playback") {
            opts.micPlayback = true;
        } else if (arg == "--privacy-screen") {
            opts.privacyScreen = true;
        } else if (arg == "--file-transfer") {
            opts.fileTransfer = true;
        } else if (arg == "--hdr") {
            opts.hdr = true;
        } else if (arg == "--conservative-nat") {
            opts.conservativeNat = true;
        } else if (arg == "--bypass-local-proxy") {
            opts.bypassLocalProxy = true;
        } else if (arg == "--audio-channels") {
            const char* v = next("--audio-channels");
            if (!v) return false;
            const int n = std::atoi(v);
            if (n == 6 || n == 8) {
                std::fprintf(stderr,
                             "--audio-channels %d is not supported: Osmium clients decode audio "
                             "with a stereo Opus decoder, so 5.1/7.1 multistream frames would be "
                             "rejected. Use 1 (mono) or 2 (stereo).\n", n);
                return false;
            }
            if (n < 1 || n > 2) {
                std::fprintf(stderr, "--audio-channels must be 1 or 2\n");
                return false;
            }
            opts.audioChannels = n;
        } else if (arg == "--yuv444") {
            opts.yuv444 = true;
        } else if (arg == "--send-file") {
            const char* v = next("--send-file");
            if (!v) return false;
            opts.sendFile = v;
            opts.fileTransfer = true;  // sending implies the feature is on
        } else if (arg == "--max-file-mb") {
            const char* v = next("--max-file-mb");
            if (!v) return false;
            const int mb = std::atoi(v);
            if (mb < 1 || mb > 4096) {
                std::fprintf(stderr, "--max-file-mb must be 1..4096\n");
                return false;
            }
            opts.maxFileMb = static_cast<size_t>(mb);
        } else if (arg == "--require-approval") {
            opts.requireApproval = true;
        } else if (arg == "--approval-timeout") {
            const char* v = next("--approval-timeout");
            if (!v) return false;
            opts.approvalTimeoutSec = std::atoi(v);
        } else if (arg == "--gamepad-swap-faces") {
            opts.gamepadSwapFaces = true;
        } else if (arg == "--gamepad-swap-triggers") {
            opts.gamepadSwapTriggers = true;
        } else if (arg == "--gamepad-deadzone") {
            const char* v = next("--gamepad-deadzone");
            if (!v) return false;
            opts.gamepadDeadzonePercent = std::atoi(v);
        } else if (arg == "--view-only") {
            opts.viewOnly = true;
        } else if (arg == "--relay-only") {
            opts.relayOnly = true;
        } else if (arg == "--log-level") {
            const char* v = next("--log-level");
            if (!v) return false;
            const std::string level = v;
            if (level == "debug") g_logLevel.store(static_cast<int>(LogLevel::Debug));
            else if (level == "info") g_logLevel.store(static_cast<int>(LogLevel::Info));
            else if (level == "warn") g_logLevel.store(static_cast<int>(LogLevel::Warn));
            else if (level == "error") g_logLevel.store(static_cast<int>(LogLevel::Error));
            else return false;
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage();
            std::exit(0);
        } else {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
            PrintUsage();
            return false;
        }
    }
    // Range checks mirror the Windows OsmiumSettings bounds so bad values fail
    // fast instead of being silently clamped deep in the engine.
    if (opts.displayIndex < 0) { std::fprintf(stderr, "--display must be >= 0\n"); return false; }
    if (opts.maxWidth < 0 || opts.maxHeight < 0) { std::fprintf(stderr, "--max-width/--max-height must be >= 0\n"); return false; }
    if (opts.maxFps < 0 || opts.maxFps > 240) { std::fprintf(stderr, "--max-fps must be 0..240\n"); return false; }
    if (opts.maxBitrateKbps < 0 || opts.maxBitrateKbps > 200000) { std::fprintf(stderr, "--max-bitrate must be 0..200000 kbps\n"); return false; }
    if (opts.codec < 0 || opts.codec > 3) { std::fprintf(stderr, "--codec must be h264|hevc|av1\n"); return false; }
    if (opts.encoder < 0 || opts.encoder > 2) { std::fprintf(stderr, "--encoder must be auto|hardware|software\n"); return false; }
    if (opts.approvalTimeoutSec < 5 || opts.approvalTimeoutSec > 600) {
        std::fprintf(stderr, "--approval-timeout must be 5..600 (seconds)\n");
        return false;
    }
    if (opts.gamepadDeadzonePercent < 0 || opts.gamepadDeadzonePercent > 40) {
        std::fprintf(stderr, "--gamepad-deadzone must be 0..40 (percent)\n");
        return false;
    }
    if (opts.udpVideoMtu < 0 || (opts.udpVideoMtu > 0 && (opts.udpVideoMtu < 576 || opts.udpVideoMtu > 65535))) {
        std::fprintf(stderr, "--udp-mtu must be 0 or 576..65535\n");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Session orchestration (host_session_controller.dart::_connect)
// ---------------------------------------------------------------------------

// Sends connect_reject and returns false so callers can `return Reject(...)`.
bool Reject(SignalingClient& sig, const IncomingConnectEvent& req, const char* code,
            const char* reason) {
    Log(LogLevel::Warn, "rejecting session %s: %s (%s)", req.sessionId.c_str(), code, reason);
    sig.SendConnectReject(req.sessionId, req.clientId, code, reason);
    return false;
}

// Session-scoped signal state shared by the handshake wait helpers.
struct SessionSignals {
    RelayFallbackEvent allocation;
    bool hasAllocation = false;
};

void CaptureFallback(SessionSignals& signals, const SignalEvent& ev,
                     const std::string& sessionId) {
    if (ev.type != SignalEvent::Type::RelayFallback ||
        ev.fallback.sessionId != sessionId || ev.fallback.unavailable) {
        return;
    }
    signals.allocation = ev.fallback;
    signals.hasAllocation = true;
}

bool WaitForConnectAuth(SignalingClient& sig, const std::string& sessionId,
                        const std::string& clientId, ConnectAuthEvent& out, int timeoutMs,
                        SessionSignals& signals) {
    const uint64_t deadline = NowMs() + static_cast<uint64_t>(timeoutMs);
    while (!g_stop.load() && NowMs() < deadline) {
        SignalEvent ev;
        if (!sig.Poll(ev, 250)) return false;
        CaptureFallback(signals, ev, sessionId);
        if (ev.type == SignalEvent::Type::ConnectAuth && ev.auth.sessionId == sessionId &&
            ev.auth.clientId == clientId) {
            out = ev.auth;
            return true;
        }
        if (ev.type == SignalEvent::Type::SessionEnd && ev.end.sessionId == sessionId) return false;
    }
    return false;
}

bool WaitForBridgeReady(SignalingClient& sig, const std::string& sessionId,
                        const std::string& clientId, BridgeReadyEvent& out,
                        const std::string& candidatesJson, int timeoutMs,
                        SessionSignals& signals) {
    const uint64_t deadline = NowMs() + static_cast<uint64_t>(timeoutMs);
    uint64_t nextPublish = NowMs();
    while (!g_stop.load() && NowMs() < deadline) {
        SignalEvent ev;
        if (!sig.Poll(ev, 250)) return false;
        CaptureFallback(signals, ev, sessionId);
        if (ev.type == SignalEvent::Type::BridgeReady &&
            ev.bridge.sessionId == sessionId &&
            (ev.bridge.peerDeviceId.empty() || ev.bridge.peerDeviceId == clientId)) {
            out = ev.bridge;
            return true;
        }
        if (ev.type == SignalEvent::Type::SessionEnd && ev.end.sessionId == sessionId) return false;
        if (NowMs() >= nextPublish) {
            // host_session_controller.dart: keep publishing candidates every 4s
            // until the server pairs the bridge.
            nextPublish = NowMs() + 4000;
            sig.SendBridgeCandidates(sessionId, candidatesJson, "[]", false);
        }
    }
    return false;
}

// ---- session approval --------------------------------------------------
// The daemon is headless, so approval is a two-file handshake in the config
// dir: the daemon publishes `approval-pending.json` and the host UI answers
// with `approval-decision.json` ({sessionId, decision: allow|deny}). This is
// the file-IPC twin of the Windows RequireApprovalDialog.
std::string ConfigDir() {
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.config/osmium-linux-host";
}

bool WaitForApproval(const std::string& sid, const std::string& clientName,
                     const std::string& clientId, int timeoutSec, bool* denied) {
    *denied = false;
    const std::string dir = ConfigDir();
    const std::string pending = dir + "/approval-pending.json";
    const std::string decision = dir + "/approval-decision.json";
    std::remove(decision.c_str());
    {
        std::ofstream out(pending);
        if (!out) {
            Log(LogLevel::Warn, "approval: cannot write %s; allowing", pending.c_str());
            return true;
        }
        out << "{\"sessionId\":\"" << sid << "\",\"clientName\":\"" << clientName
            << "\",\"clientId\":\"" << clientId << "\",\"requestedAt\":"
            << std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
                   .count()
            << "}\n";
    }
    Log(LogLevel::Info, "approval: waiting up to %ds for the UI (%s)", timeoutSec,
        clientName.c_str());
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSec);
    while (std::chrono::steady_clock::now() < deadline && !g_stop.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::ifstream in(decision);
        if (!in) continue;
        std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (body.find(sid) == std::string::npos) continue;  // stale answer
        std::remove(decision.c_str());
        std::remove(pending.c_str());
        if (body.find("\"allow\"") != std::string::npos) {
            Log(LogLevel::Info, "approval: allowed %s", clientName.c_str());
            return true;
        }
        *denied = true;
        Log(LogLevel::Info, "approval: denied %s", clientName.c_str());
        return false;
    }
    std::remove(pending.c_str());
    *denied = true;
    Log(LogLevel::Warn, "approval: timed out for %s", clientName.c_str());
    return false;
}

void RunSession(SignalingClient& sig, const IncomingConnectEvent& req, const Options& opts) {
    const std::string sid = req.sessionId;
    Log(LogLevel::Info, "incoming connect: session=%s client=%s (%s) encrypted=%d viewOnly=%d",
        sid.c_str(), req.clientId.c_str(), req.clientName.c_str(), req.encrypted ? 1 : 0,
        req.viewOnly ? 1 : 0);

    if (sid.size() != 32 || req.clientId.empty()) return;  // malformed, ignore
    if (req.extendedDisplay) {
        Reject(sig, req, "FORBIDDEN", "Extended display is not supported on Linux yet");
        return;
    }
    if (req.webrtc) {
        Reject(sig, req, "TRANSPORT_ERROR", "Linux host does not support WebRTC");
        return;
    }
    if (opts.requireApproval) {
        bool denied = false;
        if (!WaitForApproval(sid, req.clientName, req.clientId, opts.approvalTimeoutSec,
                             &denied)) {
            Reject(sig, req, "FORBIDDEN",
                   denied ? "Session was not approved on the host" : "Approval cancelled");
            return;
        }
    }
    uint8_t sessionToken16[16]{};
    if (!SessionTokenFromId(sid, sessionToken16)) return;

    uint8_t nonce[16]{};
    if (!RandomBytes(nonce, sizeof(nonce))) {
        Reject(sig, req, "INTERNAL_ERROR", "RNG unavailable");
        return;
    }
    EcdhKeyPair key;
    if (!GenerateEcdhP256KeyPair(key)) {
        Reject(sig, req, "INTERNAL_ERROR", "Key generation failed");
        return;
    }
    std::vector<uint8_t> peerPub;
    if (req.clientPublicKeyB64.empty() || req.clientPublicKeyB64.size() > 256 ||
        !Base64Decode(req.clientPublicKeyB64, peerPub) || peerPub.empty()) {
        Reject(sig, req, "INVALID_ACCESS_CODE", "Malformed client public key");
        return;
    }

    // Session material: ECDH P-256 + sessionToken16 + challengeNonce +
    // accessCode (uppercased/trimmed inside DeriveSessionMaterial). The
    // same-account secret overrides the temporary code; a fixed code is
    // accepted as a second auth tag (dual-tag constant-time compare, see
    // OsmiumEngine.cpp:5412).
    const std::string code =
        !req.sameAccountAuthSecret.empty() ? req.sameAccountAuthSecret : opts.accessCode;
    uint8_t aesKey[32]{}, authTag[32]{}, fixedTag[32]{};
    bool hasFixedTag = false;
    bool materialOk =
        DeriveSessionMaterial(key, peerPub.data(), peerPub.size(), sessionToken16,
                              nonce, sizeof(nonce), code.c_str(), aesKey, authTag, true);
    if (materialOk && !opts.fixedCode.empty() && opts.fixedCode != code) {
        uint8_t discardKey[32]{};
        hasFixedTag = DeriveSessionMaterial(key, peerPub.data(), peerPub.size(), sessionToken16,
                                            nonce, sizeof(nonce), opts.fixedCode.c_str(),
                                            discardKey, fixedTag, true);
        SecureZero(discardKey, sizeof(discardKey));
    }
    if (!materialOk) {
        Reject(sig, req, "INTERNAL_ERROR", "Session material derivation failed");
        return;
    }

    const std::string hostPubB64 = Base64Encode(key.pubSpkiDer);
    const std::string nonceB64 =
        Base64Encode(std::vector<uint8_t>(nonce, nonce + sizeof(nonce)));
    if (!sig.SendConnectChallenge(sid, req.clientId, hostPubB64, nonceB64, req.encrypted)) {
        Log(LogLevel::Warn, "connect_challenge send failed");
        SecureZero(aesKey, sizeof(aesKey));
        return;
    }

    ConnectAuthEvent auth;
    SessionSignals signals;
    if (!WaitForConnectAuth(sig, sid, req.clientId, auth, 15000, signals)) {
        Log(LogLevel::Warn, "no connect_auth for session %s", sid.c_str());
        SecureZero(aesKey, sizeof(aesKey));
        return;
    }
    // Upstream b3da7ce bound auth: when the client echoes boundAuth it proved
    // HMAC-SHA256(aesKey, "OSM1-CONNECT-AUTH-V2" || tag) instead of the raw
    // tag (BindSignalingAuthTag); legacy clients prove the raw tag.
    uint8_t expectedTemp[32]{}, expectedFixed[32]{};
    std::memcpy(expectedTemp, authTag, sizeof(expectedTemp));
    if (hasFixedTag) std::memcpy(expectedFixed, fixedTag, sizeof(expectedFixed));
    if (auth.boundAuth) {
        BindSignalingAuthTag(aesKey, authTag, expectedTemp);
        if (hasFixedTag) BindSignalingAuthTag(aesKey, fixedTag, expectedFixed);
    }
    const bool tagOk = ValidAuthTag(auth.authTagB64, expectedTemp);
    const bool fixedOk = hasFixedTag && ValidAuthTag(auth.authTagB64, expectedFixed);
    if (!tagOk && !fixedOk) {
        SecureZero(aesKey, sizeof(aesKey));
        SecureZero(fixedTag, sizeof(fixedTag));
        Reject(sig, req, "INVALID_ACCESS_CODE", "Invalid remote access code");
        return;
    }
    Log(LogLevel::Info, "access code verified for session %s", sid.c_str());
    // The engine matches the client's AuthRequest against one auth tag; hand
    // it the tag the client actually proved (temp code vs fixed code).
    uint8_t engineTagCopy[32]{};
    std::memcpy(engineTagCopy, fixedOk && !tagOk ? fixedTag : authTag,
                sizeof(engineTagCopy));
    SecureZero(fixedTag, sizeof(fixedTag));

    // ---- media transport ----
    auto* transport = new MobileTransport();
    transport->SetHostRole();
    const std::string stunHost =
        !req.stunHost.empty() ? req.stunHost
                              : (!opts.stunHost.empty() ? opts.stunHost : sig.advertisedStunHost());
    const int stunPort =
        req.stunPort > 0 ? req.stunPort
                         : (opts.stunPort > 0 ? opts.stunPort : sig.advertisedStunPort());
    std::string candidatesJson = "[]";
    if (!opts.relayOnly && !stunHost.empty() &&
        !transport->InitializeAndProbeStun(stunHost.c_str(),
                                           static_cast<uint16_t>(stunPort), candidatesJson,
                                           true)) {
        Log(LogLevel::Warn, "transport probe failed (stun %s:%d)", stunHost.c_str(), stunPort);
        // Fall back to a socket-only transport (relay path may still work).
        candidatesJson = "[]";
        transport->InitializeAndProbeStun(nullptr, 0, candidatesJson, false);
    }
    transport->SetSessionKey(aesKey);
    transport->SetEncryptionEnabled(req.encrypted);
    SecureZero(aesKey, sizeof(aesKey));

    if (!sig.SendConnectAuthVerified(sid, req.clientId, candidatesJson, "[]", false)) {
        Log(LogLevel::Warn, "connect_auth_verified send failed");
        transport->Close();
        delete transport;
        return;
    }

    BridgeReadyEvent bridge;
    if (!WaitForBridgeReady(sig, sid, req.clientId, bridge, candidatesJson, 18000, signals)) {
        Log(LogLevel::Warn, "no bridge_ready for session %s", sid.c_str());
        sig.SendSessionEnd(sid, req.clientId, "Linux host bridge timeout", true);
        transport->Close();
        delete transport;
        return;
    }
    Log(LogLevel::Info,
        "bridge_ready: candidates=%s relayToken=%s kcp=%d sameNet=%d punchDelay=%d",
        bridge.candidatesJson.c_str(), bridge.relayToken.empty() ? "<none>" : "<set>",
        bridge.kcpEnabled ? 1 : 0, bridge.samePublicNetwork ? 1 : 0, bridge.punchDelayMs);
    // Conservative NAT mode (Windows ConservativeNatPunch): one probe round
    // instead of two, a longer per-attempt budget and a floor on the punch
    // delay, so flaky routers see far fewer simultaneous probes.
    const int punchAttempts = opts.conservativeNat ? 1 : 2;
    const int punchBudgetMs = opts.conservativeNat ? 2600 : 1800;
    const int32_t punchHintMs =
        opts.conservativeNat ? std::max<int32_t>(bridge.punchDelayMs, 150) : bridge.punchDelayMs;
    transport->SetPunchHint(punchHintMs, bridge.samePublicNetwork);

    // Direct P2P first, cloud relay only as fallback — upstream 730ee7a
    // ("Prefer direct P2P connection before cloud relay fallback"). Punch
    // budget matches the upstream defaults (P2PCoordinator
    // AdvP2pPunchTimeoutMs=1800, AdvP2pMaxAttempts=2) unless conservative.
    bool punched = false;
    if (!opts.relayOnly && bridge.candidatesJson != "[]") {
        for (int attempt = 0; attempt < punchAttempts && !g_stop.load(); ++attempt) {
            int32_t route = 0;
            std::string endpoint;
            if (transport->ConnectPeerP2P(sessionToken16, bridge.candidatesJson.c_str(),
                                          punchBudgetMs, route, endpoint)) {
                punched = true;
                Log(LogLevel::Info, "direct path up (route=%d endpoint=%s)", route,
                    endpoint.c_str());
                break;
            }
            sig.SendBridgeCandidates(sid, candidatesJson, "[]", false);
        }
    }

    // Relay fallback on the same transport (route change, not a new session):
    // bridge_ready may already carry a relayToken; otherwise request an
    // allocation exactly once (upstream guard: only when none has arrived).
    RelayPump relay;
    auto openRelay = [&]() -> bool {
        std::string token = bridge.relayToken;
        std::string path = bridge.relayPath;
        if (token.empty()) {
            if (signals.hasAllocation && !signals.allocation.relayToken.empty()) {
                token = signals.allocation.relayToken;
                path = signals.allocation.relayPath;
            } else if (!signals.hasAllocation && !g_stop.load()) {
                sig.SendRelayFallback(sid);
                const uint64_t deadline = NowMs() + 6000;
                while (!g_stop.load() && NowMs() < deadline && token.empty()) {
                    SignalEvent ev;
                    if (!sig.Poll(ev, 250)) break;
                    CaptureFallback(signals, ev, sid);
                    if (signals.hasAllocation && !signals.allocation.relayToken.empty()) {
                        token = signals.allocation.relayToken;
                        path = signals.allocation.relayPath;
                    }
                    if (ev.type == SignalEvent::Type::SessionEnd && ev.end.sessionId == sid) break;
                }
            }
        }
        if (token.empty()) return false;
        return relay.Start(sig.serverUrl(), path, sid, token, transport, sessionToken16);
    };
    bool usedRelay = !punched && openRelay();
    if (!punched && !usedRelay) {
        Log(LogLevel::Warn, "no usable transport for session %s", sid.c_str());
        sig.SendSessionEnd(sid, req.clientId, "Linux host transport unavailable", true);
        transport->Close();
        delete transport;
        return;
    }
    transport->SetKcpEnabled(punched && bridge.kcpEnabled);
    if (usedRelay && !opts.relayOnly) {
        transport->ConfigureP2pUpgrade(true, stunHost.empty() ? nullptr : stunHost.c_str(),
                                       static_cast<uint16_t>(stunPort), 1000, 15000);
    }

    // ---- hand the transport to the OsmiumLinux_* host engine ----
    // settings[8] = {displayIndex, maxWidth, maxHeight, maxFps, maxBitrate,
    // codec, encoder, udpVideoMtu}; 0 = engine defaults (AppleHost.mm
    // StartHostInternal layout). Values come from the CLI flags above, which
    // mirror the Windows RemoteSessionProfile / OsmiumSettings fields.
    const int32_t settings[8]{
        opts.displayIndex, opts.maxWidth, opts.maxHeight, opts.maxFps,
        opts.maxBitrateKbps, opts.codec, opts.encoder, opts.udpVideoMtu};
    // bit0 = view-only, bit1 = hide cursor, bit2 = mute audio capture.
    // bit0 view-only, bit1 hide cursor, bit2 mute audio, bit4 client-mic playback.
    const int32_t flags = ((opts.viewOnly || req.viewOnly) ? 1 : 0) |
                          (opts.hideCursor ? 2 : 0) |
                          (opts.audioMuted ? 4 : 0) |
                          (opts.micPlayback ? 16 : 0) |
                          (opts.privacyScreen ? 8 : 0) |
                          (opts.hdr ? 32 : 0) |
                          (opts.yuv444 ? 64 : 0) |
                          (opts.audioChannels == 1 ? 128 : 0);
    void* host = nullptr;
    // Upstream auth-timeout budget: 5.5s on the direct path, 12s on relay
    // (host_session_controller.dart `_startHost(... punched ? 5500 : 12000)`).
    int32_t rc = OsmiumLinux_StartHostConfigured(transport, engineTagCopy, flags,
                                                 punched ? 5500 : 12000, &host, settings,
                                                 nullptr);
    if (rc == 0 && host != nullptr) {
        OsmiumLinux_SetHostGamepadMapping(host, opts.gamepadSwapFaces ? 1 : 0,
                                          opts.gamepadSwapTriggers ? 1 : 0,
                                          opts.gamepadDeadzonePercent);
    }
    if (rc == 0 && punched && !g_stop.load()) {
        // The client never delivered AuthRequest over the direct path; switch
        // the same transport to relay and retry (route change, session kept).
        if (openRelay()) {
            Log(LogLevel::Warn, "direct auth timeout; retrying via relay");
            usedRelay = true;
            transport->SetKcpEnabled(false);
            sig.SendBridgeCandidates(sid, candidatesJson, "[]", false);
            rc = OsmiumLinux_StartHostConfigured(transport, engineTagCopy, flags, 12000,
                                                 &host, settings, nullptr);
        }
    }
    if (rc != 1 || !host) {
        Log(LogLevel::Warn, "StartHostConfigured failed (rc=%d)", rc);
        sig.SendSessionEnd(sid, req.clientId, "Linux host engine start failed", true);
        transport->Close();
        delete transport;
        return;
    }
    Log(LogLevel::Info, "host engine started for session %s (viewOnly=%d)", sid.c_str(), flags & 1);

    // Clipboard sync wiring (LinuxClipboard over the engine's AuxData line):
    // the host role sends even transfer ids, and retransmit timers follow the
    // aux_channel.dart "reliable transport" profile when the media path is
    // relay/KCP backed (host_session_controller.dart parity).
    LinuxClipboard::Options clipOpts;
    clipOpts.is_host = true;
    clipOpts.reliable_transport = usedRelay || bridge.kcpEnabled;
    clipOpts.file_transfer = opts.fileTransfer;
    clipOpts.max_file_bytes = opts.maxFileMb * 1024u * 1024u;
    LinuxClipboard clipboard(clipOpts, [host](const uint8_t* data, size_t len) {
        return OsmiumLinux_SendHostAux(host, data, static_cast<int32_t>(len)) != 0;
    });
    // --no-clipboard disables clipboard sync (Windows SharedClipboard parity);
    // images ride the same channel and are gated with it.
    clipboard.SetLocalFeatures(!opts.clipboardDisabled, !opts.clipboardDisabled);
    clipboard.Start();                       // xclip watcher + ACK pump thread

    if (!opts.sendFile.empty()) {
        std::string sendErr;
        if (clipboard.SendFile(opts.sendFile, &sendErr)) {
            Log(LogLevel::Info, "file transfer: sending %s", opts.sendFile.c_str());
        } else {
            Log(LogLevel::Warn, "file transfer: %s", sendErr.c_str());
        }
    }

    // Session loop: keep signaling alive, watch host status and peer teardown.
    bool failed = false;
    std::string endReason = "Host stopped session";
    while (!g_stop.load()) {
        SignalEvent ev;
        if (!sig.Poll(ev, 25)) {
            // Signaling dropped; the transport may still carry media
            // (PEER_SIGNALING_OFFLINE semantics), but the daemon MVP keeps the
            // session strictly paired and tears it down.
            endReason = "Signaling connection lost";
            failed = true;
            break;
        }
        // Drain the engine aux queue into the clipboard channel (LinuxHost
        // queues raw AuxData payloads via OsmiumLinux_PollHostAux).
        uint8_t auxBuf[4096];
        for (int drained = 0; drained < 32; ++drained) {
            const int32_t n = OsmiumLinux_PollHostAux(host, auxBuf, sizeof(auxBuf));
            if (n <= 0) break;
            clipboard.HandleAux(auxBuf, static_cast<size_t>(n));
        }
        if (ev.type == SignalEvent::Type::SessionEnd && ev.end.sessionId == sid) {
            endReason = ev.end.reason.empty() ? "Peer ended session" : ev.end.reason;
            failed = ev.end.failed;
            break;
        }
        const int32_t status = OsmiumLinux_HostStatus(host);
        if (status == -1 || status == -2) {
            endReason = status == -2 ? "Linux host engine error" : "Session ended";
            failed = status == -2;
            break;
        }
    }
    if (g_stop.load()) endReason = "Host daemon shutting down";

    // Teardown: cancel the transport first so the engine's receive loop
    // unblocks, then stop the host (releases held uinput keys, stops capture).
    clipboard.Stop();
    OsmiumLinux_CancelHostTransport(transport);
    OsmiumLinux_StopHost(host);
    relay.Stop();
    transport->Close();
    delete transport;
    SecureZero(engineTagCopy, sizeof(engineTagCopy));
    sig.SendSessionEnd(sid, req.clientId, endReason, failed);
    Log(LogLevel::Info, "session %s finished (%s)", sid.c_str(), endReason.c_str());
}

// ---- persistent device identity (deviceId + deviceSecret pair) ----
// The server binds device ids to secrets and reassigns on mismatch, so the
// pair must survive restarts (mirrors device_identity.dart persistence).
std::string IdentityPath() {
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.config/osmium-linux-host/identity.txt";
}

void LoadIdentity(std::string* deviceId, std::string* deviceSecret) {
    std::ifstream in(IdentityPath());
    if (!in) return;
    std::string id, secret;
    if (std::getline(in, id) && std::getline(in, secret)) {
        if (deviceId->empty()) *deviceId = id;
        if (deviceSecret->empty()) *deviceSecret = secret;
    }
}

void SaveIdentity(const std::string& deviceId, const std::string& deviceSecret) {
    // Never let a test or contaminated id overwrite the real identity file:
    // canonical Osmium device ids are 6-12 digits (production uses 9).
    bool canonical = deviceId.size() >= 6 && deviceId.size() <= 12;
    for (char c : deviceId) {
        if (c < '0' || c > '9') {
            canonical = false;
            break;
        }
    }
    if (!canonical) {
        Log(LogLevel::Warn,
            "refusing to persist non-canonical device id: %s", deviceId.c_str());
        return;
    }
    const std::string path = IdentityPath();
    const std::string dir = path.substr(0, path.find_last_of('/'));
    mkdir(dir.c_str(), 0700);
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        Log(LogLevel::Warn, "cannot persist identity to %s", path.c_str());
        return;
    }
    out << deviceId << "\n" << deviceSecret << "\n";
}

}  // namespace

int main(int argc, char** argv) {
    Options opts;
    if (!ParseArgs(argc, argv, opts)) return 2;

    std::srand(static_cast<unsigned>(NowMs() & 0xFFFFFFFF));
    if (opts.accessCode.empty()) opts.accessCode = RandomCode();
    if (opts.signaling.osName.empty()) {
        opts.signaling.osName = "Linux " + std::to_string(static_cast<long>(NowMs() % 100000));
    }

    // --bypass-local-proxy: drop the proxy environment so nothing in this
    // process (HTTP helper, resolver) can be routed through a local proxy.
    if (opts.bypassLocalProxy) {
        for (const char* name : {"http_proxy", "https_proxy", "all_proxy", "ftp_proxy",
                                 "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "FTP_PROXY"}) {
            ::unsetenv(name);
        }
        Log(LogLevel::Info, "bypass-local-proxy: proxy environment cleared");
    }

    std::signal(SIGINT, OnSignal);
    std::signal(SIGTERM, OnSignal);
    std::signal(SIGPIPE, SIG_IGN);

    Log(LogLevel::Info, "osmium-linux-daemon starting");
    Log(LogLevel::Info, "signaling: %s", opts.signaling.url.c_str());
    LoadIdentity(&opts.signaling.deviceId, &opts.signaling.deviceSecret);
    if (opts.signaling.deviceId.empty()) {
        opts.signaling.deviceId = SignalingClient::GenerateDeviceId();
    }
    Log(LogLevel::Info, "device: %s (%s)", opts.signaling.deviceName.c_str(),
        opts.signaling.deviceId.c_str());
    Log(LogLevel::Info, "temporary access code: %s", opts.accessCode.c_str());
    if (!opts.fixedCode.empty()) {
        Log(LogLevel::Info, "fixed access code accepted: %s", opts.fixedCode.c_str());
    }

    while (!g_stop.load()) {
        SignalingClient sig(opts.signaling);
        if (!sig.ConnectAndRegister(8000)) {
            Log(LogLevel::Warn, "signaling register failed; retrying in 3s");
            for (int i = 0; i < 30 && !g_stop.load(); ++i) SleepMs(100);
            continue;
        }
        Log(LogLevel::Info, "registered (stun %s:%d)", sig.advertisedStunHost().c_str(),
            sig.advertisedStunPort());
        SaveIdentity(sig.deviceId(), sig.deviceSecret());
        while (!g_stop.load() && sig.IsConnected()) {
            SignalEvent ev;
            if (!sig.Poll(ev, 500)) break;
            switch (ev.type) {
                case SignalEvent::Type::IncomingConnect:
                    RunSession(sig, ev.incoming, opts);
                    break;
                case SignalEvent::Type::ConnectReject:
                    Log(LogLevel::Warn, "server rejected: %s (%s) cooldown=%dms",
                        ev.reject.code.c_str(), ev.reject.reason.c_str(),
                        ev.reject.cooldownMs);
                    break;
                case SignalEvent::Type::ConnectCooldown:
                    Log(LogLevel::Info, "connect cooldown %dms", ev.reject.cooldownMs);
                    break;
                default:
                    break;
            }
        }
        sig.Close();
        if (!g_stop.load()) {
            Log(LogLevel::Warn, "signaling disconnected; reconnecting in 3s");
            for (int i = 0; i < 30 && !g_stop.load(); ++i) SleepMs(100);
        }
    }
    Log(LogLevel::Info, "osmium-linux-daemon stopped");
    return 0;
}
