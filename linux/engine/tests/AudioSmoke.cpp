// AudioSmoke.cpp — Linux host system-audio smoke test.
//
// Exercises the real audio pipeline end to end:
//   LinuxAudio (PulseAudio monitor source of the default sink -> swresample
//   48 kHz float stereo -> Opus 20 ms frames with RED bookkeeping).
//
// Captures 5 seconds of loopback audio and prints per-second frame / payload
// byte statistics. A 440 Hz tone is played on the default sink between
// seconds 1 and 3 (skipped when no playback device is available) so the
// "active frames carry far more bytes than silent frames" property is
// measurable even on a quiet machine. Standalone tool, not part of the lib.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include <pulse/error.h>
#include <pulse/simple.h>

#include "LinuxAudio.h"
#include "OsmiumProtocol.h"

using osmium::linux_host::LinuxAudio;

namespace {

uint64_t NowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

struct FrameStat {
    uint64_t wallMs;
    int bytes;
    uint8_t flags;
};

// 440 Hz sine on the default sink (float32 48 kHz stereo), amplitude kept
// low so the smoke is audible but polite. Bails out silently when playback
// is unavailable — the delta check then becomes advisory.
std::atomic<bool> g_toneAvailable{true};
void ToneThread(uint64_t startMs, uint64_t endMs) {
    pa_sample_spec ss{};
    ss.format = PA_SAMPLE_FLOAT32LE;
    ss.rate = 48000;
    ss.channels = 2;
    int err = 0;
    pa_simple* out = pa_simple_new(nullptr, "osmium-audio-smoke", PA_STREAM_PLAYBACK, nullptr,
                                   "Osmium audio smoke tone", &ss, nullptr, nullptr, &err);
    if (!out) {
        std::printf("tone playback unavailable (%s); delta check is advisory\n", pa_strerror(err));
        g_toneAvailable.store(false);
        return;
    }
    constexpr int kChunkFrames = 4800;  // 100 ms
    std::vector<float> buf(static_cast<size_t>(kChunkFrames) * 2);
    while (NowMs() < startMs) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    double phase = 0.0;
    const double step = 2.0 * M_PI * 440.0 / 48000.0;
    while (NowMs() < endMs) {
        for (int i = 0; i < kChunkFrames; ++i) {
            const float s = 0.25f * static_cast<float>(std::sin(phase));
            phase += step;
            buf[static_cast<size_t>(i) * 2] = s;
            buf[static_cast<size_t>(i) * 2 + 1] = s;
        }
        if (pa_simple_write(out, buf.data(), buf.size() * sizeof(float), nullptr) < 0) break;
    }
    pa_simple_drain(out, nullptr);
    pa_simple_free(out);
}

double AvgBytes(const std::vector<FrameStat>& stats, uint64_t fromMs, uint64_t toMs) {
    long long total = 0;
    int count = 0;
    for (const auto& s : stats) {
        if (s.wallMs >= fromMs && s.wallMs < toMs) {
            total += s.bytes;
            ++count;
        }
    }
    return count > 0 ? static_cast<double>(total) / count : 0.0;
}

}  // namespace

int main() {
    std::mutex statsMutex;
    std::vector<FrameStat> stats;
    int streamStarts = 0, silenceEnds = 0, redFrames = 0;

    LinuxAudio audio;
    audio.SetTargetBitrateKbps(128);
    audio.SetRedundancyEnabled(true);
    const uint64_t beginMs = NowMs();
    if (!audio.Start([&](const uint8_t* /*opusData*/, int bytes, int /*sampleCount*/,
                         uint64_t /*captureTimeUs*/, uint8_t flags, const uint8_t* /*prev*/,
                         int /*prevBytes*/) {
            std::lock_guard<std::mutex> lock(statsMutex);
            stats.push_back({NowMs() - beginMs, bytes, flags});
            if (flags & osmium::proto::kAudioFlagStreamStart) ++streamStarts;
            if (flags & osmium::proto::kAudioFlagSilenceEnd) ++silenceEnds;
            if (flags & osmium::proto::kAudioFlagHasPrevRedundant) ++redFrames;
        })) {
        std::printf("SMOKE FAIL: audio start\n");
        return 1;
    }

    // Tone between second 1 and second 3 of the 5 s capture window.
    std::thread tone(ToneThread, beginMs + 1000, beginMs + 3000);
    std::this_thread::sleep_for(std::chrono::milliseconds(5100));
    audio.RequestStop();
    audio.Stop();
    tone.join();

    std::lock_guard<std::mutex> lock(statsMutex);
    long long totalBytes = 0;
    for (const auto& s : stats) totalBytes += s.bytes;

    printf("frames=%zu bytes=%lld streamStarts=%d silenceEnds=%d redFrames=%d\n", stats.size(),
           totalBytes, streamStarts, silenceEnds, redFrames);
    for (int sec = 0; sec < 5; ++sec) {
        const double avg = AvgBytes(stats, static_cast<uint64_t>(sec * 1000),
                                    static_cast<uint64_t>((sec + 1) * 1000));
        int count = 0;
        for (const auto& s : stats) {
            if (s.wallMs >= static_cast<uint64_t>(sec * 1000) &&
                s.wallMs < static_cast<uint64_t>((sec + 1) * 1000)) {
                ++count;
            }
        }
        printf("  second %d: frames=%d avgPayload=%.1f B\n", sec, count, avg);
    }

    const double toneAvg = AvgBytes(stats, 1500, 2500);    // mid-tone window
    const double quietAvg = AvgBytes(stats, 0, 800) + AvgBytes(stats, 3400, 5000);
    const double quietHalf = quietAvg / 2.0;
    printf("tone-window avg=%.1f B  quiet-window avg=%.1f B\n", toneAvg, quietHalf);
    if (g_toneAvailable.load()) {
        const double ratio = quietHalf > 0.0 ? toneAvg / quietHalf : 0.0;
        printf("tone/quiet payload ratio = %.1fx -> %s\n", ratio,
               ratio >= 2.0 ? "TONE-DELTA CONFIRMED" : "TONE-DELTA NOT CONFIRMED");
    }

    // Hard criteria: the stream is silence-idle by protocol design (no
    // packets until the first signal, then a 1.5 s SilenceEnd tail), so with
    // the 2 s tone the 5 s window should yield >=150 frames carrying real
    // payloads, and the stream state machine must have round-tripped.
    const bool ok = stats.size() >= 150 && totalBytes > 1000 && streamStarts >= 1 && silenceEnds >= 1;
    printf(ok ? "SMOKE OK\n" : "SMOKE FAIL: too few frames/bytes\n");
    return ok ? 0 : 1;
}
