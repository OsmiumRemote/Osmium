// LinuxHost.cpp — Linux host port of AppleHost.mm (1782-line macOS host).
//
// The session loop is transplanted section by section from
// mac/macos/engine/AppleHost.mm:
//   * auth handshake   — StartHostInternal / ReplyAuth / SameTag (retry path)
//   * capture thread   — LinuxCapture (BGRA CPU frames) -> LinuxEncoder
//     (AnnexB) -> VideoChunkHeader chunking + MobileTransport::SendEncrypted
//   * receive thread   — MobileTransport::ReceiveEncrypted -> Process() ->
//     LinuxInput (/dev/uinput injection) + control packets
//   * session state    — status codes, action-seq dedup, InputStateSync,
//     aux queue, gamepad report queue, ping/pong telemetry
//
// Transport and crypto are the portable mobile/.../MobileTransport +
// MobileCrypto (identical to AppleHost.mm), which is what keeps the Linux host
// wire-compatible with every existing Osmium client.
//
// Deliberate MVP simplifications vs AppleHost.mm (all marked TODO in place):
//   * NACK/keyframe repair answers with a fresh IDR instead of caching the
//     last keyframe chunks for selective retransmit.
//   * System-audio capture/encode is wired (LinuxAudio: PulseAudio monitor ->
//     Opus, sent over the attached audio transport with the AppleHost.mm
//     AttachHostAudio fallback semantics); mic playback is not wired yet,
//     AudioPing / AudioControl / AudioPong are handled, ClientMicAudioFrame
//     is dropped.
//   * Text-focus tracking (AT-SPI2), cursor-shape reporting, screen-lock
//     detection, privacy screen and multi-display enumeration are stubs.

#include "LinuxHost.h"

#include "LinuxAudio.h"
#include "LinuxCapture.h"
#include "LinuxEncoder.h"
#include "LinuxInput.h"
#include "MobileCrypto.h"
#include "MobileTransport.h"
#include "OsmiumProtocol.h"
#include "SignalingClient.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace osmium::mobile;
namespace proto = osmium::proto;

namespace {

using osmium::linux_host::CapturedFrame;
using osmium::linux_host::DisplayRect;
using osmium::linux_host::EncodedPacket;
using osmium::linux_host::LinuxAudio;
using osmium::linux_host::LinuxAudioPlayback;
using osmium::linux_host::LinuxCapture;
using osmium::linux_host::LinuxEncoder;
using osmium::linux_host::LinuxInput;
using Type = proto::AppPacketType;

void LogInfo(const char* fmt, ...) {
    std::fprintf(stderr, "[osmium-linux-host] ");
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

void LogWarn(const char* fmt, ...) {
    std::fprintf(stderr, "[osmium-linux-host] WARN: ");
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

// mbedtls_platform_zeroize equivalent without pulling the mbedtls headers into
// this translation unit (auth tags must not linger in freed heap).
void SecureZero(void* p, size_t n) {
    volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
    while (n--) *v++ = 0;
}

bool SameTag(const uint8_t* a, const uint8_t* b) {
    unsigned diff = 0;
    for (size_t i = 0; i < 32; ++i) diff |= a[i] ^ b[i];
    return diff == 0;
}

// Byte-for-byte copy of AppleHost.mm::ReplyAuth — the capability flags and the
// duplicate send on non-relay routes are part of the observed wire behavior.
void ReplyAuth(MobileTransport& t, bool accept) {
    proto::AuthResponsePayload response{};
    response.hdr.flags = accept
        ? (proto::kPeerCapInputStateSync | proto::kPeerCapP2pUpgrade | proto::kPeerCapAdaptiveRoute)
        : 0;
    response.accepted = accept;
    response.errorCode = accept ? 0 : 403;
    std::strncpy(response.message, accept ? "Authenticated" : "Invalid remote access code",
                 sizeof(response.message) - 1);
    t.SendEncrypted(Type::AuthResponse, &response, sizeof(response));
    if (accept && t.GetRoute() != static_cast<int>(TransportRoute::CloudRelay)) {
        t.SendEncrypted(Type::AuthResponse, &response, sizeof(response));
    }
}

// settings[8] block shared with OsmiumMac_StartHostConfigured.
struct CaptureConfig {
    int displayIndex, maxWidth, maxHeight, maxFps, maxBitrate, codec, encoder, udpVideoMtu;
};

struct Host {
    MobileTransport& transport;
    const bool viewOnly;
    bool OnRelay() const {
        return transport.GetRoute() == static_cast<int>(TransportRoute::CloudRelay);
    }

    const CaptureConfig config;
    const bool allowCursor;
    const bool captureAudio;
    const bool micPlayback;
    const bool privacyScreenAllowed;
    const int audioChannels;  // 1 = mono, 2 = stereo (bit7..8 free later)
    const bool hdr;      // bit5 = HDR 10-bit
    const bool yuv444;   // bit6 = YUV 4:4:4

    std::mutex stateMutex;  // guards profile against the capture thread
    proto::AuthRequestPayload profile;

    // Display model (MVP): the primary output only. TODO(phase 2): enumerate
    // RandR/Wayland outputs (connector names for LinuxCapture::Init) so
    // ControlSwitchDisplay can actually switch.
    std::string connector;  // empty = primary
    int activeDisplay = 0;

    std::atomic<bool> reconfigure{false};
    std::atomic<bool> stop{false};
    std::atomic<int32_t> status{0};  // 0 starting, 1 streaming, -1 ended, -2 error
    std::atomic<bool> forceKey{true};
    std::atomic<MobileTransport*> audioTransport{nullptr};
    std::atomic<int> audioBitrate{128};
    std::atomic<bool> audioMuted{false};
    std::atomic<uint32_t> audioSeq{0};
    std::atomic<uint64_t> lastPeerFeedbackMs{0};
    std::atomic<uint8_t> lastPeerLossSteps{0};
    std::atomic<uint32_t> rumbleSequence{0};

    bool trackTextFocus = false;  // receive thread only
    uint64_t lastFocusCheck = 0;
    uint16_t focusSerial = 0;
    bool showCursor;
    bool hostHdrEnabled = false;  // HDR is phase 2 on Linux (HEVC Main10)
    uint16_t lastAction = 0;
    uint16_t lastVirtualAudioAction = 0;
    uint64_t lastKeyRequest = 0;

    LinuxInput input;
    LinuxAudioPlayback micPlayer;  // client-mic playback (VirtualMic parity)
    LinuxCapture capture;
    LinuxEncoder encoder;
    LinuxAudio audio;

    std::mutex frameMutex;  // serializes video chunk sends
    std::mutex auxMutex;
    std::deque<std::vector<uint8_t>> auxPackets;
    std::mutex gamepadMutex;
    std::array<std::vector<uint8_t>, 4> gamepadReports;

    std::thread worker;     // capture + encode + send (AppleHost worker)
    std::thread recvThread; // receive + input injection

    // Capture-thread-only encoder/rate state (mirrors AppleHost's fields).
    uint32_t frame = 0;
    int width = 0, height = 0, fps = 0, bitrate = 0;
    int codecId = static_cast<int>(proto::VideoCodecId::H264);
    bool encoderUsesRelay = false;
    int routeAtEncode = 0;
    int pathBitrate = 0;
    uint64_t lastBitrateChange = 0;
    bool rampDirectBitrate = false;

    static constexpr size_t auxCapacity = 2048;

    Host(MobileTransport& t, bool view, bool cursor, bool audio, bool mic,
         bool privacy, bool hdr, bool yuv444, int audioCh,
         const proto::AuthRequestPayload& p, CaptureConfig limits)
        : transport(t), viewOnly(view), config(limits), allowCursor(cursor),
          captureAudio(audio), micPlayback(mic), privacyScreenAllowed(privacy),
          audioChannels(audioCh), hdr(hdr), yuv444(yuv444), profile(p),
          showCursor(cursor) {
        // uinput FF_RUMBLE uploads from host-side games travel back to the
        // client as HostGamepadRumblePayload (AppleHost.mm gamepad parity).
        input.SetRumbleSink([this](uint8_t index, uint8_t left, uint8_t right) {
            proto::HostGamepadRumblePayload rumble{};
            rumble.sequence = rumbleSequence.fetch_add(1) + 1;
            rumble.controllerIndex = index;
            rumble.leftMotor = left;
            rumble.rightMotor = right;
            transport.SendEncrypted(Type::HostGamepadRumble, &rumble, sizeof(rumble));
        });
    }

    ~Host() {
        stop.store(true);
        if (worker.joinable()) worker.join();
        if (recvThread.joinable()) recvThread.join();
        SecureZero(profile.authTag, sizeof(profile.authTag));
    }

    bool Stopping() const { return stop.load() || transport.IsHostCancelled(); }

    void Run();
    void RecvLoop();
    void RunCapture();
    bool SetupEncoder();
    void ResetEncoder();
    void OnFrame(const CapturedFrame& frameData);
    void SendFrame(const EncodedPacket& pkt);
    void Process(const std::vector<uint8_t>& packet);
    void ProcessAudio(MobileTransport& channel, const std::vector<uint8_t>& packet);
    void SendStatus();
    void SendTextFocus();
    void Gamepad(const proto::InputGamepadPayload& gamepad);
};

void Host::Run() {
    input.Init("host");
    recvThread = std::thread([this] { RecvLoop(); });
    // System audio: PulseAudio monitor capture -> Opus 20 ms frames. Wire
    // packing below is the OsmiumEngine.cpp HostAudioCapture callback body
    // (AudioFrameHeader + primary payload [+ RED copy of the previous frame]),
    // sent over the attached audio transport when connected and otherwise over
    // the main transport — the AppleHost.mm::OnAudioSample fallback policy.
    if (micPlayback && !viewOnly) {
        if (!micPlayer.Start()) {
            LogWarn("client-mic playback unavailable (PulseAudio sink?)");
        }
    }
    if (captureAudio) {
        audio.SetOutputChannels(audioChannels);
        audio.SetTargetBitrateKbps(audioBitrate.load());
        audio.SetPaused(audioMuted.load());
        audio.Start([this](const uint8_t* opusData, int bytes, int sampleCount,
                           uint64_t captureTimeUs, uint8_t audioFlags,
                           const uint8_t* prevOpusData, int prevBytes) {
            if (Stopping() || bytes <= 0 || bytes > 1350) return;
            MobileTransport* audioTx = audioTransport.load();
            MobileTransport* channel = (audioTx && audioTx->IsConnected()) ? audioTx : &transport;
            if (!channel->IsConnected()) return;
            const int safeRedBytes =
                (prevOpusData && prevBytes > 0 && (bytes + prevBytes) <= 1350) ? prevBytes : 0;
            uint8_t pkt[sizeof(proto::AudioFrameHeader) + 1400];
            auto* hdr = reinterpret_cast<proto::AudioFrameHeader*>(pkt);
            std::memset(hdr, 0, sizeof(*hdr));
            hdr->hdr.flags = safeRedBytes > 0
                ? audioFlags
                : static_cast<uint8_t>(audioFlags & ~proto::kAudioFlagHasPrevRedundant);
            hdr->sequence = audioSeq.fetch_add(1, std::memory_order_relaxed);
            hdr->captureTimeUs = captureTimeUs;
            hdr->sampleRate = 48000;
            hdr->channels = static_cast<uint8_t>(audioChannels);
            hdr->codecFlags = proto::kAudioCodecFlagOpusAudioMode;
            hdr->sampleCount = static_cast<uint16_t>(sampleCount);
            hdr->payloadBytes = static_cast<uint16_t>(bytes);
            hdr->redundantBytes = static_cast<uint16_t>(safeRedBytes);
            std::memcpy(pkt + sizeof(proto::AudioFrameHeader), opusData,
                        static_cast<size_t>(bytes));
            if (safeRedBytes > 0) {
                std::memcpy(pkt + sizeof(proto::AudioFrameHeader) + static_cast<size_t>(bytes),
                            prevOpusData, static_cast<size_t>(safeRedBytes));
            }
            channel->SendEncrypted(Type::AudioFrame, pkt,
                                   sizeof(proto::AudioFrameHeader) + static_cast<size_t>(bytes) +
                                       static_cast<size_t>(safeRedBytes));
        });
    }
    do {
        reconfigure.store(false);
        RunCapture();
    } while (reconfigure.load() && !Stopping());
    audio.RequestStop();
    audio.Stop();
    micPlayer.Stop();
    stop.store(true);
    if (recvThread.joinable()) recvThread.join();
    // Never leave a key or button stuck down across a session boundary.
    input.ReleaseAll();
    if (status.load() != -2) status.store(status.load() == 0 ? -2 : -1);
}

void Host::RecvLoop() {
    auto lastRx = MobileTransport::NowMillis();
    auto nextStatus = lastRx;
    std::vector<uint8_t> packet;
    while (!Stopping()) {
        // 25 ms poll matches AppleHost.mm's receive cadence; the idle timeout
        // (35 s relay / 15 s direct) is the same session-liveness rule.
        const int received = transport.ReceiveEncrypted(packet, 25);
        const auto now = MobileTransport::NowMillis();
        if (Stopping() || received < 0 || now - lastRx >= (OnRelay() ? 35000 : 15000)) break;
        if (received > 0) {
            lastRx = now;
            Process(packet);
        }
        if (auto* audio = audioTransport.load()) {
            for (int i = 0; i < 8; ++i) {
                if (audio->ReceiveEncrypted(packet, 0) != 1) break;
                ProcessAudio(*audio, packet);
            }
        }
        if (trackTextFocus && now - lastFocusCheck >= 300) {
            lastFocusCheck = now;
            SendTextFocus();
        }
        if (now >= nextStatus) {
            SendStatus();
            nextStatus = now + 2000;
        }
    }
    stop.store(true);
}

void Host::RunCapture() {
    // LinuxCapture::Init(nullptr) selects the primary output (Mutter
    // connector). TODO(phase 2): per-display connectors via enumeration.
    if (!capture.Init(nullptr, config.displayIndex)) {
        if (!Stopping()) status.store(-2);
        return;
    }
    if (!SetupEncoder()) {
        ResetEncoder();
        capture.Shutdown();
        if (!Stopping()) status.store(-2);
        return;
    }
    if (!capture.Start(width, height, fps)) {
        LogWarn("capture start failed (%dx%d@%d)", width, height, fps);
        ResetEncoder();
        capture.Shutdown();
        if (!Stopping()) status.store(-2);
        return;
    }
    LogInfo("capture running %dx%d@%dfps %dkbps codec=%d route=%d", width, height, fps,
            pathBitrate, codecId, transport.GetRoute());
    while (!Stopping() && !reconfigure.load()) {
        CapturedFrame frameData;
        if (capture.CaptureNextFrame(&frameData, 25)) {
            OnFrame(frameData);
        }
        // A route change (relay <-> direct) reconfigures the encoder caps,
        // exactly like AppleHost.mm's OnRelay() != encoderUsesRelay check.
        if (OnRelay() != encoderUsesRelay) {
            reconfigure.store(true);
            break;
        }
    }
    capture.Stop();
    capture.Shutdown();
    ResetEncoder();
}

bool Host::SetupEncoder() {
    std::lock_guard<std::mutex> lock(stateMutex);
    const auto cap = [](int setting, int minimum, int maximum) {
        return setting > 0 ? std::clamp(setting, minimum, maximum) : maximum;
    };
    const int route = transport.GetRoute();
    const bool relay = route == static_cast<int>(TransportRoute::CloudRelay);
    encoderUsesRelay = relay;
    const auto maxWidth = cap(config.maxWidth, 320, relay ? 1920 : 3840);
    const auto maxHeight = cap(config.maxHeight, 240, relay ? 1080 : 2160);
    // Native mode size of the captured output; when the backend only knows it
    // after Start(), fall back to the requested size (the backend letterboxes).
    int nativeW = capture.width();
    int nativeH = capture.height();
    if (nativeW <= 1 || nativeH <= 1) {
        nativeW = cap(profile.desiredWidth, 320, maxWidth);
        nativeH = cap(profile.desiredHeight, 240, maxHeight);
    }
    const double scale = std::min({1.0,
        static_cast<double>(cap(profile.desiredWidth, 320, maxWidth)) / nativeW,
        static_cast<double>(cap(profile.desiredHeight, 240, maxHeight)) / nativeH});
    width = std::max(2, static_cast<int>(nativeW * scale) & ~1);
    height = std::max(2, static_cast<int>(nativeH * scale) & ~1);
    fps = cap(profile.desiredFps > 0 ? profile.desiredFps : 60, 10,
              cap(config.maxFps, 10, relay ? 60 : 120));
    bitrate = cap(profile.desiredBitrateKbps > 0 ? profile.desiredBitrateKbps : 6000, 1000,
                  cap(config.maxBitrate, 1000, relay ? 8000 : 60000));

    // Route-aware bitrate ramp, mirroring AppleHost.mm::SetupEncoder. TODO(live
    // bitrate): LinuxEncoder applies bitrate at Init only; the ramp target is
    // tracked here and re-applied on the next reconfigure.
    if (routeAtEncode != route) {
        rampDirectBitrate =
            routeAtEncode != 0 && !relay && route != static_cast<int>(TransportRoute::LanIPv4);
        routeAtEncode = route;
        pathBitrate = rampDirectBitrate ? std::min(bitrate, 500) : bitrate;
        lastBitrateChange = MobileTransport::NowMillis();
    } else {
        pathBitrate = rampDirectBitrate ? std::min(pathBitrate, bitrate) : bitrate;
    }

    // Codec preference mirrors AppleHost.mm (HEVC for HDR or explicit
    // preference); Linux additionally honors AV1 since LinuxEncoder supports
    // it, with a downgrade chain to guarantee a picture.
    const bool wantHdr = hdr || (profile.enableHdr != 0 && hostHdrEnabled);
    const auto preferred = profile.codecPreference > 0 ? profile.codecPreference : config.codec;
    int codec = static_cast<int>(proto::VideoCodecId::H264);
    if (wantHdr || preferred == static_cast<int>(proto::VideoCodecId::HEVC)) {
        codec = static_cast<int>(proto::VideoCodecId::HEVC);
    } else if (preferred == static_cast<int>(proto::VideoCodecId::AV1)) {
        codec = static_cast<int>(proto::VideoCodecId::AV1);
    }

    LinuxEncoder::Config ec;
    ec.width = width;
    ec.height = height;
    ec.fps = fps;
    ec.bitrate_kbps = pathBitrate;
    ec.hdr = wantHdr;
    ec.yuv444 = yuv444;
    ec.encoder = config.encoder;  // 0=auto 1=hardware 2=software (Windows HardwarePreference)

    int tried = -1;
    bool ok = false;
    const int chain[3] = {codec, static_cast<int>(proto::VideoCodecId::HEVC),
                          static_cast<int>(proto::VideoCodecId::H264)};
    for (int candidate : chain) {
        if (candidate == tried) continue;
        tried = candidate;
        ec.codec = candidate;
        if (encoder.Init(ec)) {
            codecId = candidate;
            ok = true;
            break;
        }
    }
    if (!ok) {
        LogWarn("no usable video encoder (tried codec=%d)", codec);
        return false;
    }

    forceKey.store(true);
    // Absolute input maps over the captured output; when display enumeration
    // lands this becomes the per-display rect (multi-monitor TODO).
    input.SetTargetDisplayRect(DisplayRect{0, 0, nativeW, nativeH});
    input.SetDesktopSize(nativeW, nativeH);
    return true;
}

void Host::ResetEncoder() {
    encoder.Shutdown();
    forceKey.store(true);
}

void Host::OnFrame(const CapturedFrame& frameData) {
    if (Stopping()) return;
    const int route = transport.GetRoute();
    const bool relay = route == static_cast<int>(TransportRoute::CloudRelay);
    if (relay != encoderUsesRelay) return;  // capture restarts with the new path's limits
    const auto now = MobileTransport::NowMillis();
    int target = pathBitrate;
    if (route != routeAtEncode) {
        rampDirectBitrate = !relay && route != static_cast<int>(TransportRoute::LanIPv4);
        target = rampDirectBitrate ? std::min(bitrate, 500) : bitrate;
        routeAtEncode = route;
        lastBitrateChange = now;
        forceKey.store(true);
    } else if (rampDirectBitrate && now - lastBitrateChange >= 1000 &&
               now - lastPeerFeedbackMs.load() <= 1000) {
        const auto loss = lastPeerLossSteps.load();
        if (loss >= 25) {
            target = std::max(500, pathBitrate * 3 / 4);
        } else if (loss <= 10) {
            target = std::min(bitrate, pathBitrate + pathBitrate / 4);
        }
        lastBitrateChange = now;
    }
    if (target != pathBitrate) {
        pathBitrate = target;
        // TODO(linux): no live-bitrate setter on LinuxEncoder yet; the target
        // is applied at the next SetupEncoder().
    }
    if (forceKey.exchange(false)) {
        encoder.RequestIdr();  // capture thread owns the encoder (thread-safe)
    }
    std::vector<EncodedPacket> packets;
    if (!encoder.Encode(frameData, &packets)) {
        LogWarn("encoder failure; stopping session");
        status.store(-2);
        stop.store(true);
        return;
    }
    for (const auto& pkt : packets) SendFrame(pkt);
}

// VideoChunk chunking, byte-for-byte the AppleHost.mm::SendFrame policy
// (relay vs WAN payload sizes, udpVideoMtu cap, chunk count guard, pacing),
// over LinuxEncoder's AnnexB output instead of the AVCC->AnnexB conversion.
void Host::SendFrame(const EncodedPacket& pkt) {
    std::lock_guard<std::mutex> lock(frameMutex);
    if (Stopping()) return;
    const size_t bytes = pkt.annexb.size();
    if (!bytes || bytes > 4 * 1024 * 1024) return;
    const bool keyframe = pkt.keyframe;
    const int route = transport.GetRoute();
    const bool relay = route == static_cast<int>(TransportRoute::CloudRelay);
    if (relay != encoderUsesRelay) return;

    size_t chunkSize = relay ? proto::kMaxRelayVideoChunkPayload : proto::kMaxWanVideoChunkPayload;
    if (!relay && config.udpVideoMtu != 0) {
        constexpr size_t overhead =
            sizeof(proto::EncryptedFrameHeader) + sizeof(proto::VideoChunkHeader) + 48;
        const size_t mtu = std::clamp(config.udpVideoMtu, 1000, 1280);
        chunkSize = std::min(chunkSize, mtu - overhead);
    }
    const size_t chunks = (bytes + chunkSize - 1) / chunkSize;
    // One relay frame must fit in the send queue without evicting itself.
    if (chunks > (relay ? 96u : 8192u)) {
        forceKey.store(true);
        return;
    }
    std::vector<uint8_t> packet(sizeof(proto::VideoChunkHeader) + chunkSize);
    auto* hdr = reinterpret_cast<proto::VideoChunkHeader*>(packet.data());
    hdr->frameId = ++frame;
    hdr->totalChunks = static_cast<uint16_t>(chunks);
    hdr->codecId = static_cast<uint8_t>(codecId);
    hdr->isKeyFrame = keyframe ? 1 : 0;
    hdr->width = static_cast<uint16_t>(width);
    hdr->height = static_cast<uint16_t>(height);
    hdr->colorFlags = static_cast<uint8_t>((hdr ? proto::kVideoFlagHdr : 0) |
                                           (yuv444 ? proto::kVideoFlagYuv444 : 0));
    hdr->captureTimeUs = pkt.pts_us > 0 ? static_cast<uint64_t>(pkt.pts_us)
                                        : MobileTransport::NowMicros();
    for (size_t i = 0; i < chunks && !Stopping(); ++i) {
        if (transport.GetRoute() != route) {
            forceKey.store(true);
            return;
        }
        hdr->chunkIndex = static_cast<uint16_t>(i);
        const size_t offset = i * chunkSize;
        const size_t len = std::min(chunkSize, bytes - offset);
        std::memcpy(packet.data() + sizeof(*hdr), pkt.annexb.data() + offset, len);
        if (!transport.SendEncrypted(Type::VideoChunk, packet.data(), sizeof(*hdr) + len) &&
            keyframe) {
            forceKey.store(true);
        }
        if (!relay && i % 8 == 7 && i + 1 < chunks) {
            std::this_thread::sleep_for(std::chrono::microseconds(350));
        }
    }
    int32_t starting = 0;
    status.compare_exchange_strong(starting, 1);
}

void Host::ProcessAudio(MobileTransport& channel, const std::vector<uint8_t>& packet) {
    if (packet.size() < sizeof(proto::AppPacketHeader)) return;
    const auto type = static_cast<Type>(packet[0]);
    if (type == Type::AudioPing && packet.size() == sizeof(proto::AudioPingPongPayload)) {
        auto pong = *reinterpret_cast<const proto::AudioPingPongPayload*>(packet.data());
        pong.hostTimeUs = MobileTransport::NowMicros();
        channel.SendEncrypted(Type::AudioPong, &pong, sizeof(pong));
    } else if (type == Type::AudioControl && packet.size() == sizeof(proto::AudioControlPayload)) {
        const auto* control = reinterpret_cast<const proto::AudioControlPayload*>(packet.data());
        audioMuted.store(control->muted != 0);
        // Quality preset wins when the client sends one (OsmiumEngine.cpp):
        // 0 = auto, 1 = 128, 2 = 192, 3 = 256 kbps; otherwise honour the
        // explicit target bitrate.
        switch (control->qualityPreset) {
            case 1:
                audioBitrate.store(128);
                break;
            case 2:
                audioBitrate.store(192);
                break;
            case 3:
                audioBitrate.store(256);
                break;
            default:
                if (control->targetBitrateKbps) {
                    audioBitrate.store(std::clamp<int>(control->targetBitrateKbps, 32, 320));
                }
                break;
        }
        // Apply to the running capture (HostAudioCapture semantics): pause +
        // stream-state reset on mute, dynamic Opus bitrate otherwise.
        audio.SetPaused(audioMuted.load());
        audio.SetTargetBitrateKbps(audioBitrate.load());
    } else if (!viewOnly && type == Type::ClientMicAudioFrame &&
               packet.size() >= sizeof(proto::AudioFrameHeader)) {
        // Windows VirtualMic parity: decode the peer's mic Opus and render it
        // to the local sink so people around the host hear the remote user.
        if (!micPlayback) return;
        const auto* hdr = reinterpret_cast<const proto::AudioFrameHeader*>(packet.data());
        const size_t payload = std::min<size_t>(hdr->payloadBytes,
                                                packet.size() - sizeof(*hdr));
        if (payload > 0) micPlayer.Play(packet.data() + sizeof(*hdr),
                                        static_cast<int>(payload));
    }
}

// Host status JSON — same key set as AppleHost.mm::SendStatus so the shared
// Flutter host-status parser keeps working unchanged.
void Host::SendStatus() {
    const int nativeW = capture.width() > 1 ? capture.width() : width;
    const int nativeH = capture.height() > 1 ? capture.height() : height;
    const bool micPlaybackActive = !viewOnly && captureAudio && transport.IsConnected();
    char buf[1536];
    const int n = std::snprintf(
        buf, sizeof(buf),
        "{\"platform\":\"linux\",\"inputAllowed\":%s,\"activeDisplayIndex\":%d,"
        "\"nativeWidth\":%d,\"nativeHeight\":%d,\"streamWidth\":%d,\"streamHeight\":%d,"
        "\"fps\":%d,\"transportRoute\":%d,\"bitrateKbps\":%d,"
        "\"displays\":[{\"index\":%d,\"width\":%d,\"height\":%d,\"refreshRate\":60,"
        "\"isPrimary\":true}],"
        "\"extendedDisplay\":false,\"hostHdrEnabled\":%s,\"hdr\":%s,"
        "\"micPlayback\":%s,\"speakerMuteSupported\":false,\"virtualSpeakerActive\":false,"
        "\"allowPrivacyScreen\":%s,\"privacyScreenActive\":%s,\"screenLocked\":false}",
        viewOnly ? "false" : "true", activeDisplay, nativeW, nativeH, width, height, fps,
        transport.GetRoute(), bitrate, activeDisplay, nativeW, nativeH,
        micPlaybackActive ? "true" : "false",
        hdr ? "true" : "false", hdr ? "true" : "false",
        privacyScreenAllowed ? "true" : "false",
        privacyScreenAllowed ? "true" : "false");
    if (n <= 0) return;
    std::vector<uint8_t> packet(sizeof(proto::AppPacketHeader) + static_cast<size_t>(n));
    std::memcpy(packet.data() + sizeof(proto::AppPacketHeader), buf, static_cast<size_t>(n));
    transport.SendEncrypted(Type::HostStatusJson, packet.data(), packet.size());
}

void Host::SendTextFocus() {
    proto::HostTextFocusPayload packet{};
    // TODO(phase 2): AT-SPI2 focused-text tracking + editable rect (the
    // Windows HostTextFocus / macOS AX equivalent). MVP reports "no text
    // field focused" so clients fall back to their own input method UI.
    packet.active = 0;
    packet.serial = focusSerial;
    transport.SendEncrypted(Type::HostTextFocus, &packet, sizeof(packet));
}

// Queue gamepad reports for OsmiumLinux_PollHostGamepad — identical 14-byte
// report layout to AppleHost.mm::Gamepad so shared shell code works.
void Host::Gamepad(const proto::InputGamepadPayload& gamepad) {
    const auto index = gamepad.controllerIndex;
    if (index >= gamepadReports.size()) return;
    std::lock_guard lock(gamepadMutex);
    auto& pending = gamepadReports[index];
    if (!gamepad.connected) {
        pending = {index};
        return;
    }
    constexpr uint16_t buttons[] = {0x1000, 0x2000, 0x4000, 0x8000, 0x100, 0x200,
                                    0x20,   0x10,   0x400,  0x40,   0x80};
    uint16_t mapped = 0;
    for (size_t i = 0; i < std::size(buttons); ++i) {
        if (gamepad.buttonsMask & buttons[i]) mapped |= 1u << i;
    }
    const int x = !!(gamepad.buttonsMask & 8) - !!(gamepad.buttonsMask & 4);
    const int y = !!(gamepad.buttonsMask & 2) - !!(gamepad.buttonsMask & 1);
    constexpr uint8_t hats[3][3] = {{7, 0, 1}, {6, 8, 2}, {5, 4, 3}};
    std::array<uint8_t, 13> report{static_cast<uint8_t>(mapped),
                                   static_cast<uint8_t>(mapped >> 8), hats[y + 1][x + 1]};
    const int16_t axes[] = {gamepad.leftThumbX, gamepad.leftThumbY, gamepad.rightThumbX,
                            gamepad.rightThumbY};
    for (size_t i = 0; i < std::size(axes); ++i) {
        const auto value = static_cast<uint16_t>(axes[i]);
        report[3 + i * 2] = static_cast<uint8_t>(value);
        report[4 + i * 2] = static_cast<uint8_t>(value >> 8);
    }
    report[11] = gamepad.leftTrigger;
    report[12] = gamepad.rightTrigger;
    pending = {index};
    pending.insert(pending.end(), report.begin(), report.end());
}

// Protocol dispatch — transplanted from AppleHost.mm::Process in the same
// order so ordering quirks (audio first, pre-viewOnly control packets, action
// sequence dedup) stay identical.
void Host::Process(const std::vector<uint8_t>& packet) {
    if (packet.size() < sizeof(proto::AppPacketHeader)) return;
    const auto* data = packet.data();
    const auto* hdr = reinterpret_cast<const proto::AppPacketHeader*>(data);
    const auto type = static_cast<Type>(hdr->type);
    const size_t len = packet.size();

    if (type == Type::AudioPing || type == Type::AudioControl || type == Type::ClientMicAudioFrame) {
        ProcessAudio(transport, packet);
        return;
    }
    if (type == Type::AuthRequest && len == sizeof(proto::AuthRequestPayload)) {
        auto* retry = reinterpret_cast<const proto::AuthRequestPayload*>(data);
        if (SameTag(retry->authTag, profile.authTag)) ReplyAuth(transport, true);
    } else if (type == Type::Disconnect) {
        stop.store(true);
    } else if (type == Type::Ping && len == sizeof(proto::PingPongPayload)) {
        auto pong = *reinterpret_cast<const proto::PingPongPayload*>(data);
        if (!OnRelay() && (pong.hdr.flags & proto::kPingFlagHasTelemetry) != 0) {
            lastPeerLossSteps.store((pong.hdr.flags >> 1) & 0x3FU);
            lastPeerFeedbackMs.store(MobileTransport::NowMillis());
        }
        pong.hostTimeUs = MobileTransport::NowMicros();
        transport.SendEncrypted(Type::Pong, &pong, sizeof(pong));
    } else if (type == Type::ControlSwitchDisplay &&
               len == sizeof(proto::ControlSwitchDisplayPayload)) {
        const int index = reinterpret_cast<const proto::ControlSwitchDisplayPayload*>(data)->displayIndex;
        // MVP: primary output only; real switching waits for display
        // enumeration (RandR/Wayland) — see RunCapture().
        if (index >= 0 && index != activeDisplay) {
            LogWarn("display switch to %d ignored (multi-display is phase 2)", index);
        }
    } else if (type == Type::ControlVideoParams &&
               len == sizeof(proto::ControlVideoParamsPayload)) {
        const auto* params = reinterpret_cast<const proto::ControlVideoParamsPayload*>(data);
        std::lock_guard<std::mutex> lock(stateMutex);
        const auto w = params->targetWidth >= 0 ? params->targetWidth : profile.desiredWidth;
        const auto h = params->targetHeight >= 0 ? params->targetHeight : profile.desiredHeight;
        const auto f = params->fps > 0 ? params->fps : profile.desiredFps;
        const auto b = params->bitrateKbps > 0 ? params->bitrateKbps : profile.desiredBitrateKbps;
        const auto hdrReq = params->enableHdr != 0 ? 1 : 0;
        const bool hdrChanged = hdrReq != (profile.enableHdr != 0 ? 1 : 0);
        reconfigure.store(w != profile.desiredWidth || h != profile.desiredHeight ||
                          f != profile.desiredFps || b != profile.desiredBitrateKbps ||
                          hdrChanged);
        profile.desiredWidth = w;
        profile.desiredHeight = h;
        profile.desiredFps = f;
        profile.desiredBitrateKbps = b;
        profile.enableHdr = hdrReq;
    } else if (type == Type::ControlTextFocus && !viewOnly &&
               len == sizeof(proto::ControlTextFocusPayload)) {
        trackTextFocus = reinterpret_cast<const proto::ControlTextFocusPayload*>(data)->enabled != 0;
        lastFocusCheck = 0;
        if (!trackTextFocus) SendTextFocus();
    } else if (type == Type::ControlMouseMode && !viewOnly &&
               len == sizeof(proto::ControlMouseModePayload)) {
        const bool visible =
            allowCursor && !reinterpret_cast<const proto::ControlMouseModePayload*>(data)->hideHostCursor;
        // TODO(phase 2): LinuxCapture has no cursor-visibility switch yet
        // (CapturedFrame::cursor_embedded); only track the requested state.
        showCursor = visible;
    } else if (type == Type::AuxData && !viewOnly && len > sizeof(*hdr) &&
               len <= sizeof(*hdr) + auxCapacity) {
        std::lock_guard lock(auxMutex);
        if (auxPackets.size() < 256) auxPackets.emplace_back(packet.begin() + sizeof(*hdr), packet.end());
    } else if (type == Type::VideoIdrRequest || type == Type::VideoKeyChunkNack) {
        const uint64_t now = MobileTransport::NowMillis();
        if (now - lastKeyRequest < 300) return;
        lastKeyRequest = now;
        // Simplified NACK response: force a fresh keyframe instead of caching
        // and retransmitting the missing keyframe chunks. TODO(phase 2): keep
        // the last keyframe chunks and resend only the indices listed in
        // VideoKeyChunkNackPayload (see KeyframeNackSelfTest on Windows).
        forceKey.store(true);
    }
    if (viewOnly || Stopping()) return;

    if (type == Type::ControlVirtualAudio && len == sizeof(proto::ControlVirtualAudioPayload)) {
        if (hdr->flags & proto::kAppFlagHasActionSeq) {
            if (lastVirtualAudioAction != 0 &&
                static_cast<int16_t>(hdr->reserved - lastVirtualAudioAction) <= 0) {
                return;
            }
            lastVirtualAudioAction = hdr->reserved;
        }
        const auto* params = reinterpret_cast<const proto::ControlVirtualAudioPayload*>(data);
        // TODO(phase 2): PulseAudio/PipeWire sink mute ("virtual speaker").
        // MVP records the request so the status reflects intent.
        LogInfo("virtual audio request speaker=%d mic=%d (not implemented)",
                params->virtualSpeakerEnabled != 0, params->virtualMicEnabled != 0);
        SendStatus();
        return;
    }
    if (type == Type::ControlSystemAction && len == sizeof(proto::ControlSystemActionPayload)) {
        const auto action = reinterpret_cast<const proto::ControlSystemActionPayload*>(data)->action;
        if (action == static_cast<int32_t>(proto::SystemActionId::SendCtrlAltDel)) {
            // Ctrl+Alt+Del through uinput: X11 delivers it to the session; on
            // Wayland the compositor decides (GNOME shows its shortcut dialog).
            // TODO(phase 2): logind LockSession / Mutter secure-attention path.
            input.Key(0x11, 0x1D, false, true);   // Left Ctrl
            input.Key(0x12, 0x38, false, true);   // Left Alt
            input.Key(0x2D, 0x53, true, true);    // Delete (extended)
            input.Key(0x2D, 0x53, true, false);
            input.Key(0x12, 0x38, false, false);
            input.Key(0x11, 0x1D, false, false);
        } else if (action == static_cast<int32_t>(proto::SystemActionId::OpenTaskManager)) {
            // TODO(phase 2): spawn gnome-system-monitor / ksysguard.
            LogWarn("system action OpenTaskManager not implemented on Linux yet");
        } else {
            // Privacy screen / driver install actions have no Linux MVP.
            LogWarn("system action %d not implemented on Linux yet", action);
        }
        return;
    }
    if (type == Type::InputStateSync && len == sizeof(proto::InputStateSyncPayload)) {
        auto* sync = reinterpret_cast<const proto::InputStateSyncPayload*>(data);
        if (lastAction != 0 && static_cast<int16_t>(sync->lastActionSeq - lastAction) < 0) return;
        // Release whatever the client no longer holds (stuck-key repair).
        input.SyncHeldKeys(sync->heldKeys);
        input.SyncHeldButtons(sync->mouseButtons);
        return;
    }
    if (type == Type::InputKey || type == Type::InputMouseButton ||
        type == Type::InputMouseWheel || type == Type::InputUnicodeText) {
        if (hdr->flags & proto::kAppFlagHasActionSeq) {
            if (lastAction != 0 && static_cast<int16_t>(hdr->reserved - lastAction) <= 0) return;
            lastAction = hdr->reserved;
        }
    }
    if (type == Type::InputKey && len == sizeof(proto::InputKeyPayload)) {
        auto* key = reinterpret_cast<const proto::InputKeyPayload*>(data);
        input.Key(key->vkCode, key->scanCode, key->isExtended != 0, key->isDown != 0);
    } else if (type == Type::InputGamepad && len == sizeof(proto::InputGamepadPayload)) {
        // Real uinput injection plus the AppleHost.mm report queue that feeds
        // OsmiumLinux_PollHostGamepad for shell-side consumers.
        input.InjectGamepad(data, len);
        Gamepad(*reinterpret_cast<const proto::InputGamepadPayload*>(data));
    } else if (type == Type::InputMouseMove && len == sizeof(proto::InputMouseMovePayload)) {
        auto* move = reinterpret_cast<const proto::InputMouseMovePayload*>(data);
        if (!std::isfinite(move->xOrDeltaX) || !std::isfinite(move->yOrDeltaY)) return;
        if (move->isAbsolute) {
            input.MoveAbsolute(move->xOrDeltaX, move->yOrDeltaY);
        } else {
            input.MoveRelative(move->xOrDeltaX, move->yOrDeltaY);
        }
    } else if (type == Type::InputMouseButton && len == sizeof(proto::InputMouseButtonPayload)) {
        auto* btn = reinterpret_cast<const proto::InputMouseButtonPayload*>(data);
        input.Button(static_cast<int>(btn->button), btn->isDown != 0);
    } else if (type == Type::InputMouseWheel && len == sizeof(proto::InputMouseWheelPayload)) {
        auto* wheel = reinterpret_cast<const proto::InputMouseWheelPayload*>(data);
        input.Wheel(wheel->deltaX, wheel->deltaY);
    } else if (type == Type::InputUnicodeText && len <= sizeof(*hdr) + 4096) {
        input.Text(data + sizeof(*hdr), len - sizeof(*hdr));
    } else if (type == Type::InputTouch && len >= proto::kInputTouchHeaderSize) {
        input.InjectTouch(data, len);  // uinput MT protocol B (10 contacts)
    }
}

// ---------------------------------------------------------------------------
// StartHost pipeline (AppleHost.mm::StartHostInternal, Linux permission checks)
// ---------------------------------------------------------------------------

int32_t StartHostInternal(void* handle, const uint8_t* tag, int32_t flags, int32_t timeout,
                          void** outHost, const int32_t* settings, bool isExtendedDisplay) {
    if (!handle || !tag || !outHost || !settings) return -2;
    if (isExtendedDisplay) {
        // Extended displays are backed by virtual displays (macOS
        // CGVirtualDisplay); Linux has no MVP equivalent — the FFI stubs below
        // report "unsupported".
        return -2;
    }
    const CaptureConfig capture{settings[0], settings[1], settings[2], settings[3],
                                settings[4], settings[5], settings[6], settings[7]};
    *outHost = nullptr;
    const bool viewOnly = (flags & 1) != 0;
    const bool showCursor = (flags & 2) == 0;
    const bool captureAudio = (flags & 4) == 0;
    const bool micWanted = (flags & 16) != 0;  // bit4 = client-mic playback
    const bool privacyWanted = (flags & 8) != 0;  // bit3 = allow privacy screen
    const bool hdrWanted = (flags & 32) != 0;     // bit5 = HDR 10-bit
    const bool yuv444Wanted = (flags & 64) != 0;  // bit6 = YUV 4:4:4
    // Audio channels come from the daemon's --audio-channels (bit7 = mono).
    const int audioChannelsWanted = (flags & 128) != 0 ? 1 : 2;
    auto& transport = *static_cast<MobileTransport*>(handle);
    const auto deadline = MobileTransport::NowMillis() + std::clamp(timeout, 500, 12000);
    std::vector<uint8_t> packet;
    while (!transport.IsHostCancelled() && MobileTransport::NowMillis() < deadline) {
        const int result = transport.ReceiveEncrypted(packet, 25);
        if (result < 0) return 0;
        if (result == 0 || packet.size() != sizeof(proto::AuthRequestPayload) ||
            packet[0] != static_cast<uint8_t>(Type::AuthRequest)) {
            continue;
        }
        auto* req = reinterpret_cast<proto::AuthRequestPayload*>(packet.data());
        const bool matched = SameTag(tag, req->authTag);
        if (!matched) {
            ReplyAuth(transport, false);
            return -1;
        }
        if (transport.IsHostCancelled()) return 0;
        // Linux permission gate, the access()/W_OK analog of the macOS
        // CGPreflightScreenCaptureAccess + accessibility checks: input
        // injection needs /dev/uinput (typically a udev rule or the `input`
        // group); capture permission is validated when LinuxCapture::Init
        // talks to Mutter ScreenCast.
        if (!viewOnly && ::access("/dev/uinput", W_OK) != 0) {
            LogWarn("no write access to /dev/uinput; input injection unavailable");
            return -2;
        }
        try {
            auto host = std::make_unique<Host>(transport, viewOnly, showCursor, captureAudio,
                                               micWanted, privacyWanted, hdrWanted,
                                               yuv444Wanted, audioChannelsWanted, *req,
                                               capture);
            transport.SetPeerCaps(req->hdr.flags);
            SecureZero(req->authTag, sizeof(req->authTag));
            ReplyAuth(transport, true);
            auto* ptr = host.get();
            ptr->worker = std::thread([ptr] { ptr->Run(); });
            *outHost = host.release();
            return 1;
        } catch (...) {
            return -2;
        }
    }
    return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// OsmiumLinux_* FFI (semantic mirror of the OsmiumMac_* set)
// ---------------------------------------------------------------------------

#define EXPORT extern "C" OSMIUM_LINUX_API

EXPORT int32_t OsmiumLinux_DeriveHostMaterial(void* key, const uint8_t* peer, int32_t peerLen,
                                              const uint8_t* token, const uint8_t* nonce,
                                              int32_t nonceLen, const char* code, uint8_t* aes,
                                              uint8_t* tag) {
    return key && peerLen > 0 && nonceLen == 16 &&
        DeriveSessionMaterial(*static_cast<EcdhKeyPair*>(key), peer, peerLen, token, nonce,
                              nonceLen, code, aes, tag, true);
}

EXPORT void OsmiumLinux_SetHostRole(void* transport) {
    static_cast<MobileTransport*>(transport)->SetHostRole();
}

EXPORT int32_t OsmiumLinux_StartHostConfigured(void* handle, const uint8_t* tag, int32_t flags,
                                               int32_t timeout, void** outHost,
                                               const int32_t* settings,
                                               const char* /*wallpaperPath*/) {
    // wallpaperPath is the macOS privacy-screen wallpaper; privacy screen has
    // no Linux MVP, so the argument is accepted and ignored (FFI parity).
    return StartHostInternal(handle, tag, flags, timeout, outHost, settings, false);
}

EXPORT int32_t OsmiumLinux_StartHostExtended(void* handle, const uint8_t* tag, int32_t flags,
                                             int32_t timeout, void** outHost,
                                             const int32_t* settings, const char* wallpaperPath,
                                             uint32_t targetDisplayId) {
    (void)wallpaperPath;
    (void)targetDisplayId;
    return StartHostInternal(handle, tag, flags, timeout, outHost, settings, true);
}

EXPORT int32_t OsmiumLinux_StartHost(void* handle, const uint8_t* tag, int32_t flags,
                                     int32_t timeout, void** outHost) {
    const int32_t defaults[8]{};
    return OsmiumLinux_StartHostConfigured(handle, tag, flags, timeout, outHost, defaults, nullptr);
}

EXPORT int32_t OsmiumLinux_HostStatus(void* host) {
    return host ? static_cast<Host*>(host)->status.load() : -2;
}

EXPORT int32_t OsmiumLinux_SetHostGamepadMapping(void* handle, int32_t swapFaces,
                                                 int32_t swapTriggers, int32_t deadzonePercent) {
    auto* host = static_cast<Host*>(handle);
    if (!host) return 0;
    host->input.SetGamepadMapping(swapFaces != 0, swapTriggers != 0, deadzonePercent);
    return 1;
}

EXPORT int32_t OsmiumLinux_SendHostAux(void* handle, const uint8_t* data, int32_t len) {
    auto* host = static_cast<Host*>(handle);
    if (!host || !data || len <= 0 || static_cast<size_t>(len) > Host::auxCapacity ||
        host->viewOnly || host->Stopping()) {
        return 0;
    }
    std::array<uint8_t, sizeof(proto::AppPacketHeader) + Host::auxCapacity> packet{};
    std::memcpy(packet.data() + sizeof(proto::AppPacketHeader), data, len);
    return host->transport.SendEncrypted(Type::AuxData, packet.data(),
                                         sizeof(proto::AppPacketHeader) + len);
}

EXPORT int32_t OsmiumLinux_PollHostAux(void* handle, uint8_t* data, int32_t capacity) {
    auto* host = static_cast<Host*>(handle);
    if (!host || !data || capacity <= 0) return 0;
    std::lock_guard lock(host->auxMutex);
    if (host->auxPackets.empty()) return 0;
    const auto& packet = host->auxPackets.front();
    const auto size = static_cast<int32_t>(packet.size());
    if (capacity < size) return 0;
    std::memcpy(data, packet.data(), size);
    host->auxPackets.pop_front();
    return size;
}

EXPORT int32_t OsmiumLinux_PollHostGamepad(void* handle, uint8_t* data, int32_t capacity) {
    auto* host = static_cast<Host*>(handle);
    if (!host || !data || capacity < 14) return 0;
    std::lock_guard lock(host->gamepadMutex);
    for (auto& report : host->gamepadReports) {
        if (report.empty()) continue;
        const auto size = static_cast<int32_t>(report.size());
        std::memcpy(data, report.data(), size);
        report.clear();
        return size;
    }
    return 0;
}

EXPORT int32_t OsmiumLinux_SendGamepadReport(void* handle, const uint8_t* state, int32_t len) {
    auto* host = static_cast<Host*>(handle);
    if (!host || !state || host->viewOnly || host->Stopping()) return 0;
    if (len == static_cast<int32_t>(sizeof(proto::InputGamepadPayload))) {
        return host->input.InjectGamepad(state, static_cast<size_t>(len)) ? 1 : 0;
    }
    // OsmiumMobileGamepadState body layout (controllerIndex..rightThumbY,
    // 14 bytes) — the same shape OsmiumLinux_PollHostGamepad hands out.
    if (len >= 14) {
        proto::InputGamepadPayload pkt{};
        pkt.hdr.type = static_cast<uint8_t>(Type::InputGamepad);
        std::memcpy(&pkt.controllerIndex, state, 14);
        return host->input.InjectGamepad(reinterpret_cast<const uint8_t*>(&pkt),
                                         sizeof(pkt))
            ? 1
            : 0;
    }
    return 0;
}

EXPORT void OsmiumLinux_AttachHostAudio(void* handle, void* audio) {
    if (!handle) return;
    static_cast<Host*>(handle)->audioTransport.store(static_cast<MobileTransport*>(audio));
}

EXPORT void OsmiumLinux_CancelHostTransport(void* transport) {
    static_cast<MobileTransport*>(transport)->CancelHost();
}

EXPORT void OsmiumLinux_StopHost(void* host) { delete static_cast<Host*>(host); }

EXPORT int32_t OsmiumLinux_IsVirtualDisplaySupported(void) {
    // TODO(phase 2): Mutter virtual outputs (org.gnome.Mutter.DisplayConfig).
    return 0;
}

EXPORT int32_t OsmiumLinux_CreateVirtualDisplay(uint32_t /*slotId*/, int32_t /*width*/,
                                                int32_t /*height*/, int32_t /*refreshHz*/,
                                                int32_t /*physicalWidthMm*/,
                                                int32_t /*physicalHeightMm*/,
                                                uint32_t* outDisplayId, int32_t* outActualWidth,
                                                int32_t* outActualHeight) {
    if (outDisplayId) *outDisplayId = 0;
    if (outActualWidth) *outActualWidth = 0;
    if (outActualHeight) *outActualHeight = 0;
    return 0;
}

EXPORT void OsmiumLinux_DestroyVirtualDisplay(uint32_t /*slotId*/) {}

EXPORT void OsmiumLinux_DestroyAllVirtualDisplays(void) {}

EXPORT int32_t OsmiumLinux_IsHardwareDecodeSupported(int32_t /*codec*/) {
    // TODO(phase 2): probe NVDEC/VAAPI via FFmpeg hwaccels; software decode is
    // always safe, so the MVP reports "unsupported".
    return 0;
}

EXPORT int32_t OsmiumLinux_BindSignalingAuthTag(const uint8_t* aesKey32, const uint8_t* tag32,
                                                uint8_t* out32) {
    if (!aesKey32 || !tag32 || !out32) return 0;
    osmium::linux_host::BindSignalingAuthTag(aesKey32, tag32, out32);
    return 1;
}
