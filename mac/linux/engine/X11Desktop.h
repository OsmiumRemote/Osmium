#pragma once

#include "LinuxDesktop.h"
#include <array>
#include <memory>

namespace osmium::linux_desktop {

class X11Desktop {
public:
    X11Desktop();
    ~X11Desktop();
    bool Open();
    bool AllowsInput() const;
    std::vector<DisplayInfo> Displays();
    bool Capture(const DisplayInfo&, bool withCursor, DesktopFrame&);
    void Move(const DisplayInfo&, bool absolute, double x, double y);
    void Key(uint16_t vk, bool down, bool extended = false);
    void Button(unsigned index, bool down);
    void Scroll(int deltaX, int deltaY);
    void SyncInput(const uint8_t (&keys)[32], uint8_t mouseButtons);
    void ReleaseInput();

private:
    struct Connection;
    std::unique_ptr<Connection> x_;
    std::array<unsigned, 256> keys_{};
    std::array<bool, 5> buttons_{};
};

} // namespace osmium::linux_desktop
