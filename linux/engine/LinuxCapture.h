// LinuxCapture.h — Osmium Linux 被控端屏幕采集（MVP 接口，2026-12-05）
//
// 职责：org.gnome.Mutter.ScreenCast 直抓 → PipeWire node → CPU BGRA 帧。
// 对照 Windows HostCapture.cpp / macOS AppleHost.mm 的采集段。
// MVP 用 CPU 线性帧（拷贝路径）；dmabuf 零拷贝 → CUDA 留二期（见 .cpp 内 TODO）。
#pragma once

#include <cstdint>

namespace osmium {
namespace linux_host {

struct CapturedFrame {
    const uint8_t* data = nullptr;  // BGRA8 线性，stride 字节对齐
    int width = 0;
    int height = 0;
    int stride = 0;                 // 字节/行，可能 > width*4
    int64_t pts_us = 0;             // 采集时刻（monotonic 微秒）
    bool cursor_embedded = true;    // Mutter metadata 光标模式下可后续叠加
};

class LinuxCapture {
   public:
    // connector 传 nullptr / 空 = 主显示器（Mutter connector 名，如 "HDMI-4"）
    bool Init(const char* connector);
    bool Start(int width, int height, int fps);
    // 阻塞取下一帧；超时返回 false（不视为致命错误）
    bool CaptureNextFrame(CapturedFrame* out, int timeout_ms);
    void Stop();
    void Shutdown();

    int width() const { return width_; }
    int height() const { return height_; }

   private:
    int width_ = 0;
    int height_ = 0;
    // 实现细节放 .cpp（D-Bus session / pw_stream / dmabuf 句柄）
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace linux_host
}  // namespace osmium
