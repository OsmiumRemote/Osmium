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
    bool waitingForFrame = false;

    bool Ready() const { return width > 0 && height > 0; }
};

struct DesktopFrame {
    AVPixelFormat format = AV_PIX_FMT_NONE;
    int stride = 0;
    std::vector<uint8_t> pixels;
};

/// Decodes UTF-8 into code points. Returns false when the input is not valid
/// UTF-8.
inline bool DecodeUtf8(const std::string& utf8, std::vector<uint32_t>& codePoints) {
    codePoints.clear();
    const auto* data = reinterpret_cast<const uint8_t*>(utf8.data());
    size_t offset = 0;
    while (offset < utf8.size()) {
        const uint8_t first = data[offset];
        size_t length = 0;
        uint32_t value = 0;
        if (first < 0x80) {
            length = 1;
            value = first;
        } else if ((first & 0xE0) == 0xC0) {
            length = 2;
            value = first & 0x1F;
        } else if ((first & 0xF0) == 0xE0) {
            length = 3;
            value = first & 0x0F;
        } else if ((first & 0xF8) == 0xF0) {
            length = 4;
            value = first & 0x07;
        } else {
            return false;
        }
        if (offset + length > utf8.size()) return false;
        for (size_t i = 1; i < length; ++i) {
            if ((data[offset + i] & 0xC0) != 0x80) return false;
            value = (value << 6) | (data[offset + i] & 0x3F);
        }
        codePoints.push_back(value);
        offset += length;
    }
    return true;
}

class HostDesktop {
public:
    virtual ~HostDesktop() = default;
    virtual bool Available() const = 0;
    virtual std::vector<DisplayInfo> Displays() = 0;
    virtual bool Capture(const DisplayInfo&, bool withCursor, DesktopFrame&) = 0;
    virtual void Move(const DisplayInfo&, bool absolute, double x, double y) = 0;
    virtual void Key(uint16_t vk, uint16_t scan, bool down, bool extended) = 0;
    /// Types text as if the user had entered it. Characters that have a
    /// keycode are typed one by one; the rest is pasted via the clipboard.
    virtual void Text(const std::string& utf8) = 0;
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
__attribute__((visibility("default"))) void RequestWaylandPermissions(bool input, bool remember,
    std::function<void(const char*)> reply);
__attribute__((visibility("default"))) void ReleaseWaylandPermissions();
__attribute__((visibility("default"))) void SetWaylandPermissionChangedCallback(
    std::function<void()> callback);

} // namespace osmium::linux_desktop
