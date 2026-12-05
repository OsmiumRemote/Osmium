#pragma once

#include "LinuxFrameSink.h"
#include "VideoReassembler.h"

#include <atomic>
#include <mutex>

struct AVCodecContext;
struct SwsContext;

namespace osmium::mobile {

class LinuxFrameSink;
std::shared_ptr<LinuxFrameSink> AcquireLinuxFrameSink(int64_t id);

class LinuxVideoDecoder {
public:
    ~LinuxVideoDecoder();
    void SetSurface(std::shared_ptr<LinuxFrameSink> surface);
    void Release();
    uint32_t DecodeAndRender(const AssembledVideoFrame&, uint32_t& decodeUs,
                             bool hasBacklog = false, uint64_t* renderedCaptureUs = nullptr);
    uint32_t DrainPendingOutput(uint32_t& decodeUs, uint64_t* renderedCaptureUs = nullptr);
    void RecoverCodec(bool hardRebuild);
    uint32_t GetWidth() const { return width_.load(); }
    uint32_t GetHeight() const { return height_.load(); }
    uint8_t GetCodecId() const { return codecId_.load(); }
    bool HasSurface() const { return hasSurface_.load(); }
    bool HasInFlightFrames() const { return false; }
    bool IsWaitingForKeyFrame() const { return waitForKey_.load(); }
    bool ConsumeSurfaceStale() { return false; }
    void ResyncAtNextKeyFrame() { waitForKey_.store(true); }

private:
    void ResetLocked();
    bool OpenLocked(uint8_t codecId);
    uint32_t DrainLocked(uint64_t* renderedCaptureUs);

    std::mutex mutex_;
    std::shared_ptr<LinuxFrameSink> surface_;
    AVCodecContext* codec_ = nullptr;
    SwsContext* converter_ = nullptr;
    std::atomic<uint32_t> width_{0};
    std::atomic<uint32_t> height_{0};
    std::atomic<uint8_t> codecId_{0};
    std::atomic<bool> hasSurface_{false};
    std::atomic<bool> waitForKey_{true};
};

} // namespace osmium::mobile
