// ClipboardSmoke.cpp — clipboard transfer smoke test for LinuxClipboard.
//
// Exercises the full aux_channel.dart protocol surface used by the Linux
// host clipboard MVP:
//   1. CRC32 vector check (IEEE, aux_channel.dart parity)
//   2. clipboard_image.dart BMP codec round trip (byte-identical, ~20 KB)
//   3. text + image transfers between two channel instances (chunking,
//      window 48, SACK ACKs, reassembly) — byte-identical at the sink
//   4. fileBatch (kind=3) answered with TransferCancel (unsupported)
//   5. replayed chunk of a finished transfer answered with a complete ACK
//   6. xclip write/read round trip for text and image/bmp
//   7. echo suppression: a received payload written to the local clipboard
//      must NOT bounce back through the watcher
//
// Standalone target (see the CMake list in the report); links only
// LinuxClipboard.cpp + zlib + pthread.

#include "../LinuxClipboard.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>

using osmium::linux_host::LinuxClipboard;

namespace {

int gFailures = 0;

void Check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++gFailures;
}

// Queued aux pipe between two channels (deliberately not recursive so the
// test controls delivery ordering).
struct Pipe {
    LinuxClipboard* to = nullptr;
    std::vector<std::vector<uint8_t>> queue;
    std::vector<std::vector<uint8_t>> log;  // every packet for inspection

    bool Send(const uint8_t* data, size_t len) {
        queue.emplace_back(data, data + len);
        log.emplace_back(data, data + len);
        return true;
    }
    size_t Flush() {
        size_t delivered = 0;
        while (!queue.empty()) {
            std::vector<std::vector<uint8_t>> batch;
            batch.swap(queue);
            for (const auto& packet : batch) {
                if (to) to->HandleAux(packet.data(), packet.size());
                ++delivered;
            }
        }
        return delivered;
    }
    size_t CountKind(uint8_t kind) const {
        size_t n = 0;
        for (const auto& packet : log) {
            if (!packet.empty() && packet[0] == kind) ++n;
        }
        return n;
    }
};

// 128x52x24bpp BMP (~20 KB) with deterministic pixel data. Header fields
// follow the clipboard_image.dart rebuild formula (bfSize/bfOffBits) so a
// codec round trip is byte-identical.
std::vector<uint8_t> MakeTestBmp() {
    const uint32_t width = 128, height = 52, depth = 24;
    const uint32_t rowBytes = ((width * depth + 31) / 32) * 4;
    const uint32_t pixelBytes = rowBytes * height;
    const uint32_t dibSize = 40;
    std::vector<uint8_t> bmp(14 + dibSize + pixelBytes, 0);
    bmp[0] = 0x42;
    bmp[1] = 0x4D;
    bmp[2] = static_cast<uint8_t>(bmp.size() & 0xFF);
    bmp[3] = static_cast<uint8_t>((bmp.size() >> 8) & 0xFF);
    bmp[10] = 54;  // bfOffBits = 14 + 40 (no palette)
    uint8_t* dib = bmp.data() + 14;
    dib[0] = 40;  // BITMAPINFOHEADER
    dib[4] = static_cast<uint8_t>(width & 0xFF);
    dib[5] = static_cast<uint8_t>((width >> 8) & 0xFF);
    dib[8] = static_cast<uint8_t>(height & 0xFF);
    dib[9] = static_cast<uint8_t>((height >> 8) & 0xFF);
    dib[12] = 1;   // planes
    dib[14] = static_cast<uint8_t>(depth & 0xFF);
    dib[20] = static_cast<uint8_t>(pixelBytes & 0xFF);
    dib[21] = static_cast<uint8_t>((pixelBytes >> 8) & 0xFF);
    for (size_t i = 54; i < bmp.size(); ++i) {
        // xorshift32: incompressible pixels so the DEFLATE payload keeps the
        // ~20KB size the chunk-count assertion expects.
        static uint32_t rng = 0x12345678u;
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        bmp[i] = static_cast<uint8_t>(rng & 0xFF);
    }
    return bmp;
}

bool Drive(LinuxClipboard& a, LinuxClipboard& b, Pipe& ab, Pipe& ba,
           const std::function<bool()>& done, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() +
        std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        a.Pump();
        b.Pump();
        ab.Flush();
        ba.Flush();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return done();
}

}  // namespace

int main() {
    // ---- 1. CRC32 vector ----
    Check(LinuxClipboard::Crc32(reinterpret_cast<const uint8_t*>("123456789"), 9) ==
              0xCBF43926u,
          "crc32(\"123456789\") == 0xCBF43926");

    // ---- 2. BMP codec round trip ----
    const std::vector<uint8_t> bmp = MakeTestBmp();
    Check(bmp.size() >= 20000 && bmp.size() <= 21000, "test BMP is ~20KB");
    std::vector<uint8_t> payload;
    Check(LinuxClipboard::EncodeClipboardBmp(bmp, payload), "encodeClipboardBmp ok");
    std::vector<uint8_t> decoded;
    Check(LinuxClipboard::DecodeClipboardBmp(payload, decoded), "decodeClipboardBmp ok");
    Check(decoded == bmp, "BMP codec round trip byte-identical");
    Check((payload.size() + 1159) / 1160 == 18, "20KB image spans 18 chunks");

    // ---- 3..5. protocol round trip between two channel instances ----
    LinuxClipboard::Options hostOpt;
    hostOpt.is_host = true;
    hostOpt.auto_local_clipboard = false;
    hostOpt.reliable_transport = true;
    LinuxClipboard::Options ctrlOpt;
    ctrlOpt.is_host = false;
    ctrlOpt.auto_local_clipboard = false;
    ctrlOpt.reliable_transport = true;

    Pipe ab, ba;
    LinuxClipboard host(hostOpt, [&ab](const uint8_t* d, size_t n) { return ab.Send(d, n); });
    LinuxClipboard ctrl(ctrlOpt, [&ba](const uint8_t* d, size_t n) { return ba.Send(d, n); });
    ab.to = &ctrl;
    ba.to = &host;

    std::string receivedText;
    std::vector<uint8_t> receivedBmp;
    ctrl.SetTextSink([&](const std::string& s) { receivedText = s; });
    ctrl.SetImageSink([&](const std::vector<uint8_t>& b) { receivedBmp = b; });

    // Feature negotiation: the controller announces clipboard sharing first
    // (aux_channel.dart FeatureConfig); the host answers FeatureConfigAck.
    // Controller sends travel over `ba` (ctrl -> host); host replies on `ab`.
    host.SetLocalFeatures(true, true);   // hostAllowClipboard equivalent
    ctrl.SetLocalFeatures(true, true);
    Check(ctrl.SendFeatureConfig(), "controller sends FeatureConfig");
    ba.Flush();
    ab.Flush();
    Check(ab.CountKind(2) == 1, "host answers FeatureConfigAck");
    Check(host.CanSendClipboard(), "host arms clipboard after peer config");

    // Text round trip (ASCII + multi-byte UTF-8 + 8KB payload), byte-identical.
    const std::vector<std::string> samples = {
        "hello, Osmium Linux!",
        "中文剪贴板测试 — ünïcödé ✓",
        std::string(8192, 'x') + "\nend",
    };
    bool textOk = true;
    for (const auto& sample : samples) {
        receivedText.clear();
        Check(host.SendText(sample), "host SendText accepted");
        const bool done = Drive(host, ctrl, ab, ba,
                                [&] { return receivedText == sample; }, 5000);
        textOk = textOk && done && receivedText == sample;
    }
    Check(textOk, "text round trips byte-identical (3 samples)");

    // Image round trip (20KB BMP), byte-identical after chunk/reassembly.
    receivedBmp.clear();
    Check(host.SendImageBmp(bmp), "host SendImageBmp accepted");
    Check(Drive(host, ctrl, ab, ba, [&] { return receivedBmp == bmp; }, 8000),
          "image round trip byte-identical (18 chunks, window 48)");
    Check(host.stats().chunksSent >= 18, "chunk counter observed >= 18 chunks");

    // kind=3 fileBatch must be answered with TransferCancel (kind=14).
    {
        std::vector<uint8_t> start(24 + 4, 0);
        start[0] = 10;
        start[5] = 3;  // fileBatch
        const uint64_t total = 100;
        for (int i = 0; i < 8; ++i) start[6 + i] = static_cast<uint8_t>((total >> (i * 8)) & 0xFF);
        start[14] = 1;  // totalChunks
        start[22] = 4;  // summary len
        std::memcpy(start.data() + 24, "file", 4);
        const size_t cancelsBefore = ab.CountKind(14);
        host.HandleAux(start.data(), start.size());
        ab.Flush();
        Check(ab.CountKind(14) == cancelsBefore + 1, "fileBatch (kind=3) answered with Cancel");
    }

    // ---- file transfer: send a 3000-byte file and verify it lands on disk ----
    {
        char tmpl[] = "/tmp/osmium_ft_XXXXXX";
        char* dir = mkdtemp(tmpl);
        Check(dir != nullptr, "created temp HOME for file transfer");
        if (dir) {
            setenv("HOME", dir, 1);
            mkdir((std::string(dir) + "/Downloads").c_str(), 0700);
            const std::string content(3000, 'F');
            const std::string path = std::string(dir) + "/payload.bin";
            {
                std::ofstream out(path, std::ios::binary);
                out.write(content.data(), static_cast<std::streamsize>(content.size()));
            }
            host.SetFileTransferEnabled(true);
            ctrl.SetFileTransferEnabled(true);
            std::string sendErr;
            Check(host.SendFile(path, &sendErr), "host SendFile accepted");
            const std::string expected =
                std::string(dir) + "/Downloads/osmium-received-payload.bin";
            const bool arrived = Drive(host, ctrl, ab, ba, [&] {
                std::ifstream in(expected, std::ios::binary);
                return static_cast<bool>(in);
            }, 15000);
            Check(arrived, "file transferred to disk");
            if (arrived) {
                std::ifstream in(expected, std::ios::binary);
                const std::string got((std::istreambuf_iterator<char>(in)),
                                      std::istreambuf_iterator<char>());
                Check(got == content, "file bytes byte-identical");
            }
        }
    }

    // Replay of a finished transfer's chunk: answered with a complete ACK.
    {
        std::vector<std::vector<uint8_t>> imageChunks;
        for (const auto& packet : ab.log) {
            if (!packet.empty() && packet[0] == 12) imageChunks.push_back(packet);
        }
        Check(!imageChunks.empty(), "captured chunks for replay test");
        if (!imageChunks.empty()) {
            const auto& last = imageChunks.back();
            ctrl.HandleAux(last.data(), last.size());
            ba.Flush();
            bool completeAck = false;
            for (auto it = ba.log.rbegin(); it != ba.log.rend(); ++it) {
                if (it->size() >= 18 && (*it)[0] == 13) {
                    completeAck = (*it)[17] != 0;
                    break;
                }
            }
            Check(completeAck, "replayed chunk answered with complete ACK");
        }
    }

    // ---- 6. xclip round trip ----
    const bool haveDisplay = std::getenv("DISPLAY") != nullptr;
    if (!haveDisplay) {
        std::printf("  skip xclip tests (no DISPLAY)\n");
    } else {
        const std::string text = "xclip round trip ✓ 中文";
        LinuxClipboard::WriteLocalText(text);
        std::string readBack;
        Check(LinuxClipboard::ReadLocalText(readBack) && readBack == text,
              "xclip text write/read byte-identical");
        LinuxClipboard::WriteLocalImageBmp(bmp);
        std::vector<uint8_t> bmpBack;
        Check(LinuxClipboard::ReadLocalImageBmp(bmpBack) && bmpBack == bmp,
              "xclip image/bmp write/read byte-identical");

        // ---- 7. echo suppression through the watcher ----
        Pipe c2d;
        c2d.to = &host;  // receiver replies (StartAck/Ack) must reach the host
        LinuxClipboard::Options echoOpt;
        echoOpt.is_host = true;
        echoOpt.auto_local_clipboard = true;
        echoOpt.poll_interval_ms = 200;
        LinuxClipboard receiver(echoOpt,
                                [&c2d](const uint8_t* d, size_t n) { return c2d.Send(d, n); });
        receiver.SetLocalFeatures(true, true);
        // Arm the host side by replaying the controller's FeatureConfig.
        ctrl.SetLocalFeatures(true, true);
        ctrl.SendFeatureConfig();
        ba.to = &receiver;
        ba.Flush();
        std::string echoed;
        receiver.SetTextSink([&](const std::string& s) { echoed = s; });
        Check(host.SendText("echo-suppression payload"), "host sends echo payload");
        // Host's pipe targets the original ctrl; re-route the echo payload to
        // the auto-local receiver instead.
        ab.to = &receiver;
        Check(Drive(host, receiver, ab, c2d, [&] { return echoed == "echo-suppression payload"; },
                    5000),
              "receiver got payload and wrote it locally");
        receiver.Start();
        // Give the watcher (200 ms poll) time to observe the xclip content.
        for (int i = 0; i < 30; ++i) {
            receiver.Pump();
            c2d.Flush();
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        receiver.Stop();
        std::string after;
        LinuxClipboard::ReadLocalText(after);
        Check(after == "echo-suppression payload", "xclip holds the received text (read back)");
        Check(receiver.stats().echoSuppressed >= 1,
              "watcher suppressed the echo of our own write");
        Check(receiver.stats().textSent == 0, "no clipboard payload bounced back");
    }

    std::printf("SMOKE %s (%d failures)\n", gFailures == 0 ? "PASS" : "FAIL", gFailures);
    return gFailures == 0 ? 0 : 1;
}
