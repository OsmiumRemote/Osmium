// FileTransferSmoke.cpp — wire-codec loopback for the Linux file-transfer
// frames. Verifies that KindTransferChunk and KindTransferStart survive an
// encode -> decode roundtrip and that a corrupted chunk is rejected (the
// receiver's retransmit trigger).
#include "LinuxFileTransfer.h"

#include <cstdio>
#include <cstring>
#include <vector>

using osmium::linux_host::LinuxFileTransfer;

namespace {

int Fail(const char* what) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    return 1;
}

}  // namespace

int main() {
    // ---- chunk roundtrip ----
    const char* msg = "Osmium file transfer chunk payload 0123456789";
    const size_t msgLen = std::strlen(msg);
    std::vector<uint8_t> chunk;
    if (!LinuxFileTransfer::EncodeChunk(0xAABBCCDDu, 7, reinterpret_cast<const uint8_t*>(msg),
                                        msgLen, &chunk)) {
        return Fail("EncodeChunk");
    }
    uint32_t tid = 0, idx = 0;
    const uint8_t* payload = nullptr;
    size_t payloadLen = 0;
    if (!LinuxFileTransfer::DecodeChunk(chunk.data(), chunk.size(), &tid, &idx, &payload,
                                       &payloadLen)) {
        return Fail("DecodeChunk");
    }
    if (tid != 0xAABBCCDDu || idx != 7 || payloadLen != msgLen ||
        std::memcmp(payload, msg, payloadLen) != 0) {
        return Fail("chunk fields");
    }

    // ---- corrupted chunk must be rejected ----
    chunk.back() ^= 0xFF;
    if (LinuxFileTransfer::DecodeChunk(chunk.data(), chunk.size(), &tid, &idx, &payload,
                                       &payloadLen)) {
        return Fail("corrupted chunk accepted");
    }

    // ---- start roundtrip (full Windows layout) ----
    const std::string name = "report.pdf";
    std::vector<uint8_t> start;
    if (!LinuxFileTransfer::EncodeStart(0x11223344u, LinuxFileTransfer::kTransferTypeFileBatch,
                                        123456789LL, 9, 1, name, &start)) {
        return Fail("EncodeStart");
    }
    uint32_t t2 = 0, total = 0;
    uint8_t type = 0;
    int64_t totalBytes = 0;
    int32_t items = 0;
    std::string nameBack;
    if (!LinuxFileTransfer::DecodeStartFull(start.data(), start.size(), &t2, &type, &totalBytes,
                                           &total, &items, &nameBack)) {
        return Fail("DecodeStartFull");
    }
    if (t2 != 0x11223344u || type != LinuxFileTransfer::kTransferTypeFileBatch ||
        totalBytes != 123456789LL || total != 9 || items != 1 || nameBack != name) {
        return Fail("start fields");
    }

    // ---- sender: split a payload into frames and reassemble it ----
    std::vector<uint8_t> fileBytes(3000);
    for (size_t i = 0; i < fileBytes.size(); ++i) fileBytes[i] = static_cast<uint8_t>(i * 31);
    const uint32_t expectChunks = LinuxFileTransfer::ChunkCount(3000);
    if (expectChunks != 3) return Fail("ChunkCount(3000) != 3");

    std::vector<std::vector<uint8_t>> frames;
    if (!LinuxFileTransfer::EncodeFileFrames(0x55u, "blob.bin", fileBytes, &frames)) {
        return Fail("EncodeFileFrames");
    }
    if (frames.size() != static_cast<size_t>(expectChunks) + 1) {
        return Fail("frame count != chunks + start");
    }
    uint32_t stTid = 0, stChunks = 0;
    uint8_t stType = 0;
    int64_t stBytes = 0;
    int32_t stItems = 0;
    std::string stName;
    if (!LinuxFileTransfer::DecodeStartFull(frames[0].data(), frames[0].size(), &stTid, &stType,
                                           &stBytes, &stChunks, &stItems, &stName)) {
        return Fail("sender start decode");
    }
    if (stTid != 0x55u || stBytes != 3000 || stChunks != expectChunks ||
        stType != LinuxFileTransfer::kTransferTypeFileBatch || stName != "blob.bin") {
        return Fail("sender start fields");
    }
    std::vector<uint8_t> rebuilt;
    for (size_t i = 1; i < frames.size(); ++i) {
        uint32_t tid2 = 0, idx2 = 0;
        const uint8_t* body = nullptr;
        size_t bodyLen = 0;
        if (!LinuxFileTransfer::DecodeChunk(frames[i].data(), frames[i].size(), &tid2, &idx2,
                                           &body, &bodyLen)) {
            return Fail("sender chunk decode");
        }
        if (tid2 != 0x55u || idx2 != i - 1) return Fail("sender chunk index");
        rebuilt.insert(rebuilt.end(), body, body + bodyLen);
    }
    if (rebuilt != fileBytes) return Fail("reassembled payload mismatch");

    // ---- receiver: DecodeFileFrames reassembles the frame sequence ----
    std::string recvName;
    std::vector<uint8_t> recvBytes;
    if (!LinuxFileTransfer::DecodeFileFrames(frames, &recvName, &recvBytes)) {
        return Fail("DecodeFileFrames");
    }
    if (recvName != "blob.bin" || recvBytes != fileBytes) {
        return Fail("receiver file mismatch");
    }
    // corruption in any chunk must fail the reassembly
    auto broken = frames;
    broken[1].back() ^= 0xFF;
    std::vector<uint8_t> brokenOut;
    if (LinuxFileTransfer::DecodeFileFrames(broken, nullptr, &brokenOut)) {
        return Fail("corrupted frame accepted");
    }

    // ---- known CRC32 vector ("123456789" -> 0xCBF43926) ----
    const char* check = "123456789";
    if (LinuxFileTransfer::Crc32(reinterpret_cast<const uint8_t*>(check), 9) != 0xCBF43926u) {
        return Fail("crc32 vector");
    }

    std::printf("file-transfer codec ok (chunk=%zu start=%zu frames=%zu reassembled=%zu)\n",
                chunk.size() + 1, start.size(), frames.size(), rebuilt.size());
    return 0;
}