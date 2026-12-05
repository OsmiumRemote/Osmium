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

    // ---- start roundtrip ----
    const std::vector<uint8_t> manifest(msg, msg + msgLen);
    std::vector<uint8_t> start;
    if (!LinuxFileTransfer::EncodeStart(0x11223344u, 9, manifest, &start)) {
        return Fail("EncodeStart");
    }
    uint32_t t2 = 0, total = 0;
    std::vector<uint8_t> back;
    if (!LinuxFileTransfer::DecodeStart(start.data(), start.size(), &t2, &total, &back)) {
        return Fail("DecodeStart");
    }
    if (t2 != 0x11223344u || total != 9 || back != manifest) {
        return Fail("start fields");
    }

    // ---- known CRC32 vector ("123456789" -> 0xCBF43926) ----
    const char* check = "123456789";
    if (LinuxFileTransfer::Crc32(reinterpret_cast<const uint8_t*>(check), 9) != 0xCBF43926u) {
        return Fail("crc32 vector");
    }

    std::printf("file-transfer codec ok (chunk=%zu start=%zu manifest=%zu)\n", chunk.size() + 1,
                start.size(), back.size());
    return 0;
}