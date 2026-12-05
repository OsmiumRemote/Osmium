#pragma once

#include "LinuxDesktop.h"

namespace osmium::linux_desktop {

struct PortalMonitor {
    DisplayInfo logical;
    std::string mappingId;
};

class WaylandCapture {
public:
    WaylandCapture();
    ~WaylandCapture();
    bool Open(int fd, const std::vector<PortalMonitor>& monitors);
    std::vector<DisplayInfo> Displays();
    bool Capture(const DisplayInfo&, bool withCursor, DesktopFrame&);

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace osmium::linux_desktop
