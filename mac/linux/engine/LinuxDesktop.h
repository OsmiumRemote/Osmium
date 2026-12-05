#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

extern "C" {
#include <libavutil/pixfmt.h>
}

namespace osmium::linux_desktop {

struct DisplayInfo {
    int x;
    int y;
    int width;
    int height;
    bool primary;
    std::string name;
    uint32_t node = 0;
};

struct DesktopFrame {
    AVPixelFormat format = AV_PIX_FMT_NONE;
    int stride = 0;
    std::vector<uint8_t> pixels;
};

class HostDesktop {
public:
    virtual ~HostDesktop() = default;
    virtual bool Available() const = 0;
    virtual std::vector<DisplayInfo> Displays() = 0;
    virtual bool Capture(const DisplayInfo&, bool withCursor, DesktopFrame&) = 0;
    virtual void Move(const DisplayInfo&, bool absolute, double x, double y) = 0;
    virtual void Key(uint16_t vk, uint16_t scan, bool down, bool extended) = 0;
    virtual void Button(unsigned index, bool down) = 0;
    virtual void Scroll(int deltaX, int deltaY) = 0;
    virtual void SyncInput(const uint8_t (&keys)[32], uint8_t mouseButtons) = 0;
    virtual void ReleaseInput() = 0;
};

std::unique_ptr<HostDesktop> OpenX11HostDesktop(bool input);
std::unique_ptr<HostDesktop> OpenWaylandHostDesktop(bool input);

__attribute__((visibility("default"))) bool IsWaylandSession();
__attribute__((visibility("default"))) int X11Permissions();
__attribute__((visibility("default"))) std::vector<DisplayInfo> X11Displays();
__attribute__((visibility("default"))) int WaylandPermissions();
__attribute__((visibility("default"))) std::vector<DisplayInfo> WaylandDisplays();
__attribute__((visibility("default"))) void RequestWaylandPermissions(bool input,
    std::function<void(const char*)> reply);
__attribute__((visibility("default"))) void ReleaseWaylandPermissions();

} // namespace osmium::linux_desktop
