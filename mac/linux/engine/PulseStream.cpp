#include "PulseStream.h"

#include <algorithm>
#include <string>

namespace osmium::linux_desktop {
namespace {
struct PulseLock {
    explicit PulseLock(pa_threaded_mainloop* loop) : loop(loop) { pa_threaded_mainloop_lock(loop); }
    ~PulseLock() { pa_threaded_mainloop_unlock(loop); }
    pa_threaded_mainloop* loop;
};

struct MonitorInfo {
    pa_threaded_mainloop* loop;
    std::string sink;
    std::string source;
};

void WaitFor(pa_context* context, pa_threaded_mainloop* loop, pa_operation* operation) {
    if (!operation) return;
    while (pa_operation_get_state(operation) == PA_OPERATION_RUNNING &&
           PA_CONTEXT_IS_GOOD(pa_context_get_state(context))) pa_threaded_mainloop_wait(loop);
    pa_operation_cancel(operation);
    pa_operation_unref(operation);
}

std::string DefaultMonitor(pa_context* context, pa_threaded_mainloop* loop) {
    MonitorInfo info{loop, {}, {}};
    WaitFor(context, loop, pa_context_get_server_info(context,
        [](pa_context*, const pa_server_info* server, void* user) {
            auto& info = *static_cast<MonitorInfo*>(user);
            if (server && server->default_sink_name) info.sink = server->default_sink_name;
            pa_threaded_mainloop_signal(info.loop, 0);
        }, &info));
    if (info.sink.empty()) return {};
    WaitFor(context, loop, pa_context_get_sink_info_by_name(context, info.sink.c_str(),
        [](pa_context*, const pa_sink_info* sink, int end, void* user) {
            auto& info = *static_cast<MonitorInfo*>(user);
            if (!end && sink && sink->monitor_source_name) info.source = sink->monitor_source_name;
            if (end) pa_threaded_mainloop_signal(info.loop, 0);
        }, &info));
    return info.source;
}
} // namespace

PulseStream::~PulseStream() { Close(); }

bool PulseStream::Open(Direction direction, const pa_sample_spec& spec, Callback callback) {
    if (loop_ || !pa_sample_spec_valid(&spec) || !callback) return false;
    frameBytes_ = pa_frame_size(&spec);
    sampleRate_ = spec.rate;
    callback_ = std::move(callback);
    written_.store(0);
    loop_ = pa_threaded_mainloop_new();
    if (!loop_) return false;
    context_ = pa_context_new(pa_threaded_mainloop_get_api(loop_), "Osmium");
    if (!context_ || pa_threaded_mainloop_start(loop_) < 0) return false;
    loopStarted_ = true;
    PulseLock lock(loop_);
    pa_context_set_state_callback(context_, [](pa_context*, void* user) {
        pa_threaded_mainloop_signal(static_cast<pa_threaded_mainloop*>(user), 0);
    }, loop_);
    if (pa_context_connect(context_, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0) return false;
    while (pa_context_get_state(context_) != PA_CONTEXT_READY) {
        if (!PA_CONTEXT_IS_GOOD(pa_context_get_state(context_))) return false;
        pa_threaded_mainloop_wait(loop_);
    }

    const std::string monitor = direction == Direction::Monitor ? DefaultMonitor(context_, loop_) : "";
    if (direction == Direction::Monitor && monitor.empty()) return false;
    const bool playback = direction == Direction::Playback;
    stream_ = pa_stream_new(context_, playback ? "Remote audio" : "Audio capture", &spec, nullptr);
    if (!stream_) return false;
    pa_stream_set_state_callback(stream_, [](pa_stream*, void* user) {
        pa_threaded_mainloop_signal(static_cast<pa_threaded_mainloop*>(user), 0);
    }, loop_);
    const auto fragment = static_cast<uint32_t>(sampleRate_ / 100 * frameBytes_);
    silence_.assign(fragment, 0);
    const pa_buffer_attr attributes{UINT32_MAX, 3 * fragment, UINT32_MAX, fragment, fragment};
    const auto flags = static_cast<pa_stream_flags_t>(
        PA_STREAM_START_CORKED | PA_STREAM_ADJUST_LATENCY | PA_STREAM_AUTO_TIMING_UPDATE |
        PA_STREAM_INTERPOLATE_TIMING);
    int result;
    if (playback) {
        pa_stream_set_write_callback(stream_, Write, this);
        result = pa_stream_connect_playback(stream_, nullptr, &attributes, flags, nullptr, nullptr);
    } else {
        pa_stream_set_read_callback(stream_, Read, this);
        result = pa_stream_connect_record(stream_, monitor.empty() ? nullptr : monitor.c_str(), &attributes, flags);
    }
    if (result < 0) return false;
    while (pa_stream_get_state(stream_) != PA_STREAM_READY) {
        if (!PA_STREAM_IS_GOOD(pa_stream_get_state(stream_)) ||
            !PA_CONTEXT_IS_GOOD(pa_context_get_state(context_))) return false;
        pa_threaded_mainloop_wait(loop_);
    }
    return true;
}

bool PulseStream::Start() {
    if (!stream_) return false;
    PulseLock lock(loop_);
    auto* operation = pa_stream_cork(stream_, 0, nullptr, nullptr);
    if (!operation) return false;
    pa_operation_unref(operation);
    running_ = true;
    return true;
}

void PulseStream::Close() {
    if (!loop_) return;
    if (loopStarted_) pa_threaded_mainloop_stop(loop_);
    if (stream_) {
        pa_stream_disconnect(stream_);
        pa_stream_unref(stream_);
    }
    if (context_) {
        pa_context_disconnect(context_);
        pa_context_unref(context_);
    }
    pa_threaded_mainloop_free(loop_);
    loop_ = nullptr;
    context_ = nullptr;
    stream_ = nullptr;
    loopStarted_ = false;
    running_ = false;
}

bool PulseStream::PlaybackPosition(int64_t& frames) {
    if (!stream_) return false;
    PulseLock lock(loop_);
    pa_usec_t time = 0;
    if (pa_stream_get_time(stream_, &time) != 0) return false;
    frames = std::min(written_.load(), static_cast<int64_t>(time * sampleRate_ / PA_USEC_PER_SEC));
    return true;
}

void PulseStream::Read(pa_stream* stream, size_t, void* user) {
    auto& self = *static_cast<PulseStream*>(user);
    if (!self.running_) return;
    while (pa_stream_readable_size(stream) > 0) {
        const void* data = nullptr;
        size_t bytes = 0;
        if (pa_stream_peek(stream, &data, &bytes) < 0 || bytes == 0) return;
        if (data) {
            self.callback_(const_cast<void*>(data), bytes / self.frameBytes_);
        } else {
            while (bytes >= self.frameBytes_) {
                const auto chunk = std::min(bytes, self.silence_.size());
                self.callback_(self.silence_.data(), chunk / self.frameBytes_);
                bytes -= chunk;
            }
        }
        if (pa_stream_drop(stream) < 0) return;
    }
}

void PulseStream::Write(pa_stream* stream, size_t bytes, void* user) {
    auto& self = *static_cast<PulseStream*>(user);
    if (!self.running_) return;
    while (bytes >= self.frameBytes_) {
        size_t chunk = std::min(bytes, self.silence_.size());
        void* data = nullptr;
        if (pa_stream_begin_write(stream, &data, &chunk) < 0) return;
        chunk -= chunk % self.frameBytes_;
        if (chunk == 0) {
            pa_stream_cancel_write(stream);
            return;
        }
        const auto frames = static_cast<uint32_t>(chunk / self.frameBytes_);
        self.callback_(data, frames);
        if (pa_stream_write(stream, data, chunk, nullptr, 0, PA_SEEK_RELATIVE) < 0) return;
        self.written_.fetch_add(frames);
        bytes -= chunk;
    }
}
} // namespace osmium::linux_desktop
