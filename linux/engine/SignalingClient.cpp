// SignalingClient.cpp — Osmium signaling protocol for the Linux host daemon.
// Wire truth: mac/lib/services/signaling/signaling_client.dart. See
// SignalingClient.h for scope.

#include "SignalingClient.h"

#include <mbedtls/base64.h>

#include <cstdarg>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <utility>

namespace osmium {
namespace linux_host {

namespace {

uint64_t NowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void LogInfo(const char* fmt, ...) {
    std::fprintf(stderr, "[osmium-signaling] ");
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

// ---------------------------------------------------------------------------
// Minimal JSON (sufficient for the signaling envelope: objects, arrays,
// strings, integers/floats, booleans, null).
// ---------------------------------------------------------------------------

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    const JsonValue* Find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& kv : object) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }
    std::string Str(const std::string& key, const std::string& def = {}) const {
        const JsonValue* v = Find(key);
        return v && v->type == Type::String ? v->string : def;
    }
    double Num(const std::string& key, double def = 0) const {
        const JsonValue* v = Find(key);
        return v && v->type == Type::Number ? v->number : def;
    }
    bool Bool(const std::string& key, bool def = false) const {
        const JsonValue* v = Find(key);
        return v && v->type == Type::Bool ? v->boolean : def;
    }
    bool Has(const std::string& key) const { return Find(key) != nullptr; }

    std::string Serialize() const;
};

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

std::string JsonValue::Serialize() const {
    switch (type) {
        case Type::Null: return "null";
        case Type::Bool: return boolean ? "true" : "false";
        case Type::Number: {
            char buf[32];
            if (number == static_cast<int64_t>(number)) {
                std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(number));
            } else {
                std::snprintf(buf, sizeof(buf), "%.17g", number);
            }
            return buf;
        }
        case Type::String: return "\"" + JsonEscape(string) + "\"";
        case Type::Array: {
            std::string out = "[";
            for (size_t i = 0; i < array.size(); ++i) {
                if (i) out += ",";
                out += array[i].Serialize();
            }
            return out + "]";
        }
        case Type::Object: {
            std::string out = "{";
            for (size_t i = 0; i < object.size(); ++i) {
                if (i) out += ",";
                out += "\"" + JsonEscape(object[i].first) + "\":" + object[i].second.Serialize();
            }
            return out + "}";
        }
    }
    return "null";
}

class JsonParser {
   public:
    explicit JsonParser(const std::string& text) : s_(text) {}

    bool Parse(JsonValue& out) {
        SkipWs();
        if (!ParseValue(out)) return false;
        SkipWs();
        return pos_ == s_.size();
    }

   private:
    const std::string& s_;
    size_t pos_ = 0;

    void SkipWs() {
        while (pos_ < s_.size() &&
               (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) {
            ++pos_;
        }
    }
    bool Match(const char* lit) {
        const size_t n = std::strlen(lit);
        if (s_.compare(pos_, n, lit) != 0) return false;
        pos_ += n;
        return true;
    }
    bool ParseValue(JsonValue& out) {
        if (pos_ >= s_.size()) return false;
        switch (s_[pos_]) {
            case '{': return ParseObject(out);
            case '[': return ParseArray(out);
            case '"': return ParseString(out);
            case 't': out.type = JsonValue::Type::Bool; out.boolean = true; return Match("true");
            case 'f': out.type = JsonValue::Type::Bool; out.boolean = false; return Match("false");
            case 'n': out.type = JsonValue::Type::Null; return Match("null");
            default: return ParseNumber(out);
        }
    }
    bool ParseObject(JsonValue& out) {
        out.type = JsonValue::Type::Object;
        ++pos_;  // {
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            return true;
        }
        for (;;) {
            SkipWs();
            JsonValue key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            SkipWs();
            JsonValue value;
            if (!ParseValue(value)) return false;
            out.object.emplace_back(key.string, std::move(value));
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return false;
        }
    }
    bool ParseArray(JsonValue& out) {
        out.type = JsonValue::Type::Array;
        ++pos_;  // [
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            return true;
        }
        for (;;) {
            SkipWs();
            JsonValue value;
            if (!ParseValue(value)) return false;
            out.array.push_back(std::move(value));
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return false;
        }
    }
    bool ParseString(JsonValue& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.type = JsonValue::Type::String;
        out.string.clear();
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (c != '\\') {
                out.string += c;
                continue;
            }
            if (pos_ >= s_.size()) return false;
            const char esc = s_[pos_++];
            switch (esc) {
                case '"': out.string += '"'; break;
                case '\\': out.string += '\\'; break;
                case '/': out.string += '/'; break;
                case 'b': out.string += '\b'; break;
                case 'f': out.string += '\f'; break;
                case 'n': out.string += '\n'; break;
                case 'r': out.string += '\r'; break;
                case 't': out.string += '\t'; break;
                case 'u': {
                    if (pos_ + 4 > s_.size()) return false;
                    unsigned cp = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = s_[pos_++];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
                        else return false;
                    }
                    // Minimal UTF-8 encoding of the BMP code point; surrogate
                    // pairs are passed through as two WTF-8 units (signaling
                    // payloads here are ASCII identifiers and URLs).
                    if (cp < 0x80) {
                        out.string += static_cast<char>(cp);
                    } else if (cp < 0x800) {
                        out.string += static_cast<char>(0xC0 | (cp >> 6));
                        out.string += static_cast<char>(0x80 | (cp & 0x3F));
                    } else {
                        out.string += static_cast<char>(0xE0 | (cp >> 12));
                        out.string += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out.string += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    break;
                }
                default: return false;
            }
        }
        return false;
    }
    bool ParseNumber(JsonValue& out) {
        const char* start = s_.c_str() + pos_;
        char* end = nullptr;
        const double v = std::strtod(start, &end);
        if (end == start) return false;
        pos_ += static_cast<size_t>(end - start);
        out.type = JsonValue::Type::Number;
        out.number = v;
        return true;
    }
};

std::string RandomToken(size_t len) {
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::random_device rd;
    std::string out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) out += kAlphabet[rd() % (sizeof(kAlphabet) - 1)];
    return out;
}

bool JsonParse(const std::string& text, JsonValue& out) {
    JsonParser parser(text);
    return parser.Parse(out);
}

std::string TransportCapsArray() {
    // transportCaps per signaling_client.dart::sendConnectAuthVerified
    // (independent audio is not offered by the Linux daemon MVP).
    return "[\"kcp-v1\",\"community-relay-v2\",\"community-relay-queue\",\"chat-v1\"]";
}

}  // namespace

// ---------------------------------------------------------------------------
// Base64 / tag helpers
// ---------------------------------------------------------------------------

std::string Base64Encode(const std::vector<uint8_t>& bytes) {
    size_t outLen = 0;
    mbedtls_base64_encode(nullptr, 0, &outLen, bytes.data(), bytes.size());
    std::string out(outLen, '\0');
    if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(&out[0]), out.size(), &outLen,
                              bytes.data(), bytes.size()) != 0) {
        return {};
    }
    out.resize(outLen);
    return out;
}

bool Base64Decode(const std::string& text, std::vector<uint8_t>& out) {
    out.assign(text.size() + 4, 0);
    size_t outLen = 0;
    if (mbedtls_base64_decode(out.data(), out.size(), &outLen,
                              reinterpret_cast<const unsigned char*>(text.data()),
                              text.size()) != 0) {
        out.clear();
        return false;
    }
    out.resize(outLen);
    return true;
}

bool ValidAuthTag(const std::string& encodedTag, const uint8_t expected32[32]) {
    if (encodedTag.size() != 44) return false;
    std::vector<uint8_t> actual;
    if (!Base64Decode(encodedTag, actual) || actual.size() != 32) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < 32; ++i) diff |= static_cast<uint8_t>(actual[i] ^ expected32[i]);
    return diff == 0;
}

// ---------------------------------------------------------------------------
// SignalingClient
// ---------------------------------------------------------------------------

SignalingClient::SignalingClient(Config config) : config_(std::move(config)) {
    if (config_.deviceId.empty()) config_.deviceId = GenerateDeviceId();
    if (config_.deviceSecret.empty()) config_.deviceSecret = RandomToken(24);
    if (config_.url.empty()) config_.url = "wss://api.osmiumremote.org";
}

SignalingClient::~SignalingClient() { Close(); }

bool SignalingClient::IsConnected() const { return ws_.IsOpen() && registered_; }

void SignalingClient::Close() {
    ws_.Close();
    registered_ = false;
}

bool SignalingClient::SendRaw(const std::string& json) {
    return ws_.IsOpen() && ws_.SendText(json);
}

std::string SignalingClient::GenerateDeviceId() {
    // Osmium device ids are 9-digit numeric: normalizeDeviceId keeps
    // digits only and clients format them "3 3 3". An alphanumeric id
    // normalizes to garbage and the server silently drops the register.
    static const char kDigits[] = "0123456789";
    std::random_device rd;
    std::string id;
    id.reserve(9);
    id += kDigits[1 + rd() % 9];  // avoid a leading zero
    for (int i = 1; i < 9; ++i) id += kDigits[rd() % 10];
    return id;
}

bool SignalingClient::SendRegister() {
    // Field set per signaling_client.dart (_connect initial register).
    const std::string msg =
        "{\"type\":\"register\""
        ",\"deviceId\":\"" + JsonEscape(config_.deviceId) + "\""
        ",\"deviceSecret\":\"" + JsonEscape(config_.deviceSecret) + "\""
        ",\"fallbackDeviceSecret\":\"" + RandomToken(24) + "\""
        ",\"instanceId\":\"" + RandomToken(16) + "\""
        ",\"supportsDeviceIdReassign\":true"
        ",\"deviceName\":\"" + JsonEscape(config_.deviceName) + "\""
        ",\"allowRemote\":" + (config_.allowRemote ? "true" : "false") +
        ",\"allowQuickLaunch\":false"
        ",\"powerProfile\":{\"allowRemotePower\":false,\"wolReady\":false,"
        "\"wolMacs\":[],\"wolBroadcasts\":[]}"
        ",\"clientVersion\":\"" + JsonEscape(config_.clientVersion) + "\""
        ",\"osVersion\":\"" + JsonEscape(config_.osName) + "\""
        ",\"ltoken\":\"" + JsonEscape(config_.ltoken) + "\"}";
    return SendRaw(msg);
}

bool SignalingClient::ConnectAndRegister(int timeoutMs) {
    Close();
    if (!ws_.Connect(config_.url, timeoutMs)) {
        LogInfo("websocket connect failed: %s", ws_.lastError().c_str());
        return false;
    }
    if (!SendRegister()) {
        LogInfo("register send failed");
        Close();
        return false;
    }
    const uint64_t deadline = NowMs() + static_cast<uint64_t>(timeoutMs);
    while (NowMs() < deadline) {
        SignalEvent ev;
        if (!Poll(ev, 250)) {
            Close();
            return false;
        }
        if (registered_) return true;
        if (ev.type == SignalEvent::Type::Disconnected) break;
    }
    LogInfo("no registered response within %d ms", timeoutMs);
    Close();
    return false;
}

bool SignalingClient::SendConnectChallenge(const std::string& sessionId,
                                           const std::string& targetClientDeviceId,
                                           const std::string& hostPublicKeyB64,
                                           const std::string& hostChallengeNonceB64,
                                           bool enableEncryption) {
    // host_session_controller.dart connect_challenge construction (b3da7ce
    // advertises boundAuth: the client may prove a bound auth tag).
    return SendRaw(
        "{\"type\":\"connect_challenge\""
        ",\"sessionId\":\"" + JsonEscape(sessionId) + "\""
        ",\"targetClientDeviceId\":\"" + JsonEscape(targetClientDeviceId) + "\""
        ",\"hostPublicKey\":\"" + JsonEscape(hostPublicKeyB64) + "\""
        ",\"hostChallengeNonce\":\"" + JsonEscape(hostChallengeNonceB64) + "\""
        ",\"boundAuth\":true"
        ",\"enableEncryption\":" + (enableEncryption ? "true" : "false") +
        ",\"webrtcSupported\":false}");
}

bool SignalingClient::SendConnectAuthVerified(const std::string& sessionId,
                                              const std::string& targetClientDeviceId,
                                              const std::string& candidatesJson,
                                              const std::string& audioCandidatesJson,
                                              bool independentAudio) {
    (void)independentAudio;
    return SendRaw(
        "{\"type\":\"connect_auth_verified\""
        ",\"sessionId\":\"" + JsonEscape(sessionId) + "\""
        ",\"targetClientDeviceId\":\"" + JsonEscape(targetClientDeviceId) + "\""
        ",\"hostVersion\":\"" + JsonEscape(config_.clientVersion) + "\""
        ",\"candidates\":" + (candidatesJson.empty() ? "[]" : candidatesJson) +
        ",\"audioCandidates\":" + (audioCandidatesJson.empty() ? "[]" : audioCandidatesJson) +
        ",\"transportCaps\":" + TransportCapsArray() + "}");
}

bool SignalingClient::SendBridgeCandidates(const std::string& sessionId,
                                           const std::string& candidatesJson,
                                           const std::string& audioCandidatesJson,
                                           bool independentAudio) {
    (void)independentAudio;
    return SendRaw(
        "{\"type\":\"bridge_candidates\""
        ",\"sessionId\":\"" + JsonEscape(sessionId) + "\""
        ",\"candidates\":" + (candidatesJson.empty() ? "[]" : candidatesJson) +
        ",\"audioCandidates\":" + (audioCandidatesJson.empty() ? "[]" : audioCandidatesJson) +
        ",\"transportCaps\":" + TransportCapsArray() + "}");
}

bool SignalingClient::SendConnectReject(const std::string& sessionId,
                                        const std::string& targetClientDeviceId,
                                        const std::string& code, const std::string& reason) {
    return SendRaw(
        "{\"type\":\"connect_reject\""
        ",\"sessionId\":\"" + JsonEscape(sessionId) + "\""
        ",\"targetClientDeviceId\":\"" + JsonEscape(targetClientDeviceId) + "\""
        ",\"code\":\"" + JsonEscape(code) + "\""
        ",\"reason\":\"" + JsonEscape(reason) + "\"}");
}

bool SignalingClient::SendSessionEnd(const std::string& sessionId,
                                     const std::string& targetDeviceId,
                                     const std::string& reason, bool failed) {
    return SendRaw(
        "{\"type\":\"session_end\""
        ",\"sessionId\":\"" + JsonEscape(sessionId) + "\""
        ",\"targetDeviceId\":\"" + JsonEscape(targetDeviceId) + "\""
        ",\"reason\":\"" + JsonEscape(reason) + "\""
        ",\"role\":\"host\""
        ",\"failed\":" + (failed ? "true" : "false") + "}");
}

bool SignalingClient::SendRelayFallback(const std::string& sessionId) {
    return SendRaw("{\"type\":\"relay_fallback\",\"sessionId\":\"" + JsonEscape(sessionId) + "\"}");
}

bool SignalingClient::HandleMessage(const std::string& text, SignalEvent& out) {
    JsonValue root;
    if (!JsonParse(text, root) || root.type != JsonValue::Type::Object) return false;
    const std::string type = root.Str("type");
    if (type == "registered") {
        registered_ = true;
        if (!root.Str("stunHost").empty()) stunHost_ = root.Str("stunHost");
        if (root.Has("stunPort")) stunPort_ = static_cast<int>(root.Num("stunPort"));
        const std::string assigned = root.Str("deviceId");
        if (assigned.size() >= 6 && assigned.size() <= 12 && assigned != config_.deviceId) {
            LogInfo("server reassigned deviceId %s -> %s", config_.deviceId.c_str(),
                    assigned.c_str());
            config_.deviceId = assigned;
        }
        return false;  // internal
    }
    if (type == "incoming_connect") {
        out.type = SignalEvent::Type::IncomingConnect;
        out.incoming.sessionId = root.Str("sessionId");
        for (char& c : out.incoming.sessionId) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        out.incoming.clientId = root.Str("clientDeviceId");
        out.incoming.clientName = root.Str("clientName", "Remote");
        out.incoming.clientPublicKeyB64 = root.Str("clientPublicKey");
        out.incoming.encrypted = root.Bool("enableEncryption", true);
        out.incoming.encryptionRequired = root.Bool("encryptionRequired", false);
        out.incoming.viewOnly = root.Bool("viewOnlyRequested", false);
        out.incoming.webrtc = root.Bool("webrtcRequested", false);
        out.incoming.relayOnly = root.Bool("relayOnly", false);
        out.incoming.sameAccountVerified = root.Bool("sameAccountVerified", false);
        out.incoming.sameAccountAuthSecret =
            out.incoming.sameAccountVerified ? root.Str("sameAccountAuthSecret") : "";
        out.incoming.extendedDisplay = root.Bool("extendedDisplay", false);
        out.incoming.stunHost = root.Str("stunHost");
        out.incoming.stunPort = static_cast<int>(root.Num("stunPort"));
        return true;
    }
    if (type == "connect_auth") {
        if (root.Str("sessionId").empty() || root.Str("clientDeviceId").empty() ||
            root.Str("authTag").empty()) {
            return false;
        }
        out.type = SignalEvent::Type::ConnectAuth;
        out.auth.sessionId = root.Str("sessionId");
        for (char& c : out.auth.sessionId) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        out.auth.clientId = root.Str("clientDeviceId");
        out.auth.authTagB64 = root.Str("authTag");
        out.auth.boundAuth = root.Bool("boundAuth", false);
        return true;
    }
    if (type == "bridge_ready") {
        out.type = SignalEvent::Type::BridgeReady;
        out.bridge.sessionId = root.Str("sessionId");
        for (char& c : out.bridge.sessionId) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        out.bridge.peerDeviceId = root.Str("peerDeviceId");
        const JsonValue* cands = root.Find("candidates");
        out.bridge.candidatesJson = cands ? cands->Serialize() : "[]";
        const JsonValue* audio = root.Find("audioCandidates");
        out.bridge.audioCandidatesJson = audio ? audio->Serialize() : "[]";
        out.bridge.stunHost = root.Str("stunHost");
        out.bridge.stunPort = static_cast<int>(root.Num("stunPort"));
        out.bridge.relayToken = root.Str("relayToken");
        out.bridge.relayPath = root.Str("relayPath", "/relay");
        out.bridge.kcpEnabled = root.Bool("kcpEnabled", false);
        out.bridge.samePublicNetwork = root.Bool("samePublicNetwork", false);
        out.bridge.punchDelayMs = static_cast<int>(root.Num("punchDelayMs"));
        return true;
    }
    if (type == "relay_fallback") {
        out.type = SignalEvent::Type::RelayFallback;
        out.fallback.sessionId = root.Str("sessionId");
        for (char& c : out.fallback.sessionId) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        out.fallback.relayToken = root.Str("relayToken");
        out.fallback.relayPath = root.Str("relayPath", "/relay");
        out.fallback.routeId = root.Str("routeId");
        out.fallback.channel = root.Str("channel", "video");
        out.fallback.unavailable = root.Bool("unavailable", false);
        return true;
    }
    if (type == "session_end") {
        out.type = SignalEvent::Type::SessionEnd;
        out.end.sessionId = root.Str("sessionId");
        out.end.reason = root.Str("reason");
        out.end.failed = root.Bool("failed", false);
        return true;
    }
    if (type == "connect_reject" || (type == "error" && !root.Str("sessionId").empty())) {
        out.type = SignalEvent::Type::ConnectReject;
        out.reject.sessionId = root.Str("sessionId");
        out.reject.code = root.Str("code", "INTERNAL_ERROR");
        out.reject.reason = root.Str("reason");
        out.reject.cooldownMs = static_cast<int>(root.Num("remainingMs", root.Num("cooldownMs")));
        return true;
    }
    if (type == "connect_cooldown") {
        out.type = SignalEvent::Type::ConnectCooldown;
        out.reject.cooldownMs = static_cast<int>(root.Num("remainingMs", root.Num("cooldownMs")));
        return true;
    }
    if (type == "ping") {
        SendRaw("{\"type\":\"pong\"}");
        return false;
    }
    // pong / registered / announcement_push / account_devices_sync /
    // auth_updated / chat_signal / quick_launch_* / relay_* /
    // extended_display_* are not needed by the headless host MVP.
    return false;
}

bool SignalingClient::Poll(SignalEvent& out, int timeoutMs) {
    out = SignalEvent{};
    if (!ws_.IsOpen()) {
        out.type = SignalEvent::Type::Disconnected;
        registered_ = false;
        return false;
    }
    std::vector<uint8_t> payload;
    const WebSocketClient::MsgType msg = ws_.Poll(timeoutMs, payload);
    if (msg == WebSocketClient::MsgType::Closed) {
        out.type = SignalEvent::Type::Disconnected;
        registered_ = false;
        return false;
    }
    const uint64_t now = NowMs();
    if (msg != WebSocketClient::MsgType::None) {
        lastRxMs_ = now;
        if (msg == WebSocketClient::MsgType::Text) {
            const std::string text(payload.begin(), payload.end());
            if (HandleMessage(text, out)) return true;
        }
    }
    // Heartbeat: {"type":"ping","clientTs":..} every 10s (signaling_client.dart).
    if (now - lastPingMs_ >= 10000) {
        lastPingMs_ = now;
        SendRaw("{\"type\":\"ping\",\"clientTs\":" + std::to_string(now) + "}");
    }
    return true;
}

}  // namespace linux_host
}  // namespace osmium
