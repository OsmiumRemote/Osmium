/* AAudio.h — Linux stub (no-op) shim for AndroidAudioEngine.cpp
 *
 * The mobile Android audio engine targets the NDK AAudio API.  The macOS
 * engine redirects AAudio to AudioToolbox; the Linux host MVP defers audio
 * entirely, so this shim provides the same API surface as safe no-ops.
 * Stage-2: back these with the PulseAudio/PipeWire simple API.
 */
#pragma once

#include <cstdint>
#include <time.h>

using aaudio_result_t = int32_t;
using aaudio_data_callback_result_t = int32_t;
using aaudio_format_t = int32_t;

#define AAUDIO_OK 0
#define AAUDIO_ERROR_BASE -900
#define AAUDIO_ERROR_INVALID_STATE (AAUDIO_ERROR_BASE - 3)
#define AAUDIO_CALLBACK_RESULT_CONTINUE 0
#define AAUDIO_CALLBACK_RESULT_STOP 1

#define AAUDIO_DIRECTION_OUTPUT 0
#define AAUDIO_DIRECTION_INPUT 1
enum : int32_t {
    AAUDIO_FORMAT_PCM_I16 = 1,
    AAUDIO_FORMAT_PCM_FLOAT = 2,
};
/* Deprecated NDK spelling kept for older call sites. */
#define AAUDIO_FORMAT_PCM_I AAUDIO_FORMAT_PCM_I16
#define AAUDIO_SHARING_MODE_SHARED 1
#define AAUDIO_SHARING_MODE_EXCLUSIVE 2
#define AAUDIO_PERFORMANCE_MODE_NONE 10
#define AAUDIO_PERFORMANCE_MODE_LOW_LATENCY 11
#define AAUDIO_USAGE_MEDIA 1
#define AAUDIO_CONTENT_TYPE_MUSIC 2
#define AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION 7

struct AAudioStreamBuilder;
struct AAudioStream;

using AAudioStream_dataCallback = aaudio_data_callback_result_t (*)(AAudioStream*,
                                                                   void*, void*,
                                                                   int32_t);
using AAudioStream_errorCallback = void (*)(AAudioStream*, void*, aaudio_result_t);

/* Minimal live objects so no-op paths cannot null-deref. */
struct AAudioStreamBuilder {
    AAudioStream_dataCallback data_cb = nullptr;
    void* data_user = nullptr;
};
struct AAudioStream {
    int32_t buffer_capacity = 0;
    int32_t buffer_size = 0;
    int32_t frames_per_burst = 0;
    int64_t frames_written = 0;
};

inline aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** builder) {
    *builder = new AAudioStreamBuilder();
    return AAUDIO_OK;
}
inline aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder* builder) {
    delete builder;
    return AAUDIO_OK;
}
inline aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder*,
                                                      AAudioStream** stream) {
    *stream = new AAudioStream();
    return AAUDIO_OK;
}
inline aaudio_result_t AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setContentType(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder* b,
                                                AAudioStream_dataCallback cb,
                                                void* user) {
    b->data_cb = cb;
    b->data_user = user;
}
inline aaudio_result_t AAudioStreamBuilder_setDirection(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder*,
                                                            AAudioStream_errorCallback,
                                                            void*) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setFormat(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setInputPreset(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStreamBuilder_setUsage(AAudioStreamBuilder*, int32_t) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStream_close(AAudioStream* s) {
    delete s;
    return AAUDIO_OK;
}
inline int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream* s) { return s->buffer_capacity; }
inline int32_t AAudioStream_getBufferSizeInFrames(AAudioStream* s) { return s->buffer_size; }
inline int32_t AAudioStream_getFramesPerBurst(AAudioStream* s) { return s->frames_per_burst; }
inline int64_t AAudioStream_getFramesWritten(AAudioStream* s) { return s->frames_written; }
inline aaudio_result_t AAudioStream_getTimestamp(AAudioStream*, clockid_t, int64_t* framePosition,
                                                 int64_t* timeNanoseconds) {
    if (framePosition) *framePosition = 0;
    if (timeNanoseconds) *timeNanoseconds = 0;
    return AAUDIO_ERROR_INVALID_STATE;
}
inline aaudio_result_t AAudioStream_requestStart(AAudioStream*) { return AAUDIO_OK; }
inline aaudio_result_t AAudioStream_requestStop(AAudioStream*) { return AAUDIO_OK; }
inline int32_t AAudioStream_setBufferSizeInFrames(AAudioStream* s, int32_t size) {
    s->buffer_size = size;
    return size;
}
