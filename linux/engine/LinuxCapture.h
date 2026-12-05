// LinuxCapture.h — Osmium Linux host screen capture (MVP interface, 2026-12-05)
//
// Responsibility: direct capture via org.gnome.Mutter.ScreenCast → PipeWire node → CPU BGRA frames.
// Mirrors the capture section of Windows HostCapture.cpp / macOS AppleHost.mm.
// MVP uses CPU-linear frames (copy path); dmabuf zero-copy → CUDA is deferred to phase 2 (see the TODO in the .cpp).
#pragma once

#include <cstdint>

namespace osmium {
namespace linux_host {

struct CapturedFrame {
    const uint8_t* data = nullptr;  // BGRA8 linear, stride in bytes
    int width = 0;
    int height = 0;
    int stride = 0;                 // bytes per row, may exceed width*4
    int64_t pts_us = 0;             // capture timestamp (monotonic microseconds)
    bool cursor_embedded = true;    // in Mutter metadata-cursor mode the cursor can be composited later
};

class LinuxCapture {
   public:
    // connector: nullptr / empty = primary display (Mutter connector name, e.g. "HDMI-4")
    // displayIndex: 0 = primary monitor, N>0 = Nth logical monitor (Windows HostDisplayIndex parity).
    bool Init(const char* connector, int displayIndex = 0);
    bool Start(int width, int height, int fps);
    // Blocks for the next frame; returns false on timeout (not treated as fatal)
    bool CaptureNextFrame(CapturedFrame* out, int timeout_ms);
    void Stop();
    void Shutdown();

    int width() const { return width_; }
    int height() const { return height_; }

   private:
    int width_ = 0;
    int height_ = 0;
    // Implementation details live in the .cpp (D-Bus session / pw_stream / dmabuf handles)
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace linux_host
}  // namespace osmium
