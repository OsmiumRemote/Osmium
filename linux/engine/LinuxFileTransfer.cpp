// LinuxFileTransfer.cpp — Osmium Linux host file-transfer wire codec.
//
// Byte-identical to the Windows reference KindTransferStart / KindTransferChunk
// frames (src/Osmium.Core/Network/AuxTransferChannel.cs) so an Android or
// Windows peer can decode what this host sends.
#include "LinuxFileTransfer.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>

namespace osmium {
namespace linux_host {

namespace {

inline uint32_t GetU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

uint32_t LinuxFileTransfer::Crc32(const uint8_t* data, size_t len) {
    // CRC32 (IEEE 802.3, reflected, 0xEDB88320), the same polynomial the aux
    // channel's chunk checksum uses.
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

bool LinuxFileTransfer::EncodeStart(uint32_t transferId, uint8_t transferType,
                                    int64_t totalBytes, uint32_t totalChunks,
                                    int32_t itemCount, const std::string& summaryName,
                                    std::vector<uint8_t>* out) {
    if (!out) return false;
    const size_t summaryBytes =
        std::min(summaryName.size(), static_cast<size_t>(kChunkPayloadSize));
    out->assign(kStartHeaderBytes, 0);
    (*out)[0] = kKindTransferStart;
    std::memcpy(out->data() + 1, &transferId, 4);
    (*out)[5] = transferType;
    std::memcpy(out->data() + 6, &totalBytes, 8);
    std::memcpy(out->data() + 14, &totalChunks, 4);
    std::memcpy(out->data() + 18, &itemCount, 4);
    const uint16_t summary = static_cast<uint16_t>(summaryBytes);
    std::memcpy(out->data() + 22, &summary, 2);
    out->insert(out->end(), summaryName.begin(), summaryName.begin() + summaryBytes);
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
    if (Crc32(body, bodyLen) != expected) return false;  // caller retransmits
    if (payload) *payload = body;
    if (payloadLen) *payloadLen = bodyLen;
    return true;
}

bool LinuxFileTransfer::DecodeStartFull(const uint8_t* frame, size_t len, uint32_t* transferId,
                                        uint8_t* transferType, int64_t* totalBytes,
                                        uint32_t* totalChunks, int32_t* itemCount,
                                        std::string* summaryName) {
    if (!frame || len < kStartHeaderBytes || frame[0] != kKindTransferStart) return false;
    if (transferId) *transferId = GetU32(frame + 1);
    if (transferType) *transferType = frame[5];
    if (totalBytes) std::memcpy(totalBytes, frame + 6, 8);
    if (totalChunks) *totalChunks = GetU32(frame + 14);
    if (itemCount) std::memcpy(itemCount, frame + 18, 4);
    if (summaryName) {
        size_t summary = 0;
        std::memcpy(&summary, frame + 22, 2);
        const size_t avail = len - kStartHeaderBytes;
        summaryName->assign(reinterpret_cast<const char*>(frame + kStartHeaderBytes),
                            std::min(summary, avail));
    }
    return true;
}

bool LinuxFileTransfer::DecodeStart(const uint8_t* frame, size_t len,
                                    uint32_t* transferId, uint32_t* totalChunks,
                                    std::vector<uint8_t>* manifest) {
    std::string summary;
    if (!DecodeStartFull(frame, len, transferId, nullptr, nullptr, totalChunks, nullptr,
                         manifest ? &summary : nullptr)) {
        return false;
    }
    if (manifest) manifest->assign(summary.begin(), summary.end());
    return true;
}

uint32_t LinuxFileTransfer::ChunkCount(int64_t totalBytes) {
    if (totalBytes <= 0) return 0;
    const int64_t chunks = (totalBytes + static_cast<int64_t>(kChunkPayloadSize) - 1) /
                           static_cast<int64_t>(kChunkPayloadSize);
    return static_cast<uint32_t>(chunks);
}

bool LinuxFileTransfer::EncodeFileFrames(uint32_t transferId, const std::string& fileName,
                                         const std::vector<uint8_t>& bytes,
                                         std::vector<std::vector<uint8_t>>* frames) {
    if (!frames) return false;
    frames->clear();
    const uint32_t chunks = ChunkCount(static_cast<int64_t>(bytes.size()));
    std::vector<uint8_t> start;
    if (!EncodeStart(transferId, kTransferTypeFileBatch, static_cast<int64_t>(bytes.size()),
                     chunks, 1, fileName, &start)) {
        return false;
    }
    frames->push_back(std::move(start));
    for (uint32_t i = 0; i < chunks; ++i) {
        const size_t offset = static_cast<size_t>(i) * kChunkPayloadSize;
        const size_t len = std::min(kChunkPayloadSize, bytes.size() - offset);
        std::vector<uint8_t> frame;
        if (!EncodeChunk(transferId, i, bytes.data() + offset, len, &frame)) return false;
        frames->push_back(std::move(frame));
    }
    return true;
}

bool LinuxFileTransfer::DecodeFileFrames(const std::vector<std::vector<uint8_t>>& frames,
                                         std::string* fileName, std::vector<uint8_t>* bytes) {
    if (frames.empty() || !bytes) return false;
    uint32_t stTid = 0, stChunks = 0;
    uint8_t stType = 0;
    int64_t stBytes = 0;
    int32_t stItems = 0;
    std::string stName;
    if (!DecodeStartFull(frames[0].data(), frames[0].size(), &stTid, &stType, &stBytes,
                         &stChunks, &stItems, &stName)) {
        return false;
    }
    if (frames.size() != static_cast<size_t>(stChunks) + 1) return false;
    if (fileName) *fileName = stName;
    bytes->clear();
    bytes->reserve(static_cast<size_t>(stBytes));
    for (size_t i = 1; i < frames.size(); ++i) {
        uint32_t tid = 0, idx = 0;
        const uint8_t* body = nullptr;
        size_t bodyLen = 0;
        if (!DecodeChunk(frames[i].data(), frames[i].size(), &tid, &idx, &body, &bodyLen)) {
            return false;  // corrupted chunk -> retransmit
        }
        if (tid != stTid || idx != i - 1) return false;  // out of order
        bytes->insert(bytes->end(), body, body + bodyLen);
    }
    return bytes->size() == static_cast<size_t>(stBytes);
}

}  // namespace linux_host
}  // namespace osmium