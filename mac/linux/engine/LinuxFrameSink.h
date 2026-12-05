#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace osmium::mobile {

struct LinuxPixelFrame {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
};

using LinuxFrameReady = void (*)(void*);

__attribute__((visibility("default")))
int64_t RegisterLinuxFrameSink(LinuxFrameReady notify, void* context);

__attribute__((visibility("default")))
void UnregisterLinuxFrameSink(int64_t id);

__attribute__((visibility("default")))
std::shared_ptr<const LinuxPixelFrame> CopyLinuxPixelFrame(int64_t id);

} // namespace osmium::mobile
