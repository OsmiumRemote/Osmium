// SignalingClient.h — Linux host port of AppleHost.mm toolchain: the Osmium
// signaling role of the Linux host (the controlled side).
//
// Wire protocol truth: mac/lib/services/signaling/signaling_client.dart
// (message JSON field names, register/registered, incoming_connect,
// connect_challenge/connect_auth/connect_auth_verified, bridge_ready,
// bridge_candidates, connect_reject/connect_cooldown, session_end, ping) and
// mac/lib/services/session/host_session_controller.dart (host handshake
// order + the ECDH/authTag material handled by the daemon via
// mobile/.../MobileCrypto.h).
//
// This class only owns the WebSocket + JSON envelope; the session state
// machine lives in LinuxDaemon.cpp so it can drive MobileTransport and the
// OsmiumLinux_* host engine directly.
#pragma once

#include <mbedtls/md.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "WebSocketClient.h"

namespace osmium {
namespace linux_host {

// incoming_connect (server -> host), field names per IncomingConnectEvent in
// signaling_client.dart.
struct IncomingConnectEvent {
    std::string sessionId;         // uppercase 32-hex; also the sessionToken16 source
    std::string clientId;
    std::string clientName;
    std::string clientPublicKeyB64;
    bool encrypted = true;
    bool encryptionRequired = false;
    bool viewOnly = false;
    bool webrtc = false;
    bool relayOnly = false;
    bool sameAccountVerified = false;
    std::string sameAccountAuthSecret;  // same-account access code override
    bool extendedDisplay = false;
    std::string stunHost;
    int stunPort = 0;
};

// connect_auth (client -> host) after our connect_challenge.
struct ConnectAuthEvent {
    std::string sessionId;
    std::string clientId;
    std::string authTagB64;  // base64 of the 32-byte derived auth tag
    // Upstream b3da7ce ("security hardening"): when true the client proved
    // BindSignalingAuthTag(aesKey, tag) instead of the raw tag.
    bool boundAuth = false;
};

// relay_fallback (server -> host): a cloud-relay allocation granted on
// request (or proactively), used when the direct P2P path failed.
struct RelayFallbackEvent {
    std::string sessionId;
    std::string relayToken;
    std::string relayPath = "/relay";
    std::string routeId;
    std::string channel = "video";
    bool unavailable = false;
};

// bridge_ready (server -> host): transport rendezvous information.
struct BridgeReadyEvent {
    std::string sessionId;
    std::string peerDeviceId;
    std::string candidatesJson;       // raw JSON array, e.g. [{"ip":"..","port":N,"type":".."}]
    std::string audioCandidatesJson;
    std::string stunHost;
    int stunPort = 0;
    std::string relayToken;
    std::string relayPath = "/relay";
    bool kcpEnabled = false;
    bool samePublicNetwork = false;
    int punchDelayMs = 0;
};

struct SessionEndEvent {
    std::string sessionId;
    std::string reason;
    bool failed = false;
};

struct ConnectRejectEvent {
    std::string sessionId;
    std::string code;
    std::string reason;
    int cooldownMs = 0;
};

struct SignalEvent {
    enum class Type {
        None,
        IncomingConnect,
        ConnectAuth,
        BridgeReady,
        RelayFallback,
        SessionEnd,
        ConnectReject,
        ConnectCooldown,
        Disconnected,  // socket lost; caller should reconnect
    };
    Type type = Type::None;
    IncomingConnectEvent incoming;
    ConnectAuthEvent auth;
    BridgeReadyEvent bridge;
    RelayFallbackEvent fallback;
    SessionEndEvent end;
    ConnectRejectEvent reject;
};

class SignalingClient {
   public:
    struct Config {
        std::string url = "wss://api.osmiumremote.org";
        std::string deviceId;  // 9-digit numeric; generated when empty
        std::string deviceName = "Osmium Linux Host";
        std::string deviceSecret;  // >= 16 chars; generated when empty
        std::string ltoken;        // optional account login token
        std::string clientVersion = "1.3.0.0";
        std::string osName;
        bool allowRemote = true;
    };

    explicit SignalingClient(Config config);
    ~SignalingClient();
    SignalingClient(const SignalingClient&) = delete;
    SignalingClient& operator=(const SignalingClient&) = delete;

    // Osmium device ids are 9-digit numeric (see device_identity.dart).
    static std::string GenerateDeviceId();

    // Connects the WebSocket, sends register and waits for registered.
    bool ConnectAndRegister(int timeoutMs = 8000);
    bool IsConnected() const;
    void Close();

    // Drives the socket: keeps the 10s ping heartbeat and turns server
    // messages into typed events. Unknown/auxiliary messages are skipped.
    // Returns false once the connection dropped (event = Disconnected).
    bool Poll(SignalEvent& out, int timeoutMs);

    // ---- host-side sends (field names per signaling_client.dart) ----
    // connect_challenge always advertises boundAuth (upstream 730ee7a/b3da7ce
    // host behavior); the client answers connect_auth with either the raw or
    // the bound tag depending on the negotiated flag.
    bool SendConnectChallenge(const std::string& sessionId,
                              const std::string& targetClientDeviceId,
                              const std::string& hostPublicKeyB64,
                              const std::string& hostChallengeNonceB64,
                              bool enableEncryption);
    bool SendConnectAuthVerified(const std::string& sessionId,
                                 const std::string& targetClientDeviceId,
                                 const std::string& candidatesJson,
                                 const std::string& audioCandidatesJson,
                                 bool independentAudio);
    bool SendBridgeCandidates(const std::string& sessionId,
                              const std::string& candidatesJson,
                              const std::string& audioCandidatesJson,
                              bool independentAudio);
    bool SendConnectReject(const std::string& sessionId,
                           const std::string& targetClientDeviceId,
                           const std::string& code, const std::string& reason);
    bool SendSessionEnd(const std::string& sessionId, const std::string& targetDeviceId,
                        const std::string& reason, bool failed);
    bool SendRelayFallback(const std::string& sessionId);
    bool SendRaw(const std::string& json);

    // STUN endpoint advertised by the server on registered / per-session.
    std::string advertisedStunHost() const { return stunHost_; }
    int advertisedStunPort() const { return stunPort_; }
    const std::string& deviceId() const { return config_.deviceId; }
    const std::string& deviceSecret() const { return config_.deviceSecret; }
    const std::string& serverUrl() const { return config_.url; }

   private:
    bool SendRegister();
    bool HandleMessage(const std::string& text, SignalEvent& out);

    Config config_;
    WebSocketClient ws_;
    bool registered_ = false;
    uint64_t lastRxMs_ = 0;
    uint64_t lastPingMs_ = 0;
    std::string stunHost_;
    int stunPort_ = 0;
};

// Small text helpers shared with the daemon (base64 of raw key/tag bytes).
std::string Base64Encode(const std::vector<uint8_t>& bytes);
bool Base64Decode(const std::string& text, std::vector<uint8_t>& out);

// Normalized "AUTH_TAG" comparison, constant time (host_session_controller
// Dart _validTag semantics: 44-char base64 of 32 bytes, XOR-accumulate).
bool ValidAuthTag(const std::string& encodedTag, const uint8_t expected32[32]);

// Upstream P2PCoordinator.BindSignalingAuthTag (b3da7ce):
// HMAC-SHA256(key=aesKey32, msg="OSM1-CONNECT-AUTH-V2" || tag32). Inline so
// both the engine (LinuxHost.cpp FFI) and the daemon can use it without
// extra link dependencies.
inline void BindSignalingAuthTag(const uint8_t aesKey32[32], const uint8_t tag32[32],
                                 uint8_t out32[32]) {
    static constexpr char kLabel[] = "OSM1-CONNECT-AUTH-V2";
    uint8_t input[sizeof(kLabel) - 1 + 32];
    std::memcpy(input, kLabel, sizeof(kLabel) - 1);
    std::memcpy(input + sizeof(kLabel) - 1, tag32, 32);
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info ||
        mbedtls_md_hmac(info, aesKey32, 32, input, sizeof(input), out32) != 0) {
        std::memset(out32, 0, 32);
    }
    std::memset(input, 0, sizeof(input));
}

}  // namespace linux_host
}  // namespace osmium
