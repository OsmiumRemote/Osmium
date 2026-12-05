// LinuxClipboard.cpp — AuxData clipboard transfer engine + xclip bridge for
// the Linux host. Wire semantics transplanted from
// mac/lib/services/session/aux_channel.dart (AuxTransferChannel) and the
// image codec from clipboard_image.dart; local polling/echo behavior follows
// session_clipboard.dart. See LinuxClipboard.h for scope.

#include "LinuxClipboard.h"

#include <fstream>

#include <zlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace osmium {
namespace linux_host {

namespace {

// ---- aux submessage kinds / transfer types (aux_channel.dart) ----
constexpr uint8_t kKindFeatureConfig = 1;
constexpr uint8_t kKindFeatureConfigAck = 2;
constexpr uint8_t kKindTransferStart = 10;
constexpr uint8_t kKindTransferStartAck = 11;
constexpr uint8_t kKindTransferChunk = 12;
constexpr uint8_t kKindTransferAck = 13;
constexpr uint8_t kKindTransferCancel = 14;

constexpr uint8_t kTypeClipboardText = 1;
constexpr uint8_t kTypeClipboardImage = 2;
constexpr uint8_t kTypeFileBatch = 3;
constexpr uint8_t kTypeDesktopWallpaper = 4;

constexpr size_t kChunkSize = 1160;
constexpr int kWindowSize = 48;
constexpr int kMaxBurst = 10;
constexpr int kStartTimeoutMs = 8000;
constexpr int kTransferInactivityMs = 18000;
constexpr int kPruneMs = 20000;
constexpr int kIncomingAckResendMs = 30;
constexpr int kIncomingAckEveryChunks = 6;
constexpr int kIncomingAckMinMs = 25;

// StartAck / Cancel reason codes observed in aux_channel.dart.
constexpr uint8_t kReasonOk = 0;
constexpr uint8_t kReasonDisabled = 1;
constexpr uint8_t kReasonInvalid = 2;
constexpr uint8_t kReasonIoError = 4;

uint64_t NowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void PutU32(std::vector<uint8_t>& buf, size_t at, uint32_t v) {
    buf[at] = static_cast<uint8_t>(v & 0xFF);
    buf[at + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    buf[at + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    buf[at + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}
void PutU16(std::vector<uint8_t>& buf, size_t at, uint16_t v) {
    buf[at] = static_cast<uint8_t>(v & 0xFF);
    buf[at + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}
void PutI64(std::vector<uint8_t>& buf, size_t at, int64_t v) {
    for (int i = 0; i < 8; ++i) buf[at + i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFF);
}
uint32_t GetU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
        (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
uint16_t GetU16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
int64_t GetI64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return static_cast<int64_t>(v);
}

// FNV-1a 64-bit: cheap content fingerprint for echo suppression.
uint64_t Hash64(const uint8_t* data, size_t len) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= data[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

// ---- xclip bridge ----

std::string RunXclip(const char* args, const std::vector<uint8_t>* stdinBytes) {
    std::string cmd = std::string("xclip -selection clipboard ") + args + " 2>/dev/null";
    if (stdinBytes) {
        FILE* out = ::popen(cmd.c_str(), "w");
        if (!out) return {};
        size_t written = 0;
        while (written < stdinBytes->size()) {
            written += std::fwrite(stdinBytes->data() + written, 1,
                                   stdinBytes->size() - written, out);
            if (std::ferror(out)) break;
        }
        ::pclose(out);
        return {};
    }
    FILE* in = ::popen(cmd.c_str(), "r");
    if (!in) return {};
    std::string out;
    char buf[8192];
    while (true) {
        const size_t n = std::fread(buf, 1, sizeof(buf), in);
        if (n > 0) out.append(buf, n);
        if (n < sizeof(buf)) break;
    }
    ::pclose(in);
    return out;
}

bool LooksLikeBmp(const std::vector<uint8_t>& b) {
    return b.size() >= 54 && b[0] == 0x42 && b[1] == 0x4D;
}

// ---- raw DEFLATE (ZLibCodec(raw: true) in clipboard_image.dart) ----

bool RawDeflate(const uint8_t* in, size_t len, std::vector<uint8_t>& out) {
    z_stream zs{};
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -15, 8,
                     Z_DEFAULT_STRATEGY) != Z_OK) {
        return false;
    }
    out.resize(deflateBound(&zs, static_cast<uLong>(len)) + 32);
    zs.next_in = const_cast<Bytef*>(in);
    zs.avail_in = static_cast<uInt>(len);
    zs.next_out = out.data();
    zs.avail_out = static_cast<uInt>(out.size());
    const int rc = deflate(&zs, Z_FINISH);
    const size_t produced = zs.total_out;
    deflateEnd(&zs);
    if (rc != Z_STREAM_END) return false;
    out.resize(produced);
    return true;
}

bool RawInflate(const uint8_t* in, size_t len, std::vector<uint8_t>& out,
                size_t maxOut) {
    z_stream zs{};
    if (inflateInit2(&zs, -15) != Z_OK) return false;
    out.clear();
    std::array<uint8_t, 16384> chunk{};
    zs.next_in = const_cast<Bytef*>(in);
    zs.avail_in = static_cast<uInt>(len);
    int rc = Z_OK;
    while (rc != Z_STREAM_END) {
        zs.next_out = chunk.data();
        zs.avail_out = static_cast<uInt>(chunk.size());
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) {
            inflateEnd(&zs);
            return false;
        }
        const size_t produced = chunk.size() - zs.avail_out;
        if (out.size() + produced > maxOut) {
            inflateEnd(&zs);
            return false;
        }
        out.insert(out.end(), chunk.begin(), chunk.begin() + static_cast<long>(produced));
        if (zs.avail_in == 0 && rc != Z_STREAM_END) {
            inflateEnd(&zs);
            return false;  // truncated stream
        }
    }
    inflateEnd(&zs);
    return true;
}

}  // namespace
// ---------------------------------------------------------------------------
// Codec helpers (clipboard_image.dart parity)
// ---------------------------------------------------------------------------

uint32_t LinuxClipboard::Crc32(const uint8_t* data, size_t len) {
    static const std::array<uint32_t, 256> kTable = [] {
        std::array<uint32_t, 256> table{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            table[i] = c;
        }
        return table;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc = kTable[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

bool LinuxClipboard::EncodeClipboardBmp(const std::vector<uint8_t>& bmp,
                                        std::vector<uint8_t>& outPayload) {
    // encodeClipboardBmp: raw-DEFLATE of everything after the 14-byte BMP
    // file header (DIB header + palette + pixels).
    constexpr size_t kBmpHeaderSize = 14;
    constexpr size_t kMaxImageBytes = 64u * 1024 * 1024;
    if (bmp.size() < kBmpHeaderSize + 40 || bmp.size() > kMaxImageBytes ||
        bmp[0] != 0x42 || bmp[1] != 0x4D) {
        return false;
    }
    return RawDeflate(bmp.data() + kBmpHeaderSize, bmp.size() - kBmpHeaderSize, outPayload);
}

bool LinuxClipboard::DecodeClipboardBmp(const std::vector<uint8_t>& payload,
                                        std::vector<uint8_t>& outBmp) {
    // decodeClipboardBmp: inflate the DIB+pixels and rebuild the 14-byte BMP
    // file header with computed bfSize / bfOffBits.
    constexpr size_t kBmpHeaderSize = 14;
    constexpr size_t kMaxImageBytes = 64u * 1024 * 1024;
    std::vector<uint8_t> dib;
    if (!RawInflate(payload.data(), payload.size(), dib, kMaxImageBytes) || dib.size() < 40) {
        return false;
    }
    const uint32_t header = GetU32(dib.data());
    const int32_t width = static_cast<int32_t>(GetU32(dib.data() + 4));
    const int32_t rawHeight = static_cast<int32_t>(GetU32(dib.data() + 8));
    const uint32_t height =
        static_cast<uint32_t>(rawHeight < 0 ? -static_cast<int64_t>(rawHeight) : rawHeight);
    const uint16_t depth = GetU16(dib.data() + 14);
    const uint32_t compression = GetU32(dib.data() + 16);
    const auto oneOf = [](uint32_t v, std::initializer_list<uint32_t> set) {
        for (uint32_t s : set) {
            if (v == s) return true;
        }
        return false;
    };
    if (!oneOf(header, {40, 52, 56, 108, 124}) || header >= dib.size() || width <= 0 ||
        height == 0 || width * static_cast<int64_t>(height) >
            static_cast<int64_t>(kMaxImageBytes / 4) ||
        !oneOf(depth, {1, 4, 8, 16, 24, 32}) || !oneOf(compression, {0, 3, 6})) {
        return false;
    }
    const uint32_t palette = GetU32(dib.data() + 32);
    if (palette > 256) return false;
    const uint32_t offset = header +
        ((palette == 0 && depth <= 8) ? (1u << depth) : palette) * 4u +
        ((header == 40 && compression != 0) ? (compression == 6 ? 16u : 12u) : 0u);
    const uint64_t rowBytes = ((static_cast<uint64_t>(width) * depth + 31) / 32) * 4;
    if (offset + rowBytes * height > dib.size()) return false;

    outBmp.assign(kBmpHeaderSize + dib.size(), 0);
    outBmp[0] = 0x42;
    outBmp[1] = 0x4D;
    PutU32(outBmp, 2, static_cast<uint32_t>(outBmp.size()));
    PutU32(outBmp, 10, static_cast<uint32_t>(kBmpHeaderSize + offset));
    std::memcpy(outBmp.data() + kBmpHeaderSize, dib.data(), dib.size());
    return true;
}

// ---------------------------------------------------------------------------
// Local clipboard (xclip)
// ---------------------------------------------------------------------------

bool LinuxClipboard::ReadLocalText(std::string& out) {
    std::string text = RunXclip("-o -t UTF8_STRING", nullptr);
    if (text.empty()) text = RunXclip("-o -t STRING", nullptr);
    if (text.empty()) return false;
    out = std::move(text);
    return true;
}

bool LinuxClipboard::WriteLocalText(const std::string& text) {
    std::vector<uint8_t> bytes(text.begin(), text.end());
    RunXclip("-i -t UTF8_STRING", &bytes);
    return true;
}

bool LinuxClipboard::ReadLocalImageBmp(std::vector<uint8_t>& out) {
    std::string raw = RunXclip("-o -t image/bmp", nullptr);
    if (raw.empty()) raw = RunXclip("-o -t image/x-bmp", nullptr);
    if (raw.empty()) return false;
    out.assign(raw.begin(), raw.end());
    if (!LooksLikeBmp(out)) return false;
    return true;
}

bool LinuxClipboard::WriteLocalImageBmp(const std::vector<uint8_t>& bmp) {
    if (!LooksLikeBmp(bmp)) return false;
    RunXclip("-i -t image/bmp", &bmp);
    return true;
}

// ---------------------------------------------------------------------------
// Impl
// ---------------------------------------------------------------------------

struct LinuxClipboard::Impl {
    struct Outgoing {
        uint32_t id = 0;
        uint8_t type = 0;
        std::vector<uint8_t> payload;
        uint32_t totalChunks = 0;
        int32_t itemCount = 0;
        std::string summary;
        bool startAccepted = false;
        uint32_t baseSeq = 0;
        uint32_t nextSendSeq = 0;
        std::map<uint32_t, uint64_t> inFlightLastSentMs;
        std::set<uint32_t> acked;
        uint64_t createdMs = 0;
        uint64_t lastStartSendMs = 0;
        uint64_t lastActivityMs = 0;
    };

    struct Incoming {
        uint32_t id = 0;
        uint8_t type = 0;
        int64_t totalBytes = 0;
        uint32_t totalChunks = 0;
        int32_t itemCount = 0;
        std::string summary;
        uint32_t baseSeq = 0;
        int64_t receivedBytes = 0;
        uint64_t lastActivityMs = 0;
        uint64_t lastAckSentMs = 0;
        bool ackDirty = false;
        int chunksSinceAck = 0;
        std::map<uint32_t, std::vector<uint8_t>> outOfOrder;
        std::vector<uint8_t> assembled;
    };

    Options opt;
    SendAuxFn sendAux;
    mutable std::recursive_mutex mutex;
    std::thread worker;
    std::atomic<bool> running{false};

    // feature negotiation (aux_channel.dart feature state)
    bool clipboardEnabled = false;
    bool imageEnabled = true;
    bool peerClipboard = false;
    int64_t peerMaxClipBytes = 16 * 1024 * 1024;
    int32_t configSeq = 0;
    int64_t lastPeerConfigSeq = -1;

    uint32_t nextId = 2;
    std::map<uint32_t, Outgoing> outgoing;
    std::map<uint32_t, Incoming> incoming;
    std::map<uint32_t, std::pair<uint32_t, uint64_t>> finished;  // totalChunks, at

    Stats stats;
    std::function<void(const std::string&)> textSink;
    std::function<void(const std::vector<uint8_t>&)> imageSink;

    // echo suppression (session_clipboard.dart revision analog)
    uint64_t lastWriteHash = 0;
    uint64_t lastSentHash = 0;
    uint64_t nextWatchMs = 0;

    explicit Impl(Options o, SendAuxFn s) : opt(std::move(o)), sendAux(std::move(s)) {
        nextId = opt.is_host ? 2u : 1u;
    }

    bool Send(const std::vector<uint8_t>& buf) {
        return sendAux && sendAux(buf.data(), buf.size());
    }

    // ---- outgoing helpers (aux_channel.dart::_sendTransfer*) ----
    void SendStart(const Outgoing& tr) {
        const std::vector<uint8_t> name(tr.summary.begin(), tr.summary.end());
        std::vector<uint8_t> buf(24 + name.size(), 0);
        buf[0] = kKindTransferStart;
        PutU32(buf, 1, tr.id);
        buf[5] = tr.type;
        PutI64(buf, 6, static_cast<int64_t>(tr.payload.size()));
        PutU32(buf, 14, tr.totalChunks);
        PutU32(buf, 18, static_cast<uint32_t>(tr.itemCount));
        PutU16(buf, 22, static_cast<uint16_t>(name.size()));
        std::memcpy(buf.data() + 24, name.data(), name.size());
        Send(buf);
    }

    void SendStartAck(uint32_t id, bool accepted, uint8_t reason) {
        std::vector<uint8_t> buf(7, 0);
        buf[0] = kKindTransferStartAck;
        PutU32(buf, 1, id);
        buf[5] = accepted ? 1 : 0;
        buf[6] = reason;
        Send(buf);
    }

    void SendChunk(const Outgoing& tr, uint32_t seq) {
        const size_t start = static_cast<size_t>(seq) * kChunkSize;
        const size_t end = std::min(start + kChunkSize, tr.payload.size());
        const size_t len = end - start;
        std::vector<uint8_t> buf(13 + len, 0);
        buf[0] = kKindTransferChunk;
        PutU32(buf, 1, tr.id);
        PutU32(buf, 5, seq);
        PutU32(buf, 9, LinuxClipboard::Crc32(tr.payload.data() + start, len));
        std::memcpy(buf.data() + 13, tr.payload.data() + start, len);
        Send(buf);
        ++stats.chunksSent;
    }

    uint64_t BuildSackMask(const Incoming& inc) const {
        uint64_t mask = 0;
        for (const auto& kv : inc.outOfOrder) {
            const int64_t bit = static_cast<int64_t>(kv.first) - inc.baseSeq;
            if (bit >= 0 && bit < 53) mask |= (1ULL << bit);
        }
        return mask;
    }

    void SendAck(uint32_t id, uint32_t baseSeq, uint64_t sackMask, bool complete) {
        std::vector<uint8_t> buf(18, 0);
        buf[0] = kKindTransferAck;
        PutU32(buf, 1, id);
        PutU32(buf, 5, baseSeq);
        PutU32(buf, 9, static_cast<uint32_t>(sackMask & 0xFFFFFFFFu));
        PutU32(buf, 13, static_cast<uint32_t>((sackMask >> 32) & 0xFFFFFFFFu));
        buf[17] = complete ? 1 : 0;
        Send(buf);
        ++stats.acksSent;
    }

    void SendCancel(uint32_t id, uint8_t reason) {
        std::vector<uint8_t> buf(6, 0);
        buf[0] = kKindTransferCancel;
        PutU32(buf, 1, id);
        buf[5] = reason;
        Send(buf);
    }

    bool CanSendClipboard() const {
        return clipboardEnabled && (!opt.is_host || peerClipboard);
    }

    bool DoSendText(const std::string& utf8) {
        if (!CanSendClipboard() || utf8.empty()) return false;
        std::vector<uint8_t> bytes(utf8.begin(), utf8.end());
        if (static_cast<int64_t>(bytes.size()) > MaxClipBytes()) return false;
        StartOutgoing(kTypeClipboardText, std::move(bytes), 1, "clipboard.txt");
        ++stats.textSent;
        return true;
    }

    bool DoSendImageBmp(const std::vector<uint8_t>& bmp) {
        if (!CanSendClipboard() || !imageEnabled) return false;
        std::vector<uint8_t> payload;
        if (!EncodeClipboardBmp(bmp, payload) ||
            static_cast<int64_t>(payload.size()) > MaxClipBytes()) {
            return false;
        }
        StartOutgoing(kTypeClipboardImage, std::move(payload), 1, "Image");
        ++stats.imageSent;
        return true;
    }

    // Writes a completed file batch to ~/Downloads with a sanitized name;
    // returns false on I/O failure so the caller can cancel the transfer.
    bool SaveFileToDisk(const Incoming& inc) {
        std::string name = inc.summary;
        const size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos) name = name.substr(slash + 1);
        if (name.empty()) name = "osmium-file";
        std::string dir;
        if (const char* home = std::getenv("HOME")) dir = std::string(home) + "/Downloads";
        else dir = ".";
        const std::string path = dir + "/osmium-received-" + name;
        std::ofstream out(path, std::ios::binary);
        if (!out) {
            std::fprintf(stderr, "[clipboard] file transfer: cannot write %s\n", path.c_str());
            return false;
        }
        out.write(reinterpret_cast<const char*>(inc.assembled.data()),
                  static_cast<std::streamsize>(inc.assembled.size()));
        if (!out) return false;
        std::fprintf(stderr, "[clipboard] file transfer: saved %s (%zu bytes)\n", path.c_str(),
                     inc.assembled.size());
        return true;
    }

    int64_t MaxClipBytes() const {
        int64_t limit = static_cast<int64_t>(opt.max_clip_bytes);
        if (opt.is_host && peerMaxClipBytes > 0) {
            limit = std::min(limit, peerMaxClipBytes);
        }
        return limit;
    }

    void StartOutgoing(uint8_t type, std::vector<uint8_t> payload, int32_t itemCount,
                       std::string summary) {
        Outgoing tr;
        tr.id = nextId;
        nextId += 2;  // odd ids for the controller (aux_channel.dart parity)
        tr.type = type;
        tr.payload = std::move(payload);
        tr.totalChunks = static_cast<uint32_t>(
            std::max<size_t>(1, (tr.payload.size() + kChunkSize - 1) / kChunkSize));
        tr.itemCount = itemCount;
        tr.summary = std::move(summary);
        tr.createdMs = NowMs();
        tr.lastStartSendMs = tr.createdMs;
        tr.lastActivityMs = tr.createdMs;
        const uint32_t id = tr.id;
        outgoing[id] = std::move(tr);
        SendStart(outgoing[id]);
    }

    // ---- incoming handling (aux_channel.dart::_handleTransfer*) ----

    void HandleStart(const uint8_t* data, size_t len) {
        if (len < 24) return;
        const uint32_t id = GetU32(data + 1);
        const uint8_t type = data[5];
        const int64_t totalBytes = GetI64(data + 6);
        const uint32_t totalChunks = GetU32(data + 14);
        const int32_t itemCount = static_cast<int32_t>(GetU32(data + 18));
        const uint16_t summaryLen = GetU16(data + 22);
        if (type < kTypeClipboardText || type > kTypeDesktopWallpaper ||
            24u + summaryLen > len) {
            SendStartAck(id, false, kReasonInvalid);
            return;
        }
        const auto done = finished.find(id);
        if (done != finished.end()) {
            // Replay of a completed transfer: ack it as complete again.
            SendStartAck(id, true, kReasonOk);
            SendAck(id, done->second.first, 0, true);
            return;
        }
        if (type == kTypeDesktopWallpaper) {
            SendCancel(id, kReasonDisabled);
            return;
        }
        int64_t limit = 0;
        if (type == kTypeClipboardText || type == kTypeClipboardImage) {
            limit = CanSendClipboard() ? MaxClipBytes() : 0;
        } else if (type == kTypeFileBatch) {
            // Disabled: answer with Cancel("unsupported") like the Windows
            // host does when file transfer is off.
            if (!opt.file_transfer) {
                SendCancel(id, kReasonDisabled);
                return;
            }
            limit = static_cast<int64_t>(opt.max_file_bytes);
        }
        if (limit == 0) {
            SendStartAck(id, false, kReasonDisabled);
            return;
        }
        const uint32_t expectedChunks = static_cast<uint32_t>(
            std::max<int64_t>(1, (totalBytes + static_cast<int64_t>(kChunkSize) - 1) /
                static_cast<int64_t>(kChunkSize)));
        if (totalBytes <= 0 || totalBytes > limit || totalChunks != expectedChunks ||
            (incoming.find(id) == incoming.end() && incoming.size() >= 3)) {
            SendStartAck(id, false, kReasonInvalid);
            return;
        }
        if (incoming.find(id) == incoming.end()) {
            Incoming inc;
            inc.id = id;
            inc.type = type;
            inc.totalBytes = totalBytes;
            inc.totalChunks = totalChunks;
            inc.itemCount = itemCount;
            inc.summary.assign(reinterpret_cast<const char*>(data + 24), summaryLen);
            inc.lastActivityMs = NowMs();
            incoming[id] = std::move(inc);
        }
        SendStartAck(id, true, kReasonOk);
    }

    void HandleStartAck(const uint8_t* data, size_t len) {
        if (len < 7) return;
        const uint32_t id = GetU32(data + 1);
        const bool accepted = data[5] != 0;
        const auto it = outgoing.find(id);
        if (it == outgoing.end()) return;
        it->second.lastActivityMs = NowMs();
        if (!accepted) {
            outgoing.erase(it);
            return;
        }
        it->second.startAccepted = true;
    }

    void HandleChunk(const uint8_t* data, size_t len) {
        if (len < 14) return;
        const uint32_t id = GetU32(data + 1);
        const uint32_t chunkIndex = GetU32(data + 5);
        const uint32_t expectedCrc = GetU32(data + 9);
        const uint8_t* payload = data + 13;
        const size_t payloadLen = len - 13;
        if (LinuxClipboard::Crc32(payload, payloadLen) != expectedCrc) return;
        ++stats.chunksReceived;

        const auto done = finished.find(id);
        if (done != finished.end()) {
            SendAck(id, done->second.first, 0, true);
            return;
        }
        const auto it = incoming.find(id);
        if (it == incoming.end()) return;
        Incoming& inc = it->second;
        if (inc.baseSeq == inc.totalChunks || chunkIndex >= inc.totalChunks ||
            static_cast<int64_t>(payloadLen) !=
                std::max<int64_t>(0, std::min<int64_t>(
                    static_cast<int64_t>(kChunkSize),
                    inc.totalBytes - static_cast<int64_t>(chunkIndex) * kChunkSize))) {
            return;
        }
        const uint64_t now = NowMs();
        inc.lastActivityMs = now;

        if (chunkIndex >= inc.baseSeq &&
            chunkIndex < inc.baseSeq + static_cast<uint32_t>(kWindowSize)) {
            inc.outOfOrder.emplace(chunkIndex, std::vector<uint8_t>(payload, payload + payloadLen));
            while (true) {
                const auto head = inc.outOfOrder.find(inc.baseSeq);
                if (head == inc.outOfOrder.end()) break;
                inc.assembled.insert(inc.assembled.end(), head->second.begin(),
                                     head->second.end());
                inc.receivedBytes += static_cast<int64_t>(head->second.size());
                inc.outOfOrder.erase(head);
                ++inc.baseSeq;
            }
        }
        inc.ackDirty = true;
        ++inc.chunksSinceAck;

        if (inc.baseSeq >= inc.totalChunks) {
            inc.ackDirty = false;
            FinalizeIncoming(id);
        } else if (inc.chunksSinceAck >= kIncomingAckEveryChunks ||
                   now - inc.lastAckSentMs >= static_cast<uint64_t>(kIncomingAckMinMs)) {
            SendAck(id, inc.baseSeq, BuildSackMask(inc), false);
            inc.ackDirty = false;
            inc.chunksSinceAck = 0;
            inc.lastAckSentMs = now;
        }
    }

    void HandleAck(const uint8_t* data, size_t len) {
        if (len < 18) return;
        const uint32_t id = GetU32(data + 1);
        const uint32_t baseSeq = GetU32(data + 5);
        const uint32_t sackLow = GetU32(data + 9);
        const uint32_t sackHigh = GetU32(data + 13);
        const bool complete = (data[17] & 0x01) != 0;

        const auto it = outgoing.find(id);
        if (it == outgoing.end()) return;
        Outgoing& tr = it->second;
        tr.lastActivityMs = NowMs();
        tr.startAccepted = true;

        if (baseSeq > tr.totalChunks) return;
        if (baseSeq > tr.baseSeq) {
            for (uint32_t seq = tr.baseSeq; seq < baseSeq; ++seq) {
                tr.inFlightLastSentMs.erase(seq);
                tr.acked.erase(seq);
            }
            tr.baseSeq = baseSeq;
        }
        for (int bit = 0; bit < 32; ++bit) {
            if (sackLow & (1u << bit)) tr.acked.insert(baseSeq + bit);
            if (sackHigh & (1u << bit)) tr.acked.insert(baseSeq + 32 + bit);
        }
        if (complete || tr.baseSeq >= tr.totalChunks) {
            outgoing.erase(it);
        }
    }

    void FinalizeIncoming(uint32_t id) {
        const auto it = incoming.find(id);
        if (it == incoming.end()) return;
        Incoming inc = std::move(it->second);
        incoming.erase(it);

        bool saved = false;
        if (inc.type == kTypeClipboardText) {
            const std::string text(inc.assembled.begin(), inc.assembled.end());
            const uint64_t hash = Hash64(inc.assembled.data(), inc.assembled.size());
            if (!text.empty()) {
                if (hash == lastSentHash) {
                    // Bounce of content we sent earlier (peer echo); drop it.
                    ++stats.echoSuppressed;
                    saved = true;
                } else {
                    if (opt.auto_local_clipboard) {
                        WriteLocalText(text);
                        lastWriteHash = hash;
                    }
                    if (textSink) textSink(text);
                    saved = true;
                }
            }
        } else if (inc.type == kTypeFileBatch) {
            if (SaveFileToDisk(inc)) saved = true;
        } else if (inc.type == kTypeClipboardImage) {
            std::vector<uint8_t> bmp;
            if (DecodeClipboardBmp(inc.assembled, bmp)) {
                const uint64_t hash = Hash64(bmp.data(), bmp.size());
                if (hash == lastSentHash) {
                    ++stats.echoSuppressed;
                    saved = true;
                } else {
                    if (opt.auto_local_clipboard) {
                        WriteLocalImageBmp(bmp);
                        lastWriteHash = hash;
                    }
                    if (imageSink) imageSink(bmp);
                    saved = true;
                }
            }
        }
        if (!saved) {
            SendCancel(id, kReasonIoError);
            return;
        }
        if (finished.size() >= 256) finished.erase(finished.begin());
        finished[id] = {inc.totalChunks, NowMs()};
        SendAck(id, inc.totalChunks, 0, true);
    }

    // ---- timers (aux_channel.dart::_pump) ----
    void Pump() {
        std::lock_guard<std::recursive_mutex> lock(mutex);
        const uint64_t now = NowMs();
        for (auto it = finished.begin(); it != finished.end();) {
            it = (now - it->second.second >= static_cast<uint64_t>(kPruneMs))
                ? finished.erase(it)
                : std::next(it);
        }
        for (auto it = incoming.begin(); it != incoming.end();) {
            it = (now - it->second.lastActivityMs >= static_cast<uint64_t>(kPruneMs))
                ? incoming.erase(it)
                : std::next(it);
        }

        std::vector<uint32_t> expired;
        for (auto& kv : outgoing) {
            Outgoing& tr = kv.second;
            if (!tr.startAccepted) {
                if (now - tr.createdMs >= static_cast<uint64_t>(kStartTimeoutMs)) {
                    expired.push_back(tr.id);
                } else if (now - tr.lastStartSendMs >=
                           static_cast<uint64_t>(opt.reliable_transport ? 600 : 200)) {
                    tr.lastStartSendMs = now;
                    SendStart(tr);
                }
                continue;
            }
            if (now - tr.lastActivityMs >= static_cast<uint64_t>(kTransferInactivityMs)) {
                expired.push_back(tr.id);
                continue;
            }
            int burst = 0;
            const uint32_t winEnd = std::min<uint32_t>(
                tr.baseSeq + static_cast<uint32_t>(kWindowSize), tr.totalChunks);
            const uint64_t retransmitMs = opt.reliable_transport ? 600 : 140;
            for (uint32_t seq = tr.baseSeq; seq < tr.nextSendSeq && burst < kMaxBurst; ++seq) {
                if (tr.acked.count(seq)) continue;
                const uint64_t last = tr.inFlightLastSentMs.count(seq)
                    ? tr.inFlightLastSentMs[seq]
                    : 0;
                if (now - last >= retransmitMs) {
                    tr.inFlightLastSentMs[seq] = now;
                    SendChunk(tr, seq);
                    ++stats.retransmits;
                    ++burst;
                }
            }
            while (tr.nextSendSeq < winEnd && burst < kMaxBurst) {
                const uint32_t seq = tr.nextSendSeq++;
                tr.inFlightLastSentMs[seq] = now;
                SendChunk(tr, seq);
                ++burst;
            }
        }
        for (uint32_t id : expired) outgoing.erase(id);

        for (auto& kv : incoming) {
            Incoming& inc = kv.second;
            if (inc.ackDirty && now - inc.lastAckSentMs >=
                                   static_cast<uint64_t>(kIncomingAckResendMs)) {
                SendAck(inc.id, inc.baseSeq, BuildSackMask(inc), false);
                inc.ackDirty = false;
                inc.chunksSinceAck = 0;
                inc.lastAckSentMs = now;
            }
        }
    }

    // ---- local clipboard watcher (session_clipboard.dart::_poll) ----
    void WatchClipboard() {
        std::lock_guard<std::recursive_mutex> lock(mutex);
        if (!CanSendClipboard()) {
            // Like the Dart revision reset: allow a full re-send on re-enable.
            lastSentHash = 0;
            return;
        }
        std::string text;
        std::vector<uint8_t> bmp;
        if (ReadLocalText(text) && !text.empty()) {
            const uint64_t hash = Hash64(reinterpret_cast<const uint8_t*>(text.data()),
                                         text.size());
            if (hash == lastWriteHash) {
                // Echo of a payload we just wrote for the peer: consume the
                // marker and treat the content as current so following polls
                // stay quiet until the clipboard actually changes.
                lastWriteHash = 0;
                lastSentHash = hash;
                ++stats.echoSuppressed;
                return;
            }
            if (hash == lastSentHash) return;  // unchanged since last send
            if (DoSendText(text)) lastSentHash = hash;
            return;
        }
        if (imageEnabled && ReadLocalImageBmp(bmp)) {
            const uint64_t hash = Hash64(bmp.data(), bmp.size());
            if (hash == lastWriteHash) {
                lastWriteHash = 0;
                lastSentHash = hash;
                ++stats.echoSuppressed;
                return;
            }
            if (hash == lastSentHash) return;
            if (DoSendImageBmp(bmp)) lastSentHash = hash;
        }
    }
};

// ---------------------------------------------------------------------------
// Public surface
// ---------------------------------------------------------------------------

LinuxClipboard::LinuxClipboard(Options options, SendAuxFn sendAux)
    : impl_(new Impl(std::move(options), std::move(sendAux))) {}

LinuxClipboard::~LinuxClipboard() {
    Stop();
    delete impl_;
    impl_ = nullptr;
}

void LinuxClipboard::Start() {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    if (impl_->running.load()) return;
    impl_->running.store(true);
    Impl* impl = impl_;
    impl_->worker = std::thread([impl] {
        uint64_t nextWatch = NowMs();
        while (impl->running.load()) {
            impl->Pump();
            const uint64_t now = NowMs();
            if (now >= nextWatch) {
                nextWatch = now + static_cast<uint64_t>(std::max(50, impl->opt.poll_interval_ms));
                if (impl->opt.auto_local_clipboard) impl->WatchClipboard();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    });
}

void LinuxClipboard::Stop() {
    std::thread worker;
    {
        std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
        impl_->running.store(false);
        worker = std::move(impl_->worker);
    }
    if (worker.joinable()) worker.join();
}

void LinuxClipboard::HandleAux(const uint8_t* data, size_t len) {
    if (!data || len == 0) return;
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    Impl& im = *impl_;
    switch (data[0]) {
        case kKindFeatureConfig: {
            if (len < 12) return;
            const uint32_t seq = GetU32(data + 1);
            if (im.opt.is_host && static_cast<int64_t>(seq) > im.lastPeerConfigSeq) {
                im.lastPeerConfigSeq = seq;
                im.peerClipboard = data[5] != 0;
                im.peerMaxClipBytes = static_cast<int64_t>(GetU16(data + 10)) * 1024 * 1024;
            }
            // FeatureConfigAck: byte5 = files allowed (Windows parity).
            std::vector<uint8_t> ack(6, 0);
            ack[0] = kKindFeatureConfigAck;
            PutU32(ack, 1, seq);
            ack[5] = im.opt.file_transfer ? 1 : 0;
            im.Send(ack);
            return;
        }
        case kKindFeatureConfigAck:
            return;  // controller-side bookkeeping only (dart parity)
        case kKindTransferStart:
            im.HandleStart(data, len);
            return;
        case kKindTransferStartAck:
            im.HandleStartAck(data, len);
            return;
        case kKindTransferChunk:
            im.HandleChunk(data, len);
            return;
        case kKindTransferAck:
            im.HandleAck(data, len);
            return;
        case kKindTransferCancel: {
            if (len < 6) return;
            const uint32_t id = GetU32(data + 1);
            im.outgoing.erase(id);
            im.incoming.erase(id);
            return;
        }
        default:
            return;
    }
}

void LinuxClipboard::Pump() { impl_->Pump(); }

bool LinuxClipboard::SendFile(const std::string& path, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    if (!impl_->opt.file_transfer) {
        if (error) *error = "file transfer is disabled (--file-transfer)";
        return false;
    }
    if (static_cast<size_t>(bytes.size()) > impl_->opt.max_file_bytes) {
        if (error) *error = "file exceeds max_file_bytes";
        return false;
    }
    if (bytes.empty()) {
        if (error) *error = "empty file";
        return false;
    }
    std::string name = path;
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    impl_->StartOutgoing(kTypeFileBatch, std::move(bytes), 1, name);
    return true;
}

void LinuxClipboard::SetFileTransferEnabled(bool enabled) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    impl_->opt.file_transfer = enabled;
}

void LinuxClipboard::SetLocalFeatures(bool clipboard, bool image) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    impl_->clipboardEnabled = clipboard;
    impl_->imageEnabled = image;
}

bool LinuxClipboard::SendFeatureConfig() {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    Impl& im = *impl_;
    if (im.opt.is_host) return false;  // the host never announces (dart parity)
    ++im.configSeq;
    std::vector<uint8_t> buf(12, 0);
    buf[0] = kKindFeatureConfig;
    PutU32(buf, 1, static_cast<uint32_t>(im.configSeq));
    buf[5] = im.clipboardEnabled ? 1 : 0;
    buf[6] = 0;  // file transfer unsupported on Linux MVP
    buf[7] = 0;  // FileTransferDirection.bidirectional
    PutU16(buf, 8, 512);
    PutU16(buf, 10, 16);
    return im.Send(buf);
}

bool LinuxClipboard::SendText(const std::string& utf8) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    return impl_->DoSendText(utf8);
}

bool LinuxClipboard::SendImageBmp(const std::vector<uint8_t>& bmp) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    return impl_->DoSendImageBmp(bmp);
}

bool LinuxClipboard::CanSendClipboard() const {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    return impl_->CanSendClipboard();
}

void LinuxClipboard::SetTextSink(std::function<void(const std::string&)> sink) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    impl_->textSink = std::move(sink);
}

void LinuxClipboard::SetImageSink(std::function<void(const std::vector<uint8_t>&)> sink) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    impl_->imageSink = std::move(sink);
}

LinuxClipboard::Stats LinuxClipboard::stats() const {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    return impl_->stats;
}

}  // namespace linux_host
}  // namespace osmium
