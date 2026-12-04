// LinuxEncoder.h — Osmium Linux 被控端视频编码（MVP 接口，2026-12-05)
//
// 职责：BGRA 帧 → FFmpeg NVENC（H.264/HEVC/AV1）→ AnnexB 裸流。
// 对照 Windows HostVideoEncoder.cpp（候选表 h264/hevc/av1_nvenc 与其
// 码控/VBV/AnnexB 逻辑），macOS AppleHost.mm 的 VideoToolbox 编码段。
// 无 NVENC 时回落 libx264（CPU）保证出画面。
#pragma once

#include <cstdint>
#include <vector>

#include "LinuxCapture.h"

namespace osmium {
namespace linux_host {

struct EncodedPacket {
    std::vector<uint8_t> annexb;  // 含起始码的裸流单元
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
        int codec = 1;          // 1=H264 2=HEVC 3=AV1（与 OsmiumProtocol codecId 一致）
        bool hdr = false;       // HEVC Main10（二期）
        bool yuv444 = false;    // hevc_nvenc 444（二期）
    };

    bool Init(const Config& config);
    // 一次调用可能产出 0..N 个包（编码器内部缓冲）；返回 false = 致命错误
    bool Encode(const CapturedFrame& frame, std::vector<EncodedPacket>* out);
    void RequestIdr();          // 下一帧强制关键帧（VideoIdrRequest / NACK 用）
    void Shutdown();

   private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace linux_host
}  // namespace osmium
