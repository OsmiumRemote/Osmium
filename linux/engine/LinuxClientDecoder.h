// LinuxClientDecoder.h — Osmium Linux client (controlled-side viewer) video
// decoder: H.264 / HEVC / AV1 Annex-B frames -> BGRA32 frames for the Flutter
// texture path.
//
// The Windows client uses a D3D11 decode path (ClientVideoDecoder); Linux has
// no equivalent native layer in this repo, so this module owns the decoding
// half of the controller side and leaves rendering to the Flutter shell.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace osmium {
namespace linux_client {

struct DecodedFrame {
    std::vector<uint8_t> bgra;  // BGRA8 linear, tightly packed
    int width = 0;
    int height = 0;
    int64_t pts_us = 0;
};

class LinuxClientDecoder {
   public:
    // codecId: 1 = H.264, 2 = HEVC, 3 = AV1 (matches VideoCodecId).
    bool Init(int codecId);
    // Decodes one Annex-B access unit. Returns false on a decoder error so the
    // caller can request a keyframe; an empty `out` means "no picture yet".
    bool Decode(const uint8_t* annexb, size_t len, int64_t ptsUs,
                std::vector<DecodedFrame>* out);
    void RequestKeyframe();
    void Shutdown();

    int width() const;
    int height() const;

   private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace linux_client
}  // namespace osmium