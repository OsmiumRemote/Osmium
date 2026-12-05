#pragma once

#include <pulse/pulseaudio.h>

#include <atomic>
#include <functional>
#include <vector>

namespace osmium::linux_desktop {

// The system PulseAudio API also works with PipeWire's PulseAudio server.
class PulseStream {
public:
    enum class Direction { Playback, Microphone, Monitor };
    using Callback = std::function<void(void*, uint32_t)>;

    PulseStream() = default;
    ~PulseStream();
    PulseStream(const PulseStream&) = delete;
    PulseStream& operator=(const PulseStream&) = delete;
    bool Open(Direction direction, const pa_sample_spec& spec, Callback callback);
    bool Start();
    void Close();
    int64_t FramesWritten() const { return written_.load(); }
    bool PlaybackPosition(int64_t& frames);

private:
    static void Read(pa_stream*, size_t, void* self);
    static void Write(pa_stream*, size_t, void* self);

    pa_threaded_mainloop* loop_ = nullptr;
    pa_context* context_ = nullptr;
    pa_stream* stream_ = nullptr;
    Callback callback_;
    size_t frameBytes_ = 0;
    uint32_t sampleRate_ = 0;
    bool loopStarted_ = false;
    bool running_ = false;
    std::atomic<int64_t> written_{0};
    std::vector<uint8_t> silence_;
};

} // namespace osmium::linux_desktop
