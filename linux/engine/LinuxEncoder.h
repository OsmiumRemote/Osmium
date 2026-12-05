// LinuxEncoder.h — Osmium Linux host video encoding (MVP interface, 2026-12-05)
//
// Responsibility: BGRA frames → FFmpeg NVENC (H.264/HEVC/AV1) → AnnexB elementary stream.
// Mirrors Windows HostVideoEncoder.cpp (the h264/hevc/av1_nvenc candidate list and its
// rate-control/VBV/AnnexB logic) and the VideoToolbox encoding section of macOS AppleHost.mm.
// Falls back to libx264 (CPU) when NVENC is unavailable so frames always come out.
#pragma once

#include <cstdint>
#include <vector>

#include "LinuxCapture.h"

namespace osmium {
namespace linux_host {

struct EncodedPacket {
    std::vector<uint8_t> annexb;  // raw stream unit including start codes
    bool keyframe = false;
    int64_t pts_us = 0;
};

class LinuxEncoder {
   public:
    struct Config {
        int width = 1920;
        int height = 1080;
        int fps = 60;
        int bitrate_kbps = 8000;
        int codec = 1;          // 1=H264 2=HEVC 3=AV1 (matches OsmiumProtocol codecId)
        bool hdr = false;       // HEVC Main10 (phase 2)
        bool yuv444 = false;    // hevc_nvenc 444 (phase 2)
        // Encoder preference (Windows HardwarePreference parity):
        // 0=auto (NVENC then software), 1=hardware only (fail if no NVENC),
        // 2=software only (force libx264).
        int encoder = 0;
    };

    bool Init(const Config& config);
    // A single call may emit 0..N packets (encoder-internal buffering); returns false = fatal error
    bool Encode(const CapturedFrame& frame, std::vector<EncodedPacket>* out);
    void RequestIdr();          // force a keyframe on the next frame (for VideoIdrRequest / NACK)
    void Shutdown();

   private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace linux_host
}  // namespace osmium
