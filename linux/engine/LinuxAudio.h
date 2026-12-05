// LinuxAudio.h — Osmium Linux controlled-host system audio capture.
//
// Responsibilities: PulseAudio monitor source (default sink loopback) -> CPU
// PCM -> libswresample (unified 48 kHz float stereo) -> Opus 20 ms frames with
// the RED-redundancy bookkeeping of the Windows reference
// (native/osmium-engine/src/HostAudioCapture.cpp). The encoded callback
// mirrors HostAudioCapture::EncodedAudioCallback so the wire packing in
// LinuxHost.cpp stays diffable against OsmiumEngine.cpp.
//
// MVP scope: host -> client system audio only. The client-mic playback path
// (virtual PulseAudio source, the UsbIpVirtualDevices equivalent) is phase 2.
#pragma once

#include <cstdint>
#include <functional>

namespace osmium {
namespace linux_host {

class LinuxAudio {
   public:
    // Same callback contract as HostAudioCapture::EncodedAudioCallback:
    // one 20 ms Opus frame plus the previous frame for RED redundancy
    // (prevOpusData == nullptr / prevBytes == 0 when there is none).
    using EncodedAudioCallback = std::function<void(const uint8_t* opusData, int bytes,
                                                    int sampleCount, uint64_t captureTimeUs,
                                                    uint8_t audioFlags, const uint8_t* prevOpusData,
                                                    int prevBytes)>;

    LinuxAudio() = default;
    ~LinuxAudio();

    // Spawns the capture thread. Safe to call again after Stop().
    bool Start(EncodedAudioCallback callback);
    void RequestStop();  // async hint; Stop() joins
    void Stop();

    void SetPaused(bool paused);          // AudioControl.muted semantics
    void SetTargetBitrateKbps(int kbps);  // AudioControl.targetBitrateKbps
    void SetRedundancyEnabled(bool enabled);
    void SetExpectedLossPerc(int perc);   // Opus in-band FEC loss estimate
    // Output channel count (1 = mono, 2 = stereo). Takes effect on next Start.
    void SetOutputChannels(int channels);

   private:
    struct Impl;
    Impl* impl_ = nullptr;
};

// Client-mic playback (Windows VirtualMic parity): decodes the peer's Opus
// frames and renders them to the local default sink so the people around the
// host hear the remote user.
class LinuxAudioPlayback {
   public:
    LinuxAudioPlayback() = default;
    ~LinuxAudioPlayback();

    bool Start();   // spawns the playback thread and opens the sink
    void Play(const uint8_t* opusData, int bytes);  // decode + enqueue
    void Stop();

   private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace linux_host
}  // namespace osmium
