// LinuxAudio.cpp — Osmium Linux controlled-host system audio capture.
//
// PulseAudio loopback capture via the simple API (pa_simple_read on the
// monitor source of the default sink) -> libswresample to 48 kHz float
// stereo -> Opus 20 ms frames (vendored native/deps/opus). The encoder
// setup, silence/stream state machine, soft limiter and RED redundancy
// bookkeeping are a straight port of the Windows reference
// (native/osmium-engine/src/HostAudioCapture.cpp, WASAPI loopback section);
// only the capture front-end is Linux-specific.
//
// Wire contract delivered through the callback (packed by LinuxHost.cpp):
//   AudioFrameHeader { sequence, captureTimeUs, sampleRate=48000, channels=2,
//   codecFlags=kAudioCodecFlagOpusAudioMode, sampleCount=960, payloadBytes,
//   redundantBytes } + Opus payload [+ previous Opus frame for RED].
// Flags follow the protocol: kAudioFlagStreamStart on stream (re)start,
// kAudioFlagSilenceEnd on the silence tail, kAudioFlagHasPrevRedundant when
// the RED region is present.

#include "LinuxAudio.h"

#include "OsmiumProtocol.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace proto = osmium::proto;

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <opus.h>
#include <pulse/error.h>
#include <pulse/introspect.h>
#include <pulse/mainloop.h>
#include <pulse/simple.h>
}

namespace osmium {
namespace linux_host {

namespace {

void LogLine(const char* level, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "[osmium][LinuxAudio][%s] ", level);
    std::vfprintf(stderr, fmt, ap);
    std::fputc('\n', stderr);
    va_end(ap);
}

#define LOG_INFO(...) LogLine("INFO", __VA_ARGS__)
#define LOG_WARN(...) LogLine("WARN", __VA_ARGS__)
#define LOG_ERROR(...) LogLine("ERR", __VA_ARGS__)

uint64_t NowMicros() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

uint64_t NowMillis() { return NowMicros() / 1000ULL; }

// Soft-knee limiter (verbatim from HostAudioCapture): keeps loud desktop
// mixes from clipping the Opus input without audible pumping at normal levels.
float SoftLimitSample(float x) {
    const float ax = std::fabs(x);
    if (ax <= 0.92f) return x;
    const float excess = ax - 0.92f;
    const float shaped = 0.92f + 0.075f * std::tanh(excess / 0.075f);
    return (x < 0.0f) ? -shaped : shaped;
}

// ---------------------------------------------------------------------------
// Monitor-source discovery (pa_get_server_info + pa_context_get_source_info_list):
// the loopback device of the default sink is the source named
// "<default_sink>.monitor".
// ---------------------------------------------------------------------------

struct MonitorQuery {
    std::string defaultSink;
    std::string monitorName;    // exact "<default_sink>.monitor" match
    std::string fallbackName;   // any other "*.monitor" source
    pa_sample_spec spec{};
    pa_sample_spec fallbackSpec{};
};

void ServerInfoCallback(pa_context*, const pa_server_info* info, void* userdata) {
    auto* q = static_cast<MonitorQuery*>(userdata);
    if (info && info->default_sink_name) q->defaultSink = info->default_sink_name;
}

void SourceInfoListCallback(pa_context*, const pa_source_info* info, int eol, void* userdata) {
    if (eol || !info || !info->name) return;
    auto* q = static_cast<MonitorQuery*>(userdata);
    const std::string name = info->name;
    const bool isMonitor =
        name.size() > 8 && name.compare(name.size() - 8, 8, ".monitor") == 0;
    if (!isMonitor) return;
    if (!q->defaultSink.empty() && name == q->defaultSink + ".monitor") {
        q->monitorName = name;
        q->spec = info->sample_spec;
    } else if (q->fallbackName.empty()) {
        q->fallbackName = name;
        q->fallbackSpec = info->sample_spec;
    }
}

// Pump the pa_mainloop until `op` completes (bounded wait; the caller is the
// dedicated capture thread, so blocking here is fine).
bool WaitOperation(pa_mainloop* loop, pa_operation* op) {
    if (!op) return false;
    const uint64_t deadline = NowMillis() + 3000;
    bool done = false;
    while (pa_operation_get_state(op) == PA_OPERATION_RUNNING && NowMillis() < deadline) {
        pa_mainloop_iterate(loop, 0, nullptr);
        if (pa_operation_get_state(op) == PA_OPERATION_RUNNING) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    done = pa_operation_get_state(op) == PA_OPERATION_DONE;
    pa_operation_unref(op);
    return done;
}

// Blocking resolution of the monitor source name + its native sample spec.
bool ResolveMonitorSource(MonitorQuery* out) {
    pa_mainloop* loop = pa_mainloop_new();
    if (!loop) return false;
    pa_mainloop_api* api = pa_mainloop_get_api(loop);
    pa_context* ctx = pa_context_new(api, "osmium-linux-audio-probe");
    bool ok = false;
    if (ctx && pa_context_connect(ctx, nullptr, PA_CONTEXT_NOFLAGS, nullptr) >= 0) {
        const uint64_t deadline = NowMillis() + 3000;
        while (NowMillis() < deadline) {
            const pa_context_state_t st = pa_context_get_state(ctx);
            if (st == PA_CONTEXT_READY) break;
            if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) break;
            pa_mainloop_iterate(loop, 1, nullptr);
        }
        if (pa_context_get_state(ctx) == PA_CONTEXT_READY) {
            MonitorQuery query;
            ok = WaitOperation(loop, pa_context_get_server_info(ctx, ServerInfoCallback, &query)) &&
                 WaitOperation(loop, pa_context_get_source_info_list(ctx, SourceInfoListCallback, &query));
            if (ok) {
                if (!query.monitorName.empty()) {
                    out->monitorName = query.monitorName;
                    out->spec = query.spec;
                } else if (!query.fallbackName.empty()) {
                    LOG_WARN("default sink monitor not found (default sink '%s'); "
                             "using fallback monitor '%s'",
                             query.defaultSink.c_str(), query.fallbackName.c_str());
                    out->monitorName = query.fallbackName;
                    out->spec = query.fallbackSpec;
                } else {
                    LOG_WARN("no monitor source found (default sink '%s')", query.defaultSink.c_str());
                    ok = false;
                }
            }
        }
    }
    if (ctx) {
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
    }
    pa_mainloop_free(loop);
    return ok;
}

}  // namespace

// ---------------------------------------------------------------------------
// LinuxAudio::Impl
// ---------------------------------------------------------------------------

struct LinuxAudio::Impl {
    std::mutex lifecycleMutex;
    EncodedAudioCallback callback;
    std::thread thread;

    std::atomic<bool> stopFlag{false};
    std::atomic<bool> paused{false};
    std::atomic<int> targetBitrateKbps{128};  // AudioControl default (AppleHost parity)
    std::atomic<bool> redundancyEnabled{true};
    std::atomic<int> expectedLossPerc{5};

    // Capture-thread resources (created/destroyed under lifecycleMutex,
    // matching HostAudioCapture's Start/Stop ownership).
    OpusEncoder* opus = nullptr;
    SwrContext* swr = nullptr;
    pa_simple* pa = nullptr;
    pa_sample_spec paSpec{};
    std::string monitorName;
    AVSampleFormat swrInFmt = AV_SAMPLE_FMT_NONE;
    int swrInRate = 0;
    int swrInChannels = 0;
    int outChannels = 2;  // 1 = mono, 2 = stereo

    void CaptureThreadProc();
    bool OpenMonitorStream();
    void CloseMonitorStream();
    bool EnsureSwsContext();
};

bool LinuxAudio::Impl::OpenMonitorStream() {
    CloseMonitorStream();
    MonitorQuery query;
    if (!ResolveMonitorSource(&query) || query.monitorName.empty()) return false;

    // Keep the source's native rate/channel layout so libswresample owns the
    // 48 kHz unification (task requirement); coerce the container format to
    // one of S16LE / float32LE which swresample consumes directly.
    pa_sample_spec ss = query.spec;
    ss.format = (query.spec.format == PA_SAMPLE_FLOAT32LE) ? PA_SAMPLE_FLOAT32LE : PA_SAMPLE_S16LE;
    if (ss.rate == 0) ss.rate = 48000;
    if (ss.channels == 0) ss.channels = 2;

    pa_buffer_attr attr{};
    attr.maxlength = static_cast<uint32_t>(-1);
    attr.fragsize = static_cast<uint32_t>(pa_bytes_per_second(&ss) / 50);  // ~20 ms
    int err = 0;
    pa = pa_simple_new(nullptr, "osmium-linux-audio", PA_STREAM_RECORD, query.monitorName.c_str(),
                       "Osmium system audio capture", &ss, nullptr, &attr, &err);
    if (!pa) {
        LOG_WARN("pa_simple_new(%s) failed: %s", query.monitorName.c_str(), pa_strerror(err));
        return false;
    }
    paSpec = ss;
    monitorName = query.monitorName;
    LOG_INFO("monitor capture started: %s (%u Hz, %u ch, fmt=%d) -> 48 kHz Opus",
             monitorName.c_str(), ss.rate, ss.channels, static_cast<int>(ss.format));
    return true;
}

void LinuxAudio::Impl::CloseMonitorStream() {
    if (pa) {
        pa_simple_free(pa);
        pa = nullptr;
    }
}

bool LinuxAudio::Impl::EnsureSwsContext() {
    const AVSampleFormat inFmt =
        (paSpec.format == PA_SAMPLE_FLOAT32LE) ? AV_SAMPLE_FMT_FLT : AV_SAMPLE_FMT_S16;
    if (swr && swrInFmt == inFmt && swrInRate == static_cast<int>(paSpec.rate) &&
        swrInChannels == static_cast<int>(paSpec.channels)) {
        return true;
    }
    if (swr) {
        swr_free(&swr);
        swr = nullptr;
    }
    AVChannelLayout outLayout{};
    AVChannelLayout inLayout{};
    av_channel_layout_default(&outLayout, outChannels);
    av_channel_layout_default(&inLayout, paSpec.channels);
    if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLT, 48000, &inLayout, inFmt,
                            static_cast<int>(paSpec.rate), 0, nullptr) < 0) {
        swr = nullptr;
        LOG_ERROR("swr_alloc_set_opts2 failed (%u Hz, %u ch)", paSpec.rate, paSpec.channels);
        return false;
    }
    // Same headroom policy as HostAudioCapture's WASAPI path.
    av_opt_set_double(swr, "rematrix_maxval", 1.0, 0);
    if (swr_init(swr) < 0) {
        swr_free(&swr);
        swr = nullptr;
        LOG_ERROR("swr_init failed (%u Hz, %u ch)", paSpec.rate, paSpec.channels);
        return false;
    }
    swrInFmt = inFmt;
    swrInRate = static_cast<int>(paSpec.rate);
    swrInChannels = static_cast<int>(paSpec.channels);
    return true;
}

void LinuxAudio::Impl::CaptureThreadProc() {
    // Opus encoder — parameter set copied from HostAudioCapture
    // (48 kHz stereo AUDIO application, fullband VBR+cVBR with in-band FEC).
    int opusErr = OPUS_OK;
    opus = opus_encoder_create(48000, outChannels, OPUS_APPLICATION_AUDIO, &opusErr);
    if (!opus || opusErr != OPUS_OK) {
        LOG_ERROR("opus_encoder_create failed: %d", opusErr);
        return;
    }
    int appliedBitrateKbps = std::clamp(targetBitrateKbps.load(), 64, 320);
    int appliedLossPerc = std::clamp(expectedLossPerc.load(), 0, 30);
    opus_encoder_ctl(opus, OPUS_SET_BITRATE(appliedBitrateKbps * 1000));
    opus_encoder_ctl(opus, OPUS_SET_COMPLEXITY(8));
    opus_encoder_ctl(opus, OPUS_SET_MAX_BANDWIDTH(OPUS_BANDWIDTH_FULLBAND));
    opus_encoder_ctl(opus, OPUS_SET_VBR(1));
    opus_encoder_ctl(opus, OPUS_SET_VBR_CONSTRAINT(1));
    opus_encoder_ctl(opus, OPUS_SET_INBAND_FEC(1));
    opus_encoder_ctl(opus, OPUS_SET_PACKET_LOSS_PERC(appliedLossPerc));
    opus_encoder_ctl(opus, OPUS_SET_DTX(0));

    // 20 ms frames at 48 kHz: 960 samples x 2 interleaved float channels.
    constexpr int kFrameSamples = 960;
    const size_t kFrameFloats = static_cast<size_t>(kFrameSamples) * outChannels;
    constexpr uint32_t kSilenceTailFrames = 75;  // 1.5 s tail before SilenceEnd
    std::vector<float> encodeFloatFrame(kFrameFloats);
    std::vector<float> pcmFifo;
    pcmFifo.reserve(kFrameFloats * 8);
    size_t fifoReadPos = 0;
    std::vector<float> resampled(4096 * outChannels);
    std::vector<uint8_t> readBuf;
    uint8_t opusBuf[1500]{};
    uint8_t prevOpusBuf[1500]{};
    int prevOpusLen = 0;
    bool streamActive = false;
    uint32_t consecutiveSilentFrames = kSilenceTailFrames;

    auto applyDynamicEncoderParams = [&]() {
        const int desiredKbps = targetBitrateKbps.load();
        if (std::clamp(desiredKbps, 64, 320) != appliedBitrateKbps) {
            appliedBitrateKbps = std::clamp(desiredKbps, 64, 320);
            opus_encoder_ctl(opus, OPUS_SET_BITRATE(appliedBitrateKbps * 1000));
        }
        const int desiredLoss = std::clamp(expectedLossPerc.load(), 0, 30);
        if (desiredLoss != appliedLossPerc) {
            appliedLossPerc = desiredLoss;
            opus_encoder_ctl(opus, OPUS_SET_PACKET_LOSS_PERC(appliedLossPerc));
        }
    };

    // Stream state machine — verbatim semantics from HostAudioCapture's
    // emitEncodedFloatFrame (StreamStart / SilenceEnd / RED bookkeeping).
    auto emitEncodedFloatFrame = [&](const float* srcFloats, uint64_t captureTimeUs, bool frameSilent) {
        if (paused.load(std::memory_order_acquire)) {
            streamActive = false;
            prevOpusLen = 0;
            consecutiveSilentFrames = kSilenceTailFrames;
            return;
        }

        if (!frameSilent) {
            consecutiveSilentFrames = 0;
        } else if (consecutiveSilentFrames < kSilenceTailFrames) {
            consecutiveSilentFrames++;
        }

        const bool shouldEmit = (!frameSilent || consecutiveSilentFrames <= kSilenceTailFrames) &&
                                (streamActive || !frameSilent);
        if (!shouldEmit) {
            streamActive = false;
            prevOpusLen = 0;
            return;
        }

        applyDynamicEncoderParams();

        for (size_t i = 0; i < kFrameFloats; ++i) {
            encodeFloatFrame[i] = SoftLimitSample(srcFloats[i]);
        }

        const int encoded = opus_encode_float(opus, encodeFloatFrame.data(), kFrameSamples,
                                              opusBuf, sizeof(opusBuf));
        if (encoded <= 0 || !callback) return;

        uint8_t aFlags = 0;
        if (!streamActive) {
            aFlags |= proto::kAudioFlagStreamStart;
            prevOpusLen = 0;
        }
        const bool isTailEnd = (frameSilent && consecutiveSilentFrames == kSilenceTailFrames);
        if (isTailEnd) {
            aFlags |= proto::kAudioFlagSilenceEnd;
        }

        const uint8_t* redPtr = nullptr;
        int redLen = 0;
        if (redundancyEnabled.load(std::memory_order_acquire) && prevOpusLen > 0 &&
            (aFlags & proto::kAudioFlagStreamStart) == 0 && (encoded + prevOpusLen) <= 1320) {
            aFlags |= proto::kAudioFlagHasPrevRedundant;
            redPtr = prevOpusBuf;
            redLen = prevOpusLen;
        }

        callback(opusBuf, encoded, kFrameSamples, captureTimeUs, aFlags, redPtr, redLen);

        if (isTailEnd) {
            streamActive = false;
            prevOpusLen = 0;
        } else {
            streamActive = true;
            if (encoded <= static_cast<int>(sizeof(prevOpusBuf))) {
                std::memcpy(prevOpusBuf, opusBuf, static_cast<size_t>(encoded));
                prevOpusLen = encoded;
            } else {
                prevOpusLen = 0;
            }
        }
    };

    while (!stopFlag.load(std::memory_order_acquire)) {
        if (!pa) {
            if (!OpenMonitorStream()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }
            if (!EnsureSwsContext()) {
                CloseMonitorStream();
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }
        }

        // ~20 ms of native-rate PCM per blocking read keeps pacing aligned
        // with the encoder frame size (server-side conversion handles any
        // remainder the resampler does not).
        const size_t frameBytes = pa_frame_size(&paSpec);
        const size_t chunkFrames = std::max<size_t>(1, paSpec.rate / 50);
        readBuf.resize(frameBytes * chunkFrames);
        int err = 0;
        if (pa_simple_read(pa, readBuf.data(), readBuf.size(), &err) < 0) {
            LOG_WARN("pa_simple_read failed (%s); reopening monitor stream", pa_strerror(err));
            CloseMonitorStream();
            continue;
        }
        const uint64_t captureNowUs = NowMicros();

        if (paused.load(std::memory_order_acquire)) {
            // Discard while muted, but keep the read cadence (AudioControl
            // pause semantics: the stream restarts with StreamStart on resume).
            pcmFifo.clear();
            fifoReadPos = 0;
            streamActive = false;
            prevOpusLen = 0;
            consecutiveSilentFrames = kSilenceTailFrames;
            continue;
        }

        const uint8_t* inPtr[1] = {readBuf.data()};
        const int inSamples = static_cast<int>(chunkFrames);
        const int maxOut = static_cast<int>(swr_get_out_samples(swr, inSamples)) + 64;
        if (maxOut > 0) {
            if (static_cast<int>(resampled.size()) < maxOut * 2) {
                resampled.resize(static_cast<size_t>(maxOut) * 2);
            }
            uint8_t* outPtr[1] = {reinterpret_cast<uint8_t*>(resampled.data())};
            const int converted = swr_convert(swr, outPtr, maxOut, inPtr, inSamples);
            if (converted > 0) {
                pcmFifo.insert(pcmFifo.end(), resampled.data(),
                               resampled.data() + static_cast<size_t>(converted) * 2);
            }
        }

        // Catch-up drop with a short crossfade when the FIFO drifts more than
        // six frames behind (same policy as HostAudioCapture).
        const size_t avail = pcmFifo.size() - fifoReadPos;
        if (avail > kFrameFloats * 6) {
            const size_t targetPos = pcmFifo.size() - kFrameFloats * 2;
            constexpr size_t kCrossfadeSamples = 192;
            if (targetPos >= fifoReadPos + kCrossfadeSamples * 2 &&
                targetPos + kCrossfadeSamples * 2 <= pcmFifo.size()) {
                for (size_t s = 0; s < kCrossfadeSamples; ++s) {
                    const float alpha = static_cast<float>(s) / static_cast<float>(kCrossfadeSamples);
                    const size_t oldIdx = fifoReadPos + s * 2;
                    const size_t newIdx = targetPos + s * 2;
                    pcmFifo[newIdx] = pcmFifo[oldIdx] * (1.0f - alpha) + pcmFifo[newIdx] * alpha;
                    pcmFifo[newIdx + 1] = pcmFifo[oldIdx + 1] * (1.0f - alpha) + pcmFifo[newIdx + 1] * alpha;
                }
            }
            fifoReadPos = targetPos;
        }

        while (pcmFifo.size() - fifoReadPos >= kFrameFloats) {
            const float* framePtr = pcmFifo.data() + fifoReadPos;
            const uint64_t remainingSamples = static_cast<uint64_t>((pcmFifo.size() - fifoReadPos) / 2);
            const uint64_t offsetUs = (remainingSamples * 1000000ULL) / 48000ULL;
            const uint64_t frameCaptureUs =
                (captureNowUs > offsetUs) ? (captureNowUs - offsetUs) : captureNowUs;

            bool frameSilent = true;
            for (size_t i = 0; i < kFrameFloats; i += 2) {
                if (std::fabs(framePtr[i]) > 3e-5f || std::fabs(framePtr[i + 1]) > 3e-5f) {
                    frameSilent = false;
                    break;
                }
            }

            emitEncodedFloatFrame(framePtr, frameCaptureUs, frameSilent);
            fifoReadPos += kFrameFloats;
        }

        if (fifoReadPos == pcmFifo.size()) {
            pcmFifo.clear();
            fifoReadPos = 0;
        } else if (fifoReadPos >= kFrameFloats * 4) {
            pcmFifo.erase(pcmFifo.begin(), pcmFifo.begin() + static_cast<ptrdiff_t>(fifoReadPos));
            fifoReadPos = 0;
        }
    }

    CloseMonitorStream();
}

// ---------------------------------------------------------------------------
// LinuxAudio public API (lifecycle mirrors HostAudioCapture::Start/Stop)
// ---------------------------------------------------------------------------

LinuxAudio::~LinuxAudio() {
    Stop();
    delete impl_;
    impl_ = nullptr;
}

bool LinuxAudio::Start(EncodedAudioCallback callback) {
    if (!impl_) impl_ = new Impl();
    Impl* impl = impl_;
    std::lock_guard<std::mutex> lock(impl->lifecycleMutex);
    impl->stopFlag.store(true, std::memory_order_release);
    if (impl->thread.joinable()) {
        if (impl->thread.get_id() == std::this_thread::get_id()) {
            impl->thread.detach();
        } else {
            impl->thread.join();
        }
    }
    if (impl->swr) {
        swr_free(&impl->swr);
        impl->swr = nullptr;
    }
    if (impl->opus) {
        opus_encoder_destroy(impl->opus);
        impl->opus = nullptr;
    }
    impl->CloseMonitorStream();
    impl->callback = std::move(callback);
    impl->stopFlag.store(false, std::memory_order_release);
    impl->thread = std::thread(&Impl::CaptureThreadProc, impl);
    return true;
}

void LinuxAudio::RequestStop() {
    if (impl_) impl_->stopFlag.store(true, std::memory_order_release);
}

void LinuxAudio::Stop() {
    if (!impl_) return;
    Impl* impl = impl_;
    impl->stopFlag.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(impl->lifecycleMutex);
    if (impl->thread.joinable()) {
        if (impl->thread.get_id() == std::this_thread::get_id()) {
            impl->thread.detach();
        } else {
            impl->thread.join();
        }
    }
    if (impl->swr) {
        swr_free(&impl->swr);
        impl->swr = nullptr;
    }
    if (impl->opus) {
        opus_encoder_destroy(impl->opus);
        impl->opus = nullptr;
    }
    impl->CloseMonitorStream();
}

void LinuxAudio::SetPaused(bool paused) {
    if (impl_) impl_->paused.store(paused, std::memory_order_release);
}

void LinuxAudio::SetTargetBitrateKbps(int kbps) {
    if (impl_) impl_->targetBitrateKbps.store(std::clamp(kbps, 64, 320), std::memory_order_release);
}

void LinuxAudio::SetRedundancyEnabled(bool enabled) {
    if (impl_) impl_->redundancyEnabled.store(enabled, std::memory_order_release);
}

void LinuxAudio::SetOutputChannels(int channels) {
    if (impl_) impl_->outChannels = std::clamp(channels, 1, 2);
}

void LinuxAudio::SetExpectedLossPerc(int perc) {
    if (impl_) impl_->expectedLossPerc.store(std::clamp(perc, 0, 30), std::memory_order_release);
}

// ---- client-mic playback (Windows VirtualMic parity) ----

struct LinuxAudioPlayback::Impl {
    std::thread thread;
    std::mutex mutex;
    std::condition_variable readyCv;
    bool ready = false;
    bool stopping = false;
    pa_simple* stream = nullptr;
    OpusDecoder* decoder = nullptr;
    std::vector<float> pcm;
};

LinuxAudioPlayback::~LinuxAudioPlayback() { Stop(); }

bool LinuxAudioPlayback::Start() {
    if (impl_) return true;
    auto* im = new Impl();
    int err = OPUS_OK;
    im->decoder = opus_decoder_create(48000, 2, &err);
    if (!im->decoder || err != OPUS_OK) {
        LOG_ERROR("opus_decoder_create failed: %d", err);
        delete im;
        return false;
    }
    im->pcm.resize(960 * 2);
    im->thread = std::thread([im] {
        int err = 0;
        pa_sample_spec spec{};
        spec.format = PA_SAMPLE_FLOAT32LE;
        spec.rate = 48000;
        spec.channels = 2;
        pa_buffer_attr attr{};
        attr.maxlength = static_cast<uint32_t>(-1);
        attr.tlength = static_cast<uint32_t>(pa_bytes_per_second(&spec) / 50);  // 20 ms
        attr.prebuf = static_cast<uint32_t>(-1);
        attr.minreq = static_cast<uint32_t>(-1);
        pa_simple* s = pa_simple_new(nullptr, "Osmium", PA_STREAM_PLAYBACK, nullptr,
                                     "client-mic", &spec, nullptr, &attr, &err);
        {
            std::lock_guard<std::mutex> lock(im->mutex);
            im->stream = s;
            im->ready = true;
        }
        im->readyCv.notify_all();
        if (!s) {
            LOG_ERROR("pa_simple_new(playback) failed: %s", pa_strerror(err));
            return;
        }
        // The playback thread only owns the sink lifetime; Play() writes from
        // the receive thread under the same mutex.
        std::unique_lock<std::mutex> lock(im->mutex);
        im->readyCv.wait(lock, [im] { return im->stopping; });
        pa_simple_free(s);
        im->stream = nullptr;
    });
    impl_ = im;
    {
        std::unique_lock<std::mutex> lock(im->mutex);
        im->readyCv.wait(lock, [im] { return im->ready; });
    }
    return impl_->stream != nullptr;
}

void LinuxAudioPlayback::Play(const uint8_t* opusData, int bytes) {
    if (!impl_ || !opusData || bytes <= 0) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->stream || impl_->stopping) return;
    const int samples =
        opus_decode_float(impl_->decoder, opusData, bytes, impl_->pcm.data(), 960, 0);
    if (samples <= 0) return;
    pa_simple_write(impl_->stream, impl_->pcm.data(),
                    static_cast<size_t>(samples) * 2 * sizeof(float), nullptr);
}

void LinuxAudioPlayback::Stop() {
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stopping = true;
    }
    impl_->readyCv.notify_all();
    if (impl_->thread.joinable()) impl_->thread.join();
    if (impl_->decoder) opus_decoder_destroy(impl_->decoder);
    delete impl_;
    impl_ = nullptr;
}

}  // namespace linux_host
}  // namespace osmium
