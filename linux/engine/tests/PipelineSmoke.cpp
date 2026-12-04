// PipelineSmoke.cpp — Linux host MVP smoke test
//
// Exercises the real capture -> encode pipeline end to end:
//   LinuxCapture (Mutter ScreenCast direct capture, PipeWire consumer)
//     -> LinuxEncoder (FFmpeg NVENC with libx264 fallback)
// Dumps the first captured frame as a BMP for visual verification and
// prints frame/packet statistics. Standalone tool, not part of the lib.
#include <cstdint>
#include <cstdio>
#include <vector>

#include "LinuxCapture.h"
#include "LinuxEncoder.h"

using osmium::linux_host::CapturedFrame;
using osmium::linux_host::EncodedPacket;
using osmium::linux_host::LinuxCapture;
using osmium::linux_host::LinuxEncoder;

namespace {

bool WriteBmp(const char* path, const CapturedFrame& f) {
    FILE* fp = fopen(path, "wb");
    if (!fp) return false;
    const uint32_t row_bytes = static_cast<uint32_t>(f.width) * 3;
    const uint32_t pad = (4 - row_bytes % 4) % 4;
    const uint32_t data_size = (row_bytes + pad) * f.height;
    const uint32_t file_size = 54 + data_size;
    uint8_t hdr[54] = {};
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = file_size; hdr[3] = file_size >> 8; hdr[4] = file_size >> 16; hdr[5] = file_size >> 24;
    hdr[10] = 54;
    hdr[14] = 40;
    hdr[18] = f.width; hdr[19] = f.width >> 8; hdr[20] = f.width >> 16; hdr[21] = f.width >> 24;
    hdr[22] = f.height; hdr[23] = f.height >> 8; hdr[24] = f.height >> 16; hdr[25] = f.height >> 24;
    hdr[26] = 1; hdr[28] = 24;
    hdr[34] = data_size; hdr[35] = data_size >> 8; hdr[36] = data_size >> 16; hdr[37] = data_size >> 24;
    fwrite(hdr, 1, 54, fp);
    std::vector<uint8_t> row(row_bytes + pad, 0);
    for (int y = f.height - 1; y >= 0; --y) {
        const uint8_t* src = f.data + static_cast<size_t>(y) * f.stride;
        for (int x = 0; x < f.width; ++x) {
            row[x * 3 + 0] = src[x * 4 + 0];  // B
            row[x * 3 + 1] = src[x * 4 + 1];  // G
            row[x * 3 + 2] = src[x * 4 + 2];  // R
        }
        fwrite(row.data(), 1, row_bytes + pad, fp);
    }
    fclose(fp);
    return true;
}

}  // namespace

int main() {
    LinuxCapture capture;
    if (!capture.Init(nullptr)) {
        printf("SMOKE FAIL: capture init\n");
        return 1;
    }
    if (!capture.Start(1920, 1080, 30)) {
        printf("SMOKE FAIL: capture start\n");
        return 1;
    }
    printf("capture started: %dx%d\n", capture.width(), capture.height());

    LinuxEncoder encoder;
    LinuxEncoder::Config cfg;
    cfg.width = capture.width();
    cfg.height = capture.height();
    cfg.fps = 30;
    cfg.bitrate_kbps = 8000;
    cfg.codec = 1;
    if (!encoder.Init(cfg)) {
        printf("SMOKE FAIL: encoder init\n");
        return 1;
    }

    int captured = 0, packets = 0, keyframes = 0;
    int64_t bytes = 0;
    for (int i = 0; i < 30; ++i) {
        CapturedFrame frame;
        if (!capture.CaptureNextFrame(&frame, 2000)) {
            printf("frame %d: capture timeout\n", i);
            continue;
        }
        ++captured;
        if (i == 0) {
            WriteBmp("/home/luis/build/smoke_frame0.bmp", frame);
            printf("frame0 dumped: %dx%d stride=%d\n", frame.width, frame.height, frame.stride);
        }
        std::vector<EncodedPacket> out;
        if (!encoder.Encode(frame, &out)) {
            printf("SMOKE FAIL: encode at frame %d\n", i);
            return 1;
        }
        for (const auto& p : out) {
            ++packets;
            bytes += static_cast<int64_t>(p.annexb.size());
            if (p.keyframe) ++keyframes;
        }
    }
    printf("captured=%d packets=%d keyframes=%d bytes=%lld\n",
           captured, packets, keyframes, static_cast<long long>(bytes));
    encoder.Shutdown();
    capture.Shutdown();
    const bool ok = captured >= 10 && packets >= 5 && keyframes >= 1;
    printf(ok ? "SMOKE OK\n" : "SMOKE FAIL: too few frames/packets\n");
    return ok ? 0 : 1;
}
