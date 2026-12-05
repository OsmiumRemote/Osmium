// ClientDecodeSmoke.cpp — controller-side decode smoke test.
//
// Encodes a synthetic capture with LinuxEncoder, feeds the Annex-B packets to
// LinuxClientDecoder and checks that pictures come back at the right size with
// varying pixels. This is the decode half of the controller path; rendering is
// exercised by the Flutter shell.
#include "LinuxClientDecoder.h"
#include "LinuxEncoder.h"

#include <cstdio>
#include <cstring>
#include <vector>

using osmium::linux_client::DecodedFrame;
using osmium::linux_client::LinuxClientDecoder;
using osmium::linux_host::CapturedFrame;
using osmium::linux_host::EncodedPacket;
using osmium::linux_host::LinuxEncoder;

namespace {

int Fail(const char* what) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    return 1;
}

}  // namespace

int main() {
    const int W = 320, H = 180;
    LinuxEncoder encoder;
    LinuxEncoder::Config cfg;
    cfg.width = W;
    cfg.height = H;
    cfg.fps = 30;
    cfg.bitrate_kbps = 4000;
    cfg.codec = 1;  // H.264
    if (!encoder.Init(cfg)) return Fail("encoder init");

    LinuxClientDecoder decoder;
    if (!decoder.Init(1)) return Fail("decoder init");

    std::vector<uint8_t> bgra(static_cast<size_t>(W) * H * 4);
    int decodedFrames = 0;
    int packetsIn = 0;
    bool sizeOk = true;
    bool pixelsVary = false;

    for (int n = 0; n < 6; ++n) {
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const size_t o = (static_cast<size_t>(y) * W + x) * 4;
                bgra[o] = static_cast<uint8_t>((x * 3 + n * 40) & 0xFF);
                bgra[o + 1] = static_cast<uint8_t>((y * 2 + n * 20) & 0xFF);
                bgra[o + 2] = static_cast<uint8_t>((x + y + n * 10) & 0xFF);
                bgra[o + 3] = 0xFF;
            }
        }
        CapturedFrame frame;
        frame.data = bgra.data();
        frame.width = W;
        frame.height = H;
        frame.stride = W * 4;
        frame.pts_us = n * 33333LL;
        std::vector<EncodedPacket> packets;
        if (!encoder.Encode(frame, &packets)) return Fail("encode frame");
        for (const auto& p : packets) {
            ++packetsIn;
            std::vector<DecodedFrame> out;
            if (!decoder.Decode(p.annexb.data(), p.annexb.size(), p.pts_us, &out)) {
                return Fail("decode packet");
            }
            for (const auto& f : out) {
                ++decodedFrames;
                if (f.width != W || f.height != H) sizeOk = false;
                // A flat picture would be a sign the decode path is a stub.
                const uint32_t a = *reinterpret_cast<const uint32_t*>(f.bgra.data());
                const uint32_t mid =
                    *reinterpret_cast<const uint32_t*>(f.bgra.data() + f.bgra.size() / 2);
                if (a != mid) pixelsVary = true;
            }
        }
    }
    // Flush the decoder with an empty packet.
    std::vector<DecodedFrame> flush;
    decoder.Decode(nullptr, 0, 0, &flush);

    if (packetsIn == 0) return Fail("encoder produced no packets");
    if (decodedFrames == 0) return Fail("no frame decoded");
    if (!sizeOk) return Fail("decoded size mismatch");
    if (!pixelsVary) return Fail("decoded frames are flat (stub?)");

    std::printf("client decode ok (packets=%d frames=%d %dx%d)\n", packetsIn, decodedFrames, W, H);
    decoder.Shutdown();
    encoder.Shutdown();
    return 0;
}