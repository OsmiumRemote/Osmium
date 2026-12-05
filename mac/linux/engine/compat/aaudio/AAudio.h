#pragma once

#include "PulseStream.h"

#include <ctime>
#include <memory>
#include <new>

using aaudio_result_t = int32_t;
using aaudio_format_t = int32_t;
using aaudio_data_callback_result_t = int32_t;
constexpr int AAUDIO_OK = 0, AAUDIO_CALLBACK_RESULT_CONTINUE = 0;
constexpr int AAUDIO_DIRECTION_INPUT = 1, AAUDIO_DIRECTION_OUTPUT = 0;
constexpr int AAUDIO_FORMAT_PCM_FLOAT = 1, AAUDIO_FORMAT_PCM_I16 = 2;
constexpr int AAUDIO_PERFORMANCE_MODE_NONE = 0, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY = 1;
constexpr int AAUDIO_SHARING_MODE_SHARED = 0, AAUDIO_CONTENT_TYPE_MUSIC = 0;
constexpr int AAUDIO_USAGE_MEDIA = 0, AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION = 0;

struct AAudioStream;
using DataCallback = aaudio_data_callback_result_t (*)(AAudioStream*, void*, void*, int32_t);
using ErrorCallback = void (*)(AAudioStream*, void*, aaudio_result_t);

struct AAudioStreamBuilder {
    int32_t direction = AAUDIO_DIRECTION_OUTPUT;
    int32_t rate = 48000;
    int32_t channels = 2;
    aaudio_format_t format = AAUDIO_FORMAT_PCM_FLOAT;
    DataCallback data = nullptr;
    void* context = nullptr;
};

struct AAudioStream {
    osmium::linux_desktop::PulseStream audio;
    int32_t burst = 0;
};

inline aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** builder) {
    *builder = new (std::nothrow) AAudioStreamBuilder;
    return *builder ? AAUDIO_OK : -1;
}
inline void AAudioStreamBuilder_delete(AAudioStreamBuilder* builder) { delete builder; }
inline void AAudioStreamBuilder_setDirection(AAudioStreamBuilder* b, int32_t v) { b->direction = v; }
inline void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder* b, int32_t v) { b->rate = v; }
inline void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder* b, int32_t v) { b->channels = v; }
inline void AAudioStreamBuilder_setFormat(AAudioStreamBuilder* b, aaudio_format_t v) { b->format = v; }
inline void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder*, int32_t) {}
inline void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder*, int32_t) {}
inline void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder*, ErrorCallback, void*) {}
inline void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder* b, DataCallback fn, void* ctx) {
    b->data = fn;
    b->context = ctx;
}

inline aaudio_result_t AAudioStreamBuilder_openStream(const AAudioStreamBuilder* builder, AAudioStream** out) {
    *out = nullptr;
    auto stream = std::make_unique<AAudioStream>();
    const auto config = *builder;
    if (!config.data) return -1;
    const pa_sample_spec spec{
        config.format == AAUDIO_FORMAT_PCM_FLOAT ? PA_SAMPLE_FLOAT32NE : PA_SAMPLE_S16NE,
        static_cast<uint32_t>(config.rate), static_cast<uint8_t>(config.channels)
    };
    using Direction = osmium::linux_desktop::PulseStream::Direction;
    const auto direction = config.direction == AAUDIO_DIRECTION_INPUT ? Direction::Microphone : Direction::Playback;
    auto* handle = stream.get();
    if (!stream->audio.Open(direction, spec, [config, handle](void* pcm, uint32_t frames) {
        config.data(handle, config.context, pcm, frames);
    })) return -1;
    stream->burst = config.rate / 100;
    *out = stream.release();
    return AAUDIO_OK;
}

inline aaudio_result_t AAudioStream_requestStart(AAudioStream* s) { return s->audio.Start() ? AAUDIO_OK : -1; }
inline void AAudioStream_requestStop(AAudioStream* s) { s->audio.Close(); }
inline void AAudioStream_close(AAudioStream* s) { delete s; }
inline int32_t AAudioStream_getFramesPerBurst(AAudioStream* s) { return s->burst; }
inline int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream* s) { return 3 * s->burst; }
inline int32_t AAudioStream_getBufferSizeInFrames(AAudioStream* s) { return AAudioStream_getBufferCapacityInFrames(s); }
inline int32_t AAudioStream_setBufferSizeInFrames(AAudioStream* s, int32_t) { return AAudioStream_getBufferSizeInFrames(s); }
inline int64_t AAudioStream_getFramesWritten(AAudioStream* s) { return s->audio.FramesWritten(); }
inline aaudio_result_t AAudioStream_getTimestamp(AAudioStream* s, clockid_t clock, int64_t* frame, int64_t* nano) {
    timespec now{};
    if (!s->audio.PlaybackPosition(*frame) || clock_gettime(clock, &now) != 0) return -1;
    *nano = static_cast<int64_t>(now.tv_sec) * 1000000000 + now.tv_nsec;
    return AAUDIO_OK;
}
