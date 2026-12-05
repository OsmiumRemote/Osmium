// LinuxFileTransfer.h — Osmium Linux host file-transfer wire codec.
//
// Responsibilities: encode/decode the KindTransferStart and KindTransferChunk
// frames of the Windows reference (src/Osmium.Core/Network/AuxTransferChannel.cs,
// mirrored by mobile/lib/services/session/aux_channel.dart) so the host can
// stream a file to the peer in checksummed chunks.
//
// Scope (MVP): the codec and the sender's frame layout only. The session
// channel wiring and the receiver land in later stages; keeping the frames
// byte-identical to Windows is the point of this file.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace osmium {
namespace linux_host {

class LinuxFileTransfer {
   public:
    // Wire kind tags (AuxTransferChannel.cs KindTransfer*).
    static constexpr uint8_t kKindTransferStart = 10;
    static constexpr uint8_t kKindTransferStartAck = 11;
    static constexpr uint8_t kKindTransferChunk = 12;
    static constexpr uint8_t kKindTransferAck = 13;
    static constexpr uint8_t kKindTransferCancel = 14;

    static constexpr size_t kChunkPayloadSize = 1160;
    static constexpr size_t kStartHeaderBytes = 24;  // through summary length

    // AuxTransferType (AuxTransferChannel.cs).
    static constexpr uint8_t kTransferTypeClipboardText = 1;
    static constexpr uint8_t kTransferTypeClipboardImage = 2;
    static constexpr uint8_t kTransferTypeFileBatch = 3;
    static constexpr uint8_t kTransferTypeFileClipboard = 5;

    static uint32_t Crc32(const uint8_t* data, size_t len);

    // Encodes a KindTransferStart frame, matching the Windows layout:
    //   [0] kind, [1..4] transferId, [5] transferType, [6..13] totalBytes
    //   (int64), [14..17] totalChunks, [18..21] itemCount, [22..23] summaryLen,
    //   [24..] summary UTF-8.
    static bool EncodeStart(uint32_t transferId, uint8_t transferType, int64_t totalBytes,
                            uint32_t totalChunks, int32_t itemCount,
                            const std::string& summaryName, std::vector<uint8_t>* out);

    // Chunk count for a byte length at the wire chunk size.
    static uint32_t ChunkCount(int64_t totalBytes);

    // Splits `bytes` into wire chunks and emits the Start frame followed by one
    // Chunk frame per slice. The result is exactly what the sender writes to
    // the aux channel.
    static bool EncodeFileFrames(uint32_t transferId, const std::string& fileName,
                                 const std::vector<uint8_t>& bytes,
                                 std::vector<std::vector<uint8_t>>* frames);

    // Encodes a KindTransferChunk frame: [0]=kind, [1..4]=transferId,
    // [5..8]=chunkIndex, [9..12]=crc32(payload), then payload.
    static bool EncodeChunk(uint32_t transferId, uint32_t chunkIndex,
                            const uint8_t* payload, size_t len,
                            std::vector<uint8_t>* out);

    // Decodes KindTransferChunk. Returns false on a short frame or a checksum
    // mismatch so the caller can request a retransmit.
    static bool DecodeChunk(const uint8_t* frame, size_t len, uint32_t* transferId,
                            uint32_t* chunkIndex, const uint8_t** payload,
                            size_t* payloadLen);

    // Decodes KindTransferStart into its manifest (payload) bytes.
    static bool DecodeStart(const uint8_t* frame, size_t len, uint32_t* transferId,
                            uint32_t* totalChunks, std::vector<uint8_t>* manifest);

    // Full Start decode including type/bytes/items, for the receiver path.
    static bool DecodeStartFull(const uint8_t* frame, size_t len, uint32_t* transferId,
                                uint8_t* transferType, int64_t* totalBytes,
                                uint32_t* totalChunks, int32_t* itemCount,
                                std::string* summaryName);

    // Reassembles a Start + Chunk frame sequence into the original bytes.
    // Checks each chunk's CRC and the chunkIndex order; returns false so the
    // caller can request a retransmit.
    static bool DecodeFileFrames(const std::vector<std::vector<uint8_t>>& frames,
                                 std::string* fileName, std::vector<uint8_t>* bytes);
};

}  // namespace linux_host
}  // namespace osmium