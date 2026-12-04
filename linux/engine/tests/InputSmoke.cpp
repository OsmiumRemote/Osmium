// InputSmoke.cpp — gamepad + multitouch injection smoke test for LinuxInput.
//
// Verifies the uinput device layer end to end:
//   1. on-demand device creation (gamepad / touch appear only after the first
//      InjectGamepad / InjectTouch)
//   2. XInput-layout gamepad reports land in the kernel as EV_KEY/ABS events
//      (BTN_SOUTH/START, hat, sticks, analog triggers)
//   3. a 10-contact Down/Move/Up/Cancel sequence lands as uinput MT events
//      (ABS_MT_SLOT / ABS_MT_TRACKING_ID / ABS_MT_POSITION_X/Y)
//   4. ReleaseAll() leaves no stuck buttons and no stuck touch contacts
//
// Verification reads the devices' /dev/input/event* nodes (uinput events are
// mirrored there for readers, same as evtest). When permissions block reading,
// the test falls back to sysfs name + capability-bit assertions and reports
// the event-level checks as skipped.

#include "../LinuxInput.h"

#include "OsmiumProtocol.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using osmium::linux_host::LinuxInput;
namespace proto = osmium::proto;

namespace {

int gFailures = 0;

void Check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++gFailures;
}

void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

std::string ReadFile(const std::string& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string out = ss.str();
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return out;
}

// Finds the event node of a uinput device by its device name prefix and
// returns both the /dev/input/eventN path and the sysfs device directory.
bool FindDevice(const std::string& namePrefix, std::string& devNode, std::string& sysfsDir) {
    DIR* dir = ::opendir("/sys/class/input");
    if (!dir) return false;
    bool found = false;
    while (dirent* entry = ::readdir(dir)) {
        const std::string name = entry->d_name;
        if (name.rfind("event", 0) != 0) continue;
        const std::string base = "/sys/class/input/" + name;
        const std::string devName = ReadFile(base + "/device/name");
        if (devName.rfind(namePrefix, 0) != 0) continue;
        devNode = "/dev/input/" + name;
        sysfsDir = base + "/device";
        found = true;  // keep the last match (newest device)
    }
    ::closedir(dir);
    return found;
}

std::vector<input_event> DrainEvents(int fd) {
    std::vector<input_event> out;
    for (;;) {
        input_event ev{};
        const ssize_t n = ::read(fd, &ev, sizeof(ev));
        if (n != static_cast<ssize_t>(sizeof(ev))) break;
        out.push_back(ev);
    }
    return out;
}

size_t CountEvents(const std::vector<input_event>& events, uint16_t type, uint16_t code,
                   int32_t value, bool matchValue) {
    size_t n = 0;
    for (const input_event& ev : events) {
        if (ev.type == type && ev.code == code && (!matchValue || ev.value == value)) ++n;
    }
    return n;
}

// sysfs capability words: hex words listed most-significant first; bit N lives
// in word[len-1 - N/64], bit N%64.
bool SysfsCapBit(const std::string& sysfsDir, const char* cap, int bit) {
    std::istringstream ss(ReadFile(sysfsDir + "/capabilities/" + cap));
    std::vector<unsigned long long> words;
    std::string token;
    while (ss >> token) words.push_back(std::strtoull(token.c_str(), nullptr, 16));
    if (words.empty()) return false;
    const size_t index = words.size() - 1 - static_cast<size_t>(bit / 64);
    if (index >= words.size()) return false;
    return (words[index] >> (bit % 64)) & 1ULL;
}

std::vector<uint8_t> MakeGamepad(uint16_t buttons, uint8_t lt, uint8_t rt, int16_t lx,
                                 int16_t ly, int16_t rx, int16_t ry) {
    proto::InputGamepadPayload pkt{};
    pkt.hdr.type = static_cast<uint8_t>(proto::AppPacketType::InputGamepad);
    pkt.controllerIndex = 0;
    pkt.connected = 1;
    pkt.buttonsMask = buttons;
    pkt.leftTrigger = lt;
    pkt.rightTrigger = rt;
    pkt.leftThumbX = lx;
    pkt.leftThumbY = ly;
    pkt.rightThumbX = rx;
    pkt.rightThumbY = ry;
    std::vector<uint8_t> bytes(sizeof(pkt));
    std::memcpy(bytes.data(), &pkt, sizeof(pkt));
    return bytes;
}

}  // namespace

int main() {
    LinuxInput input;
    Check(input.Init("smoke"), "uinput keyboard + pointer init");

    // ---- 1. on-demand device creation ----
    std::string padDev, padSys, touchDev, touchSys;
    Check(!FindDevice("Osmium Linux Gamepad", padDev, padSys), "no gamepad device before first report");
    Check(!FindDevice("Osmium Linux Touchscreen", touchDev, touchSys),
          "no touch device before first contact");

    // evdev event buffers are per-open client: create the devices with dummy
    // reports first, then open their event nodes before the real injections.
    const auto warmup = MakeGamepad(0, 0, 0, 0, 0, 0, 0);
    input.InjectGamepad(warmup.data(), warmup.size());
    proto::InputTouchPayload touch{};
    touch.hdr.type = static_cast<uint8_t>(proto::AppPacketType::InputTouch);
    touch.count = 0;
    std::vector<uint8_t> touchBytes(sizeof(touch));
    std::memcpy(touchBytes.data(), &touch, sizeof(touch));
    input.InjectTouch(touchBytes.data(), touchBytes.size());
    Check(FindDevice("Osmium Linux Gamepad", padDev, padSys), "gamepad device created on demand");
    Check(FindDevice("Osmium Linux Touchscreen", touchDev, touchSys),
          "touch device created on demand");

    const int padFd = padDev.empty() ? -1 : ::open(padDev.c_str(), O_RDONLY | O_NONBLOCK);
    const int touchFd = touchDev.empty() ? -1 : ::open(touchDev.c_str(), O_RDONLY | O_NONBLOCK);

    // ---- 2. XInput gamepad report ----
    // A(0x1000) + START(0x10) + d-pad up(0x1); triggers 128/255; sticks.
    const auto report = MakeGamepad(0x1000 | 0x0010 | 0x0001, 128, 255, 16000, -16000,
                                    -32768, 32767);
    Check(input.InjectGamepad(report.data(), report.size()), "InjectGamepad accepted");

    // ---- 3. 10-contact touch sequence ----
    touch.count = 10;
    touch.seq = 1;
    for (int i = 0; i < 10; ++i) {
        touch.contacts[i].id = static_cast<uint8_t>(i);
        touch.contacts[i].phase = static_cast<uint8_t>(proto::TouchPhase::Down);
        touch.contacts[i].x = 0.05f + 0.1f * i;
        touch.contacts[i].y = 0.25f + 0.05f * i;
    }
    std::memcpy(touchBytes.data(), &touch, sizeof(touch));
    Check(input.InjectTouch(touchBytes.data(), touchBytes.size()),
          "InjectTouch accepted (10 contacts Down)");

    // Move all 10, then Up 5 / Cancel 5.
    for (int i = 0; i < 10; ++i) {
        touch.contacts[i].phase = static_cast<uint8_t>(proto::TouchPhase::Move);
        touch.contacts[i].x = 0.6f + 0.03f * i;
        touch.contacts[i].y = 0.5f;
    }
    touch.seq = 2;
    std::memcpy(touchBytes.data(), &touch, sizeof(touch));
    input.InjectTouch(touchBytes.data(), touchBytes.size());
    for (int i = 0; i < 10; ++i) {
        touch.contacts[i].phase = static_cast<uint8_t>(
            i < 5 ? proto::TouchPhase::Up : proto::TouchPhase::Cancel);
    }
    touch.seq = 3;
    std::memcpy(touchBytes.data(), &touch, sizeof(touch));
    input.InjectTouch(touchBytes.data(), touchBytes.size());
    SleepMs(200);

    // ---- 4. event verification (or sysfs fallback) ----
    if (padFd < 0 || touchFd < 0) {
        std::printf("  note event nodes not readable (%s, %s); sysfs fallback\n",
                    padDev.c_str(), touchDev.c_str());
        Check(SysfsCapBit(padSys, "key", BTN_SOUTH), "gamepad advertises BTN_SOUTH");
        Check(SysfsCapBit(padSys, "abs", ABS_HAT0X), "gamepad advertises ABS_HAT0X");
        Check(SysfsCapBit(padSys, "ff", FF_RUMBLE), "gamepad advertises FF_RUMBLE");
        Check(SysfsCapBit(touchSys, "abs", ABS_MT_SLOT), "touch advertises ABS_MT_SLOT");
        Check(SysfsCapBit(touchSys, "abs", ABS_MT_TRACKING_ID),
              "touch advertises ABS_MT_TRACKING_ID");
    } else {
        const auto padEvents = DrainEvents(padFd);
        Check(CountEvents(padEvents, EV_KEY, BTN_SOUTH, 1, true) == 1, "BTN_SOUTH pressed");
        Check(CountEvents(padEvents, EV_KEY, BTN_START, 1, true) == 1, "BTN_START pressed");
        Check(CountEvents(padEvents, EV_ABS, ABS_HAT0Y, -1, true) == 1, "d-pad up -> HAT0Y -1");
        Check(CountEvents(padEvents, EV_ABS, ABS_Z, 128, true) == 1, "left trigger ABS_Z 128");
        Check(CountEvents(padEvents, EV_ABS, ABS_RZ, 255, true) == 1, "right trigger ABS_RZ 255");
        Check(CountEvents(padEvents, EV_ABS, ABS_X, 16000, true) == 1, "left stick X 16000");
        Check(CountEvents(padEvents, EV_ABS, ABS_RX, -32768, true) == 1, "right stick X -32768");

        const auto touchEvents = DrainEvents(touchFd);
        size_t downs = 0, ups = 0;
        for (const input_event& ev : touchEvents) {
            if (ev.type != EV_ABS || ev.code != ABS_MT_TRACKING_ID) continue;
            if (ev.value >= 0) ++downs;
            else ++ups;
        }
        Check(downs == 10, "10 contacts got MT tracking ids");
        Check(ups == 10, "5 Up + 5 Cancel released 10 tracking ids");
        Check(CountEvents(touchEvents, EV_ABS, ABS_MT_SLOT, 9, true) >= 1,
              "MT slot 9 addressed (10-point)");

        // ---- 5. release_all leaves nothing stuck ----
        // Buttons A/START are still held from report 1; three fresh contacts
        // stay open too. ReleaseAll must clear both.
        for (int i = 0; i < 3; ++i) {
            touch.contacts[i].phase = static_cast<uint8_t>(proto::TouchPhase::Down);
            touch.contacts[i].x = 0.3f + 0.1f * i;
            touch.contacts[i].y = 0.3f;
        }
        touch.count = 3;
        touch.seq = 4;
        std::memcpy(touchBytes.data(), &touch, sizeof(touch));
        input.InjectTouch(touchBytes.data(), touchBytes.size());
        SleepMs(100);
        DrainEvents(padFd);
        DrainEvents(touchFd);
        input.ReleaseAll();
        SleepMs(100);
        const auto afterPad = DrainEvents(padFd);
        const auto afterTouch = DrainEvents(touchFd);
        unsigned long keys[32]{};
        // EVIOCG* ioctls return the byte count (96), not 0, on success.
        const int keyRc = ::ioctl(padFd, EVIOCGKEY(sizeof(keys)), keys);
        bool stuck = false;
        for (size_t w = 0; w < 32; ++w) {
            if (keys[w] != 0) {
                stuck = true;
                std::printf("  note EVIOCGKEY word[%zu]=0x%lx\n", w, keys[w]);
            }
        }
        Check(keyRc > 0 && !stuck, "release_all: EVIOCGKEY reports no stuck gamepad button");
        Check(CountEvents(afterPad, EV_KEY, BTN_SOUTH, 0, true) == 1 &&
                  CountEvents(afterPad, EV_KEY, BTN_START, 0, true) == 1,
              "release_all released the held gamepad buttons");
        size_t cancelled = 0;
        for (const input_event& ev : afterTouch) {
            if (ev.type == EV_ABS && ev.code == ABS_MT_TRACKING_ID && ev.value == -1) ++cancelled;
        }
        Check(cancelled == 3, "release_all cancelled the 3 open contacts (no stuck touch)");
        Check(CountEvents(afterTouch, EV_ABS, ABS_MT_TRACKING_ID, -1, true) >= 1,
              "touch cancel events reached the kernel");
        ::close(padFd);
        ::close(touchFd);
    }

    input.Shutdown();
    std::printf("SMOKE %s (%d failures)\n", gFailures == 0 ? "PASS" : "FAIL", gFailures);
    return gFailures == 0 ? 0 : 1;
}
