// LinuxFileTransfer.cpp — Osmium Linux host file-transfer wire codec.
//
// Byte-identical to the Windows reference KindTransferStart / KindTransferChunk
// frames so an Android or Windows peer can decode what this host sends.
#include "LinuxFileTransfer.h"

#include <algorithm>
#include <cstring>
#include <mutex>

namespace osmium {
namespace linux_host {

namespace {

inline void PutU32(std::vector<uint8_t>* out, uint32_t v) {
    out->push_back(static_cast<uint8_t>(v));
    out->push_back(static_cast<uint8_t>(v >> 8));
    out->push_back(static_cast<uint8_t>(v >> 16));
    out->push_back(static_cast<uint8_t>(v >> 24));
}

inline uint32_t GetU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

uint32_t LinuxFileTransfer::Crc32(const uint8_t* data, size_t len) {
    // Table-free CRC32 (IEEE 802.3, reflected), matching the Windows
    // BinaryPrimitives-based crc32 the aux channel uses.
    static std::mutex mutex;
    static uint32_t table[256];
    static bool ready = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!ready) {
            for (uint32_t i = 0; i < 256; ++i) {
                uint32_t c = i;
                for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                table[i] = c;
            }
            ready = true;
        }
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

bool LinuxFileTransfer::EncodeStart(uint32_t transferId, uint32_t totalChunks,
                                    const std::vector<uint8_t>& manifest,
                                    std::vector<uint8_t>* out) {
    if (!out) return false;
    const size_t manifestBytes = std::min(manifest.size(), static_cast<size_t>(kChunkPayloadSize));
    out->assign(kStartHeaderBytes, 0);
    (*out)[0] = kKindTransferStart;
    std::memcpy(out->data() + 1, &transferId, 4);
    std::memcpy(out->data() + 14, &totalChunks, 4);
    const uint16_t summary = static_cast<uint16_t>(manifestBytes);
    std::memcpy(out->data() + 22, &summary, 2);
    out->insert(out->end(), manifest.begin(), manifest.begin() + manifestBytes);
    return true;
}

bool LinuxFileTransfer::EncodeChunk(uint32_t transferId, uint32_t chunkIndex,
                                    const uint8_t* payload, size_t len,
                                    std::vector<uint8_t>* out) {
    if (!out || (!payload && len > 0)) return false;
    out->assign(13, 0);
    (*out)[0] = kKindTransferChunk;
    std::memcpy(out->data() + 1, &transferId, 4);
    std::memcpy(out->data() + 5, &chunkIndex, 4);
    const uint32_t crc = Crc32(payload, len);
    std::memcpy(out->data() + 9, &crc, 4);
    out->insert(out->end(), payload, payload + len);
    return true;
}

bool LinuxFileTransfer::DecodeChunk(const uint8_t* frame, size_t len,
                                    uint32_t* transferId, uint32_t* chunkIndex,
                                    const uint8_t** payload, size_t* payloadLen) {
    if (!frame || len < 13 || frame[0] != kKindTransferChunk) return false;
    if (transferId) *transferId = GetU32(frame + 1);
    if (chunkIndex) *chunkIndex = GetU32(frame + 5);
    const uint32_t expected = GetU32(frame + 9);
    const uint8_t* body = frame + 13;
    const size_t bodyLen = len - 13;
    if (Crc32(body, bodyLen) != expected) return false;  // request retransmit
    if (payload) *payload = body;
    if (payloadLen) *payloadLen = bodyLen;
    return true;
}

bool LinuxFileTransfer::DecodeStart(const uint8_t* frame, size_t len,
                                    uint32_t* transferId, uint32_t* totalChunks,
                                    std::vector<uint8_t>* manifest) {
    if (!frame || len < kStartHeaderBytes || frame[0] != kKindTransferStart) return false;
    if (transferId) *transferId = GetU32(frame + 1);
    if (totalChunks) *totalChunks = GetU32(frame + 14);
    size_t summary = 0;
    std::memcpy(&summary, frame + 22, 2);
    const size_t avail = len - kStartHeaderBytes;
    const size_t take = std::min(summary, avail);
    if (manifest) manifest->assign(frame + kStartHeaderBytes, frame + kStartHeaderBytes + take);
    return true;
}

}  // namespace linux_host
}  // namespace osmium