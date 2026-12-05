// LinuxClipboard.h — Linux host port of AppleHost.mm toolchain: clipboard
// synchronization over the AuxData channel (host side).
//
// Wire protocol truth: mobile/lib/services/session/aux_channel.dart
// (AuxTransferChannel): aux payload = one submessage:
//   [0]     kind: 1 FeatureConfig, 2 FeatureConfigAck, 10 TransferStart,
//           11 TransferStartAck, 12 TransferChunk, 13 TransferAck,
//           14 TransferCancel
//   kinds carry transferType: 1 clipboardText (UTF-8), 2 clipboardImage
//   (raw-DEFLATE of BMP-without-14-byte-file-header, clipboard_image.dart),
//   3 fileBatch, 4 desktopWallpaper (both answered with Cancel on Linux MVP).
// Framing: chunk payload 1160 B, sliding window 48, SACK bitmask 53 bits,
// CRC32 (IEEE) per chunk, host transfer ids even / controller ids odd.
//
// Local side: xclip (XWayland clipboard bridge) with 500 ms polling and
// content-hash echo suppression — writing a received payload back to the
// local clipboard must not bounce it to the peer (session_clipboard.dart
// uses the platform revision counter for the same purpose).
//
// Scope (MVP): kind=1 text + kind=2 image both directions.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace osmium {
namespace linux_host {

class LinuxClipboard {
   public:
    // Sends one raw aux payload (no AppPacketHeader) via
    // OsmiumLinux_SendHostAux / OsmiumMobile_SendAuxData. Returns false when
    // the transport rejected the packet.
    using SendAuxFn = std::function<bool(const uint8_t* data, size_t len)>;

    struct Options {
        bool is_host = true;             // host uses even transfer ids (dart parity)
        bool auto_local_clipboard = true; // xclip watcher + write-back
        bool reliable_transport = false;  // KCP/relay-backed aux: longer retransmit timers
        int poll_interval_ms = 500;
        size_t max_clip_bytes = 16u * 1024 * 1024;
        size_t max_file_bytes = 512u * 1024 * 1024;  // --file-transfer limit
        bool file_transfer = false;  // --file-transfer (Windows HostAllowFileTransfer)
    };

    LinuxClipboard(Options options, SendAuxFn sendAux);
    ~LinuxClipboard();
    LinuxClipboard(const LinuxClipboard&) = delete;
    LinuxClipboard& operator=(const LinuxClipboard&) = delete;

    // Starts the watcher/pump thread. Without Start() the timers only advance
    // through explicit Pump() calls (used by the smoke test).
    void Start();
    void Stop();

    // Wire input: raw AuxData payload (LinuxHost's aux queue format).
    void HandleAux(const uint8_t* data, size_t len);

    // Drives retransmits/ACK timers (aux_channel.dart::_pump, 20 ms cadence).
    void Pump();

    // Local feature flags (aux_channel.dart::sendFeatureConfig semantics: the
    // host only records them; the controller also announces them on the wire).
    void SetLocalFeatures(bool clipboard, bool image);

    // File transfer enabled/disabled (Windows HostAllowFileTransfer parity).
    void SetFileTransferEnabled(bool enabled);

    // Sends one file to the peer as a FileBatch transfer (size-capped by
    // max_file_bytes). Returns false with `error` set on read/limit failure.
    bool SendFile(const std::string& path, std::string* error);
    bool SendFeatureConfig();  // controller role; no-op on the host

    // Outgoing transfers (also driven by the xclip watcher).
    bool SendText(const std::string& utf8);
    bool SendImageBmp(const std::vector<uint8_t>& bmp);

    // Host may send clipboard only after the peer announced sharedClipboard.
    bool CanSendClipboard() const;

    // Received-content sinks (optional; the local clipboard is written too
    // when auto_local_clipboard is on).
    void SetTextSink(std::function<void(const std::string&)> sink);
    void SetImageSink(std::function<void(const std::vector<uint8_t>&)> sink);

    // ---- local clipboard IO (xclip; public for tests) ----
    static bool ReadLocalText(std::string& out);
    static bool WriteLocalText(const std::string& text);
    static bool ReadLocalImageBmp(std::vector<uint8_t>& out);
    static bool WriteLocalImageBmp(const std::vector<uint8_t>& bmp);

    // ---- codec helpers (clipboard_image.dart parity; public for tests) ----
    // bmp: complete BMP file ('BM' + 14-byte header + DIB + pixels).
    static bool EncodeClipboardBmp(const std::vector<uint8_t>& bmp,
                                   std::vector<uint8_t>& outPayload);
    static bool DecodeClipboardBmp(const std::vector<uint8_t>& payload,
                                   std::vector<uint8_t>& outBmp);
    static uint32_t Crc32(const uint8_t* data, size_t len);

    struct Stats {
        uint64_t textSent = 0;
        uint64_t imageSent = 0;
        uint64_t chunksSent = 0;
        uint64_t chunksReceived = 0;
        uint64_t retransmits = 0;
        uint64_t acksSent = 0;
        uint64_t echoSuppressed = 0;
    };
    Stats stats() const;

   private:
    struct Impl;
    Impl* impl_;
};

}  // namespace linux_host
}  // namespace osmium
