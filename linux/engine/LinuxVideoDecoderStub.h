// LinuxVideoDecoderStub.h — Linux host port of AppleHost.mm toolchain.
//
// Inert client-video decoder for the shared mobile/.../OsmiumMobileApi.cpp on
// Linux. Its public surface mirrors AppleVideoDecoder.h (which mirrors
// AndroidVideoDecoder) so the shared session loop compiles unchanged; the
// Linux engine runs as the host (the controlled side) and never renders client video, so
// every method is a safe no-op that keeps the pipeline's bookkeeping sane
// (frames "consumed", no surface-stale/zero-fps watchdog churn).
//
// Header-only: the Linux engine CMake target needs no extra translation unit.
// TODO(phase 2): if a Linux *client* shell appears, back SetSurface with a
// Wayland/X11 sink and DecodeAndRender with FFmpeg software decoding.
#pragma once

#include "VideoReassembler.h"

#include <cstdint>
#include <memory>

namespace osmium {
namespace mobile {

// Stand-in for AppleFrameSink / ANativeWindow: marks the decoder as "bound to
// a surface" without presenting anything.
class LinuxFrameSink {
   public:
    LinuxFrameSink() = default;
};

// No-op analog of AcquireAppleFrameSink / AcquireSurfaceById (the "surface
// handle family" of OsmiumMobileApi.cpp). Returns a persistent inert sink so a
// client session on Linux neither crashes nor spams rebind requests.
inline std::shared_ptr<LinuxFrameSink> AcquireLinuxFrameSink(int64_t /*id*/) {
    static const std::shared_ptr<LinuxFrameSink> s_Sink = std::make_shared<LinuxFrameSink>();
    return s_Sink;
}

class LinuxVideoDecoderStub {
   public:
    LinuxVideoDecoderStub() = default;
    ~LinuxVideoDecoderStub() = default;

    LinuxVideoDecoderStub(const LinuxVideoDecoderStub&) = delete;
    LinuxVideoDecoderStub& operator=(const LinuxVideoDecoderStub&) = delete;

    void SetSurface(std::shared_ptr<LinuxFrameSink> sink) {
        m_Sink = std::move(sink);
        m_HasSurface = m_Sink != nullptr;
    }

    void Release() {
        m_Sink.reset();
        m_HasSurface = false;
        m_WaitForKeyFrame = true;
        m_Width = 0;
        m_Height = 0;
        m_CodecId = 0;
    }

    // Decodes nothing; reports the frame as consumed (return 1 = "a frame
    // reached the sink") so shared fps accounting and the self-healing
    // watchdog stay quiet if the client path is ever exercised.
    uint32_t DecodeAndRender(const AssembledVideoFrame& frame, uint32_t& outDecodeTimeUs,
                             bool hasBacklog = false,
                             uint64_t* outRenderedCaptureUs = nullptr) {
        (void)hasBacklog;
        outDecodeTimeUs = 0;
        if (outRenderedCaptureUs) *outRenderedCaptureUs = frame.captureTimeUs;
        Observe(frame);
        return 1;
    }

    // Nothing is ever pending in the stub.
    uint32_t DrainPendingOutput(uint32_t& outDecodeTimeUs,
                                uint64_t* outRenderedCaptureUs = nullptr) {
        outDecodeTimeUs = 0;
        if (outRenderedCaptureUs) *outRenderedCaptureUs = 0;
        return 0;
    }

    void RecoverCodec(bool hardRebuild) {
        if (hardRebuild) m_WaitForKeyFrame = true;
    }

    uint32_t GetWidth() const { return m_Width; }
    uint32_t GetHeight() const { return m_Height; }
    uint8_t GetCodecId() const { return m_CodecId; }
    bool IsWaitingForKeyFrame() const { return m_WaitForKeyFrame; }
    bool HasSurface() const { return m_HasSurface; }
    bool HasInFlightFrames() const { return false; }
    bool ConsumeSurfaceStale() { return false; }
    void ResyncAtNextKeyFrame() { m_WaitForKeyFrame = true; }

   private:
    void Observe(const AssembledVideoFrame& frame) {
        if (frame.width != 0) m_Width = frame.width;
        if (frame.height != 0) m_Height = frame.height;
        if (frame.codecId != 0) m_CodecId = frame.codecId;
        if (frame.isKeyFrame) m_WaitForKeyFrame = false;
    }

    std::shared_ptr<LinuxFrameSink> m_Sink;
    bool m_HasSurface = false;
    bool m_WaitForKeyFrame = true;
    uint32_t m_Width = 0;
    uint32_t m_Height = 0;
    uint8_t m_CodecId = 0;
};

}  // namespace mobile
}  // namespace osmium
