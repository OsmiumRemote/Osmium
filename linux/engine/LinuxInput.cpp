// LinuxInput.cpp — Linux host port of AppleHost.mm (input injection via
// /dev/uinput). See LinuxInput.h for the contract and TODO markers.
//
// References fused here:
//   * mac/macos/engine/AppleHost.mm      — MacKey() + CGEvent injection semantics
//   * native/osmium-engine/src/HostInputInjector.cpp — wire packet parsing and
//     held-key/button state machine (Windows SendInput version)
//   * the uinput_injector reference script — proven ioctl-level uinput details:
//     UI_DEV_SETUP struct layout, ABS 0..32767 range, REL_WHEEL +
//     REL_WHEEL_HI_RES double emit (120 = one notch), pressed-state tracking,
//     ReleaseAll() against stuck keys, dead-fd recreation.
//
// Device model: one virtual keyboard (all evdev keycodes 1..KEY_MAX) and one
// virtual pointer carrying both ABS_X/ABS_Y (absolute, for the remote
// "absolute mouse" mode) and REL_X/REL_Y + wheel axes (relative mode), which
// is the same combined device uinput_injector.py uses successfully. A virtual
// Xbox-layout gamepad (uinput FF_RUMBLE feedback included) and an
// INPUT_PROP_DIRECT multitouch screen are created on demand from the first
// InjectGamepad / InjectTouch call.

#include "LinuxInput.h"

#include "OsmiumProtocol.h"

#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace osmium {
namespace linux_host {

namespace proto = osmium::proto;

namespace {

void LogWarn(const char* fmt, ...) {
    std::fprintf(stderr, "[osmium-linux-input] ");
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

// ABS axis range used by the absolute pointer device (uinput_injector.py:
// normalized 0..1 * 32767; libinput maps the full ABS range over the desktop).
constexpr int kAbsMax = 32767;

// WHEEL_DELTA: the wire carries 120 units per notch on both axes (see
// ClientInputCapture.cpp and OsmiumMobile_SendMouseWheel); the same value is
// one conventional notch on the hi-res wheel axes (libinput convention).
constexpr int kWheelDelta = 120;

constexpr int kRetryErrnos[] = {EAGAIN, EWOULDBLOCK, EINTR};

// Wire buttonsMask -> evdev button (ClientInputCapture.cpp builds the wire
// mask; 0x400 is the guide button, 0x10/0x20 start/back).
struct PadButtonMap {
    uint16_t mask;
    uint16_t code;
};
constexpr PadButtonMap kPadButtons[] = {
    {0x1000, BTN_SOUTH},  {0x2000, BTN_EAST},   {0x4000, BTN_WEST},
    {0x8000, BTN_NORTH},  {0x0100, BTN_TL},     {0x0200, BTN_TR},
    {0x0020, BTN_SELECT}, {0x0010, BTN_START},  {0x0400, BTN_MODE},
    {0x0040, BTN_THUMBL}, {0x0080, BTN_THUMBR},
};

bool IsRetryErrno(int err) {
    for (int e : kRetryErrnos) {
        if (e == err) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// set-1 (XT) scan code -> Linux evdev keycode (non-extended block).
// The two numbering schemes share ancestry: for the main block the values are
// mostly identical (set-1 0x01..0x53 == evdev 1..83), so this table is written
// out explicitly to keep the divergences (0x56 102nd key, F11/F12, numpad
// punctuation) auditable. 0 entries are unmapped on the wire.
// ---------------------------------------------------------------------------
constexpr uint16_t kSet1Base[0x59] = {
    /* 0x00 */ 0,
    /* 0x01 */ KEY_ESC,
    /* 0x02 */ KEY_1,     /* 0x03 */ KEY_2,     /* 0x04 */ KEY_3,
    /* 0x05 */ KEY_4,     /* 0x06 */ KEY_5,     /* 0x07 */ KEY_6,
    /* 0x08 */ KEY_7,     /* 0x09 */ KEY_8,     /* 0x0A */ KEY_9,
    /* 0x0B */ KEY_0,
    /* 0x0C */ KEY_MINUS, /* 0x0D */ KEY_EQUAL, /* 0x0E */ KEY_BACKSPACE,
    /* 0x0F */ KEY_TAB,
    /* 0x10 */ KEY_Q,     /* 0x11 */ KEY_W,     /* 0x12 */ KEY_E,
    /* 0x13 */ KEY_R,     /* 0x14 */ KEY_T,     /* 0x15 */ KEY_Y,
    /* 0x16 */ KEY_U,     /* 0x17 */ KEY_I,     /* 0x18 */ KEY_O,
    /* 0x19 */ KEY_P,     /* 0x1A */ KEY_LEFTBRACE, /* 0x1B */ KEY_RIGHTBRACE,
    /* 0x1C */ KEY_ENTER, /* 0x1D */ KEY_LEFTCTRL,
    /* 0x1E */ KEY_A,     /* 0x1F */ KEY_S,     /* 0x20 */ KEY_D,
    /* 0x21 */ KEY_F,     /* 0x22 */ KEY_G,     /* 0x23 */ KEY_H,
    /* 0x24 */ KEY_J,     /* 0x25 */ KEY_K,     /* 0x26 */ KEY_L,
    /* 0x27 */ KEY_SEMICOLON, /* 0x28 */ KEY_APOSTROPHE,
    /* 0x29 */ KEY_GRAVE, /* 0x2A */ KEY_LEFTSHIFT, /* 0x2B */ KEY_BACKSLASH,
    /* 0x2C */ KEY_Z,     /* 0x2D */ KEY_X,     /* 0x2E */ KEY_C,
    /* 0x2F */ KEY_V,     /* 0x30 */ KEY_B,     /* 0x31 */ KEY_N,
    /* 0x32 */ KEY_M,     /* 0x33 */ KEY_COMMA, /* 0x34 */ KEY_DOT,
    /* 0x35 */ KEY_SLASH,
    /* 0x36 */ KEY_RIGHTSHIFT, /* 0x37 */ KEY_KPASTERISK,
    /* 0x38 */ KEY_LEFTALT, /* 0x39 */ KEY_SPACE, /* 0x3A */ KEY_CAPSLOCK,
    /* 0x3B */ KEY_F1,    /* 0x3C */ KEY_F2,    /* 0x3D */ KEY_F3,
    /* 0x3E */ KEY_F4,    /* 0x3F */ KEY_F5,    /* 0x40 */ KEY_F6,
    /* 0x41 */ KEY_F7,    /* 0x42 */ KEY_F8,    /* 0x43 */ KEY_F9,
    /* 0x44 */ KEY_F10,
    /* 0x45 */ KEY_NUMLOCK, /* 0x46 */ KEY_SCROLLLOCK,
    /* 0x47 */ KEY_KP7,   /* 0x48 */ KEY_KP8,   /* 0x49 */ KEY_KP9,
    /* 0x4A */ KEY_KPMINUS,
    /* 0x4B */ KEY_KP4,   /* 0x4C */ KEY_KP5,   /* 0x4D */ KEY_KP6,
    /* 0x4E */ KEY_KPPLUS,
    /* 0x4F */ KEY_KP1,   /* 0x50 */ KEY_KP2,   /* 0x51 */ KEY_KP3,
    /* 0x52 */ KEY_KP0,   /* 0x53 */ KEY_KPDOT,
    /* 0x54 */ 0,         /* 0x55 */ 0,
    /* 0x56 */ KEY_102ND, /* ISO "<>" key, the one real main-block divergence */
    /* 0x57 */ KEY_F11,   /* 0x58 */ KEY_F12,
};

// E0-prefixed ("extended") set-1 codes -> evdev, indexed by the low byte.
int LookupSet1Extended(uint8_t code) {
    switch (code) {
        case 0x10: return KEY_PREVIOUSSONG;
        case 0x19: return KEY_NEXTSONG;
        case 0x1C: return KEY_KPENTER;
        case 0x1D: return KEY_RIGHTCTRL;
        case 0x20: return KEY_MUTE;
        case 0x22: return KEY_PLAYPAUSE;
        case 0x24: return KEY_STOPCD;
        case 0x2E: return KEY_VOLUMEDOWN;
        case 0x30: return KEY_VOLUMEUP;
        case 0x32: return KEY_HOMEPAGE;
        case 0x35: return KEY_KPSLASH;
        case 0x37: return KEY_SYSRQ;
        case 0x38: return KEY_RIGHTALT;
        case 0x47: return KEY_HOME;
        case 0x48: return KEY_UP;
        case 0x49: return KEY_PAGEUP;
        case 0x4B: return KEY_LEFT;
        case 0x4D: return KEY_RIGHT;
        case 0x4F: return KEY_END;
        case 0x50: return KEY_DOWN;
        case 0x51: return KEY_PAGEDOWN;
        case 0x52: return KEY_INSERT;
        case 0x53: return KEY_DELETE;
        case 0x5B: return KEY_LEFTMETA;
        case 0x5C: return KEY_RIGHTMETA;
        case 0x5D: return KEY_COMPOSE;
        case 0x5E: return KEY_POWER;
        case 0x5F: return KEY_SLEEP;
        case 0x63: return KEY_WAKEUP;
        case 0x65: return KEY_SEARCH;
        case 0x66: return KEY_BOOKMARKS;
        case 0x67: return KEY_REFRESH;
        case 0x68: return KEY_STOP;
        case 0x69: return KEY_FORWARD;
        case 0x6A: return KEY_BACK;
        default: return -1;
    }
}

// Letters keep their set-1 (== evdev) positions but are not contiguous in
// evdev; indexed by 'A'..'Z' / 'a'..'z'.
constexpr uint16_t kLetterEvdev[26] = {
    KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J,
    KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T,
    KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
};

// US-layout text keysym pair: the shifted symbol shares its unshifted key.
bool LookupTextKey(uint32_t cp, uint16_t& code, bool& shift) {
    switch (cp) {
        case '\n':
        case '\r':
            code = KEY_ENTER;
            shift = false;
            return true;
        case '\t':
            code = KEY_TAB;
            shift = false;
            return true;
        case '\b':
            code = KEY_BACKSPACE;
            shift = false;
            return true;
        case 0x1B:
            code = KEY_ESC;
            shift = false;
            return true;
        default:
            break;
    }
    if (cp >= 'a' && cp <= 'z') {
        code = kLetterEvdev[cp - 'a'];
        shift = false;
        return true;
    }
    if (cp >= 'A' && cp <= 'Z') {
        code = kLetterEvdev[cp - 'A'];
        shift = true;
        return true;
    }
    if (cp >= '0' && cp <= '9') {
        code = (cp == '0') ? KEY_0 : static_cast<uint16_t>(KEY_1 + (cp - '1'));
        shift = false;
        return true;
    }
    struct Pair {
        char ch;
        uint16_t code;
        bool shift;
    };
    static constexpr Pair kPairs[] = {
        {' ', KEY_SPACE, false},     {'!', KEY_1, true},
        {'"', KEY_APOSTROPHE, true}, {'#', KEY_3, true},
        {'$', KEY_4, true},          {'%', KEY_5, true},
        {'&', KEY_7, true},          {'\'', KEY_APOSTROPHE, false},
        {'(', KEY_9, true},          {')', KEY_0, true},
        {'*', KEY_8, true},          {'+', KEY_EQUAL, true},
        {',', KEY_COMMA, false},     {'-', KEY_MINUS, false},
        {'.', KEY_DOT, false},       {'/', KEY_SLASH, false},
        {':', KEY_SEMICOLON, true},  {';', KEY_SEMICOLON, false},
        {'<', KEY_COMMA, true},      {'=', KEY_EQUAL, false},
        {'>', KEY_DOT, true},        {'?', KEY_SLASH, true},
        {'@', KEY_2, true},          {'[', KEY_LEFTBRACE, false},
        {'\\', KEY_BACKSLASH, false}, {']', KEY_RIGHTBRACE, false},
        {'^', KEY_6, true},          {'_', KEY_MINUS, true},
        {'`', KEY_GRAVE, false},     {'{', KEY_LEFTBRACE, true},
        {'|', KEY_BACKSLASH, true},  {'}', KEY_RIGHTBRACE, true},
        {'~', KEY_GRAVE, true},
    };
    for (const auto& p : kPairs) {
        if (static_cast<uint32_t>(static_cast<unsigned char>(p.ch)) == cp) {
            code = p.code;
            shift = p.shift;
            return true;
        }
    }
    return false;
}

// Strict UTF-8 decode; returns false on the first malformed sequence.
bool DecodeUtf8(const uint8_t* data, size_t len, std::vector<uint32_t>& out) {
    size_t i = 0;
    while (i < len) {
        const uint8_t b0 = data[i];
        uint32_t cp = 0;
        size_t extra = 0;
        if (b0 < 0x80) {
            cp = b0;
        } else if ((b0 & 0xE0) == 0xC0) {
            cp = b0 & 0x1F;
            extra = 1;
        } else if ((b0 & 0xF0) == 0xE0) {
            cp = b0 & 0x0F;
            extra = 2;
        } else if ((b0 & 0xF8) == 0xF0) {
            cp = b0 & 0x07;
            extra = 3;
        } else {
            return false;
        }
        if (extra > 0 && i + extra >= len) return false;
        for (size_t k = 1; k <= extra; ++k) {
            const uint8_t b = data[i + k];
            if ((b & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (b & 0x3F);
        }
        // Reject overlong encodings, surrogates and out-of-range values.
        if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) ||
            (extra == 3 && cp < 0x10000) || (cp >= 0xD800 && cp <= 0xDFFF) ||
            cp > 0x10FFFF) {
            return false;
        }
        out.push_back(cp);
        i += extra + 1;
    }
    return true;
}

// Defensive fallback: the packet is named "UnicodeText" and some producer could
// send UTF-16LE, but the wire truth is UTF-8 (OsmiumMobile_SendUnicodeText,
// AppleHost.mm and HostInputInjector.cpp all decode UTF-8), so this path only
// runs when strict UTF-8 decoding fails.
bool DecodeUtf16Le(const uint8_t* data, size_t len, std::vector<uint32_t>& out) {
    if (len % 2 != 0) return false;
    for (size_t i = 0; i + 1 < len; i += 2) {
        uint32_t u = static_cast<uint32_t>(data[i]) |
                     (static_cast<uint32_t>(data[i + 1]) << 8);
        if (u >= 0xD800 && u <= 0xDBFF) {
            if (i + 3 >= len) return false;
            const uint32_t lo = static_cast<uint32_t>(data[i + 2]) |
                                (static_cast<uint32_t>(data[i + 3]) << 8);
            if (lo < 0xDC00 || lo > 0xDFFF) return false;
            out.push_back(0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00));
            i += 2;
        } else if (u >= 0xDC00 && u <= 0xDFFF) {
            return false;
        } else {
            out.push_back(u);
        }
    }
    return true;
}

}  // namespace

// ---------------------------------------------------------------------------
// Impl
// ---------------------------------------------------------------------------

struct LinuxInput::Impl {
    struct Ev {
        uint16_t type;
        uint16_t code;
        int32_t value;
    };

    std::mutex mutex;
    int kbdFd = -1;
    int mouseFd = -1;
    bool ready = false;
    std::string tag;
    DisplayRect targetRect;
    int desktopW = 0;
    int desktopH = 0;

    // Device-side pressed state (both wire keys and text-injected keys) so
    // ReleaseAll() can never leave a stuck key behind.
    std::array<bool, KEY_MAX + 1> heldEvdev{};
    std::array<bool, 8> heldButtons{};  // wire button 1..8 -> index 0..7

    // VK -> evdev of currently held keys (for InputStateSync by VK bitmap).
    struct HeldVk {
        int evdev = -1;
        bool down = false;
    };
    std::array<HeldVk, 256> heldVk{};

    float relAccumX = 0.0f;
    float relAccumY = 0.0f;
    float wheelAccumX = 0.0f;
    float wheelAccumY = 0.0f;

    std::atomic<int> unmappedText{0};

    // ---- gamepad (uinput Xbox-layout joystick, created on demand) ----
    int padFd = -1;
    std::array<bool, 16> padHeld{};  // BTN_SOUTH(0x130)..BTN_THUMBR(0x13e)
    // Gamepad mapping knobs (SetGamepadMapping).
    bool padSwapFaces = false;
    bool padSwapTriggers = false;
    int padDeadzonePercent = 0;
    std::function<void(uint8_t, uint8_t, uint8_t)> rumbleSink;
    std::thread ffThread;
    std::atomic<bool> ffRunning{false};
    std::map<int, std::pair<uint16_t, uint16_t>> ffEffects;  // id -> (weak, strong)

    // ---- touch (uinput MT protocol B device, created on demand) ----
    int touchFd = -1;
    struct TouchSlot {
        bool active = false;
        int contactId = -1;
        uint32_t trackingId = 0;
    };
    std::array<TouchSlot, 10> touchSlots{};
    uint32_t nextTrackingId = 1;

    bool WriteRaw(int fd, const void* data, size_t len) {
        const auto* p = static_cast<const uint8_t*>(data);
        size_t written = 0;
        while (written < len) {
            const ssize_t n = ::write(fd, p + written, len - written);
            if (n > 0) {
                written += static_cast<size_t>(n);
                continue;
            }
            if (n < 0 && IsRetryErrno(errno)) continue;
            return false;
        }
        return true;
    }

    // Writes one event batch followed by a single SYN_REPORT (atomic from the
    // compositor's point of view, like uinput_injector.py's emit()).
    bool EmitBatch(int fd, const Ev* events, size_t count) {
        input_event syn{};
        timeval tv{};
        ::gettimeofday(&tv, nullptr);
        for (size_t i = 0; i < count; ++i) {
            input_event ev{};
            ev.input_event_sec = tv.tv_sec;
            ev.input_event_usec = tv.tv_usec;
            ev.type = events[i].type;
            ev.code = events[i].code;
            ev.value = events[i].value;
            if (!WriteRaw(fd, &ev, sizeof(ev))) return false;
        }
        syn.input_event_sec = tv.tv_sec;
        syn.input_event_usec = tv.tv_usec;
        syn.type = EV_SYN;
        syn.code = SYN_REPORT;
        syn.value = 0;
        return WriteRaw(fd, &syn, sizeof(syn));
    }

    bool EmitBatch(int fd, std::initializer_list<Ev> events) {
        return EmitBatch(fd, events.begin(), events.size());
    }

    void Emit(int fd, uint16_t type, uint16_t code, int32_t value) {
        const Ev ev{type, code, value};
        EmitBatch(fd, &ev, 1);
    }

    static void SetupCommon(uinput_setup& setup, const char* name, uint16_t product) {
        std::memset(&setup, 0, sizeof(setup));
        setup.id.bustype = BUS_USB;
        setup.id.vendor = 0x4F53;  // "OS"
        setup.id.product = product;
        setup.id.version = 1;
        std::snprintf(setup.name, sizeof(setup.name), "%s", name);
    }

    int CreateKeyboardDevice() {
        const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return -1;
        // Full keycode space: F13..F24 / media keys live above 127 and would be
        // silently dropped otherwise (uinput_injector.py KEY_MAX note).
        if (::ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ::ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0) {
            ::close(fd);
            return -1;
        }
        for (int code = 1; code <= KEY_MAX; ++code) {
            if (::ioctl(fd, UI_SET_KEYBIT, code) < 0) {
                ::close(fd);
                return -1;
            }
        }
        uinput_setup setup{};
        const std::string name = "Osmium Linux Keyboard" + (tag.empty() ? "" : " " + tag);
        SetupCommon(setup, name.c_str(), 2);
        if (::ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) {
            ::close(fd);
            return -1;
        }
        return fd;
    }

    int CreatePointerDevice() {
        const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return -1;
        if (::ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ::ioctl(fd, UI_SET_EVBIT, EV_REL) < 0 ||
            ::ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0 || ::ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0) {
            ::close(fd);
            return -1;
        }
        for (int code = BTN_LEFT; code <= BTN_TASK; ++code) {
            if (::ioctl(fd, UI_SET_KEYBIT, code) < 0) {
                ::close(fd);
                return -1;
            }
        }
        for (int code : {REL_X, REL_Y, REL_WHEEL, REL_HWHEEL, REL_WHEEL_HI_RES,
                         REL_HWHEEL_HI_RES}) {
            if (::ioctl(fd, UI_SET_RELBIT, code) < 0) {
                ::close(fd);
                return -1;
            }
        }
        for (int code : {ABS_X, ABS_Y}) {
            if (::ioctl(fd, UI_SET_ABSBIT, code) < 0) {
                ::close(fd);
                return -1;
            }
            uinput_abs_setup absSetup{};
            absSetup.code = static_cast<uint16_t>(code);
            absSetup.absinfo.minimum = 0;
            absSetup.absinfo.maximum = kAbsMax;
            if (::ioctl(fd, UI_ABS_SETUP, &absSetup) < 0) {
                ::close(fd);
                return -1;
            }
        }
        uinput_setup setup{};
        const std::string name = "Osmium Linux Pointer" + (tag.empty() ? "" : " " + tag);
        SetupCommon(setup, name.c_str(), 1);
        if (::ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) {
            ::close(fd);
            return -1;
        }
        return fd;
    }

    void DestroyDevice(int& fd) {
        if (fd < 0) return;
        ::ioctl(fd, UI_DEV_DESTROY);
        ::close(fd);
        fd = -1;
    }

    // Probe with an empty SYN; a dead fd (suspend/resume, udev restarts) is
    // recreated and the held state replayed (uinput_injector.py ensure_alive()).
    bool EnsureAliveLocked() {
        if (kbdFd >= 0 && mouseFd >= 0) {
            input_event syn{};
            syn.type = EV_SYN;
            syn.code = SYN_REPORT;
            if (WriteRaw(kbdFd, &syn, sizeof(syn)) && WriteRaw(mouseFd, &syn, sizeof(syn))) {
                return true;
            }
        }
        LogWarn("uinput device lost; recreating virtual devices");
        DestroyDevice(kbdFd);
        DestroyDevice(mouseFd);
        kbdFd = CreateKeyboardDevice();
        mouseFd = CreatePointerDevice();
        if (kbdFd < 0 || mouseFd < 0) {
            ready = false;
            return false;
        }
        ready = true;
        for (size_t code = 1; code < heldEvdev.size(); ++code) {
            if (heldEvdev[code]) Emit(kbdFd, EV_KEY, static_cast<uint16_t>(code), 1);
        }
        for (size_t i = 0; i < heldButtons.size(); ++i) {
            if (heldButtons[i]) {
                Emit(mouseFd, EV_KEY, static_cast<uint16_t>(BTN_LEFT + i), 1);
            }
        }
        return true;
    }

    // ---- keyboard ----
    void PressEvdevLocked(int evdev, bool down) {
        if (evdev <= 0 || evdev > KEY_MAX) return;
        const bool held = heldEvdev[static_cast<size_t>(evdev)];
        if (down) {
            if (held) return;  // compositor owns autorepeat; no double press
            heldEvdev[static_cast<size_t>(evdev)] = true;
            Emit(kbdFd, EV_KEY, static_cast<uint16_t>(evdev), 1);
        } else {
            if (!held) return;
            heldEvdev[static_cast<size_t>(evdev)] = false;
            Emit(kbdFd, EV_KEY, static_cast<uint16_t>(evdev), 0);
        }
    }

    void PasteTextViaClipboardLocked(const std::string& text) {
        // Text with no evdev keycodes (CJK etc.): write it to the clipboard (xclip), then synthesize Ctrl+V to paste.
        FILE* pipe = ::popen("xclip -selection clipboard 2>/dev/null", "w");
        if (pipe) {
            ::fwrite(text.data(), 1, text.size(), pipe);
            ::pclose(pipe);
        }
        // Synthesize Ctrl+V.
        PressEvdevLocked(KEY_LEFTCTRL, true);
        PressEvdevLocked(KEY_V, true);
        PressEvdevLocked(KEY_V, false);
        PressEvdevLocked(KEY_LEFTCTRL, false);
    }

    void KeyLocked(uint16_t vk, uint16_t scan, bool extended, bool down) {
        int evdev = -1;
        if (down) {
            // The set-1 scan code is the primary source; VK is the fallback
            // when scanCode == 0 (HostInputInjector.cpp::HandleKey).
            evdev = (scan != 0) ? EvdevFromScan(scan, extended) : -1;
            if (evdev < 0) evdev = EvdevFromVk(vk, extended);
            if (evdev < 0) {
                LogWarn("unmapped key vk=0x%02X scan=0x%02X ext=%d", vk, scan,
                        extended ? 1 : 0);
                return;
            }
            if (vk < 256) {
                heldVk[vk] = HeldVk{evdev, true};
            }
            PressEvdevLocked(evdev, true);
        } else {
            if (vk < 256 && heldVk[vk].down) {
                evdev = heldVk[vk].evdev;
                heldVk[vk] = HeldVk{};
            } else {
                evdev = (scan != 0) ? EvdevFromScan(scan, extended) : -1;
                if (evdev < 0) evdev = EvdevFromVk(vk, extended);
            }
            if (evdev >= 0) PressEvdevLocked(evdev, false);
        }
    }

    void ReleaseAllLocked() {
        for (size_t code = 1; code < heldEvdev.size(); ++code) {
            if (!heldEvdev[code]) continue;
            heldEvdev[code] = false;
            if (kbdFd >= 0) {
                Emit(kbdFd, EV_KEY, static_cast<uint16_t>(code), 0);
            }
        }
        for (size_t i = 0; i < heldButtons.size(); ++i) {
            if (!heldButtons[i]) continue;
            heldButtons[i] = false;
            if (mouseFd >= 0) {
                Emit(mouseFd, EV_KEY, static_cast<uint16_t>(BTN_LEFT + i), 0);
            }
        }
        heldVk.fill(HeldVk{});
        relAccumX = relAccumY = 0.0f;
        wheelAccumX = wheelAccumY = 0.0f;

        // Gamepad: every button up + neutral hat/sticks/triggers.
        if (padFd >= 0) {
            std::vector<Ev> padEvents;
            for (size_t i = 0; i < padHeld.size(); ++i) {
                if (!padHeld[i]) continue;
                padHeld[i] = false;
                padEvents.push_back({EV_KEY, static_cast<uint16_t>(BTN_SOUTH + i), 0});
            }
            padEvents.push_back({EV_ABS, ABS_HAT0X, 0});
            padEvents.push_back({EV_ABS, ABS_HAT0Y, 0});
            padEvents.push_back({EV_ABS, ABS_X, 0});
            padEvents.push_back({EV_ABS, ABS_Y, 0});
            padEvents.push_back({EV_ABS, ABS_RX, 0});
            padEvents.push_back({EV_ABS, ABS_RY, 0});
            padEvents.push_back({EV_ABS, ABS_Z, 0});
            padEvents.push_back({EV_ABS, ABS_RZ, 0});
            EmitBatch(padFd, padEvents.data(), padEvents.size());
        }

        // Touch: cancel every active contact (no stuck finger).
        if (touchFd >= 0) {
            std::vector<Ev> touchEvents;
            for (size_t s = 0; s < touchSlots.size(); ++s) {
                if (!touchSlots[s].active) continue;
                touchSlots[s] = TouchSlot{};
                touchEvents.push_back({EV_ABS, ABS_MT_SLOT, static_cast<int32_t>(s)});
                touchEvents.push_back({EV_ABS, ABS_MT_TRACKING_ID, -1});
            }
            if (!touchEvents.empty()) {
                touchEvents.push_back({EV_ABS, ABS_X, 0});
                touchEvents.push_back({EV_ABS, ABS_Y, 0});
                EmitBatch(touchFd, touchEvents.data(), touchEvents.size());
            }
        }
    }

    // ---- mouse ----
    int ButtonToEvdev(int button) {
        switch (button) {
            case 1: return BTN_LEFT;
            case 2: return BTN_MIDDLE;
            case 3: return BTN_RIGHT;
            case 4: return BTN_SIDE;   // XBUTTON1
            case 5: return BTN_EXTRA;  // XBUTTON2
            default: return -1;
        }
    }

    void ButtonLocked(int button, bool isDown) {
        const int evdev = ButtonToEvdev(button);
        if (evdev < 0 || button < 1 || button > 8) return;
        bool& held = heldButtons[static_cast<size_t>(button - 1)];
        if (held == isDown) return;
        held = isDown;
        Emit(mouseFd, EV_KEY, static_cast<uint16_t>(evdev), isDown ? 1 : 0);
    }

    void MoveAbsoluteLocked(float x, float y) {
        // Normalized 0..1 over the target display rect (both AppleHost.mm and
        // HostInputInjector.cpp treat the floats as normalized). Values beyond
        // 1.5 are treated as raw pixels inside the rect.
        const double rw = std::max(1, targetRect.width);
        const double rh = std::max(1, targetRect.height);
        double px = 0.0, py = 0.0;
        if (x > 1.5f || y > 1.5f) {
            px = std::clamp<double>(x, 0.0, rw - 1);
            py = std::clamp<double>(y, 0.0, rh - 1);
        } else {
            px = std::clamp<double>(x, 0.0, 1.0) * (rw - 1);
            py = std::clamp<double>(y, 0.0, 1.0) * (rh - 1);
        }
        const double gx = targetRect.x + px;
        const double gy = targetRect.y + py;
        const double dw = std::max(1, desktopW > 0 ? desktopW : targetRect.width);
        const double dh = std::max(1, desktopH > 0 ? desktopH : targetRect.height);
        // ABS spans the whole desktop; map the global pixel through it so a
        // non-primary display keeps its place in the layout.
        const int ax = static_cast<int>(std::lround(std::clamp(gx / dw, 0.0, 1.0) * kAbsMax));
        const int ay = static_cast<int>(std::lround(std::clamp(gy / dh, 0.0, 1.0) * kAbsMax));
        EmitBatch(mouseFd, {{EV_ABS, ABS_X, ax}, {EV_ABS, ABS_Y, ay}});
    }

    void MoveRelativeLocked(float dx, float dy) {
        relAccumX += dx;
        relAccumY += dy;
        const int ix = static_cast<int>(relAccumX);
        const int iy = static_cast<int>(relAccumY);
        relAccumX -= static_cast<float>(ix);
        relAccumY -= static_cast<float>(iy);
        if (ix == 0 && iy == 0) return;
        EmitBatch(mouseFd, {{EV_REL, REL_X, ix}, {EV_REL, REL_Y, iy}});
    }

    void WheelLocked(int deltaX, int deltaY) {
        wheelAccumX += static_cast<float>(deltaX);
        wheelAccumY += static_cast<float>(deltaY);
        const int notchX = static_cast<int>(wheelAccumX / kWheelDelta);
        const int notchY = static_cast<int>(wheelAccumY / kWheelDelta);
        wheelAccumX -= static_cast<float>(notchX * kWheelDelta);
        wheelAccumY -= static_cast<float>(notchY * kWheelDelta);
        // Conventional + hi-res double emit: GTK/Qt/XWayland read the notch
        // axis, native Wayland/libinput prefers the hi-res axis (120 = one
        // notch). Sign convention matches Windows MOUSEEVENTF_WHEEL: positive
        // deltaY scrolls up/away, positive deltaX tilts right.
        std::array<Ev, 4> events{};
        size_t count = 0;
        if (deltaY != 0) {
            events[count++] = Ev{EV_REL, REL_WHEEL_HI_RES, deltaY};
        }
        if (notchY != 0) {
            events[count++] = Ev{EV_REL, REL_WHEEL, notchY};
        }
        if (deltaX != 0) {
            events[count++] = Ev{EV_REL, REL_HWHEEL_HI_RES, deltaX};
        }
        if (notchX != 0) {
            events[count++] = Ev{EV_REL, REL_HWHEEL, notchX};
        }
        if (count == 0) return;
        EmitBatch(mouseFd, events.data(), count);
    }

    // ---- shared coordinate mapping ----

    // Normalized (0..1, or pixels when > 1.5) coordinates over the target
    // display rect -> ABS range spanning the whole desktop (multi-monitor
    // aware, same math as MoveAbsoluteLocked).
    void MapToAbsLocked(float x, float y, int& ax, int& ay) {
        const double rw = std::max(1, targetRect.width);
        const double rh = std::max(1, targetRect.height);
        double px = 0.0, py = 0.0;
        if (x > 1.5f || y > 1.5f) {
            px = std::clamp<double>(x, 0.0, rw - 1);
            py = std::clamp<double>(y, 0.0, rh - 1);
        } else {
            px = std::clamp<double>(x, 0.0, 1.0) * (rw - 1);
            py = std::clamp<double>(y, 0.0, 1.0) * (rh - 1);
        }
        const double gx = targetRect.x + px;
        const double gy = targetRect.y + py;
        const double dw = std::max(1, desktopW > 0 ? desktopW : targetRect.width);
        const double dh = std::max(1, desktopH > 0 ? desktopH : targetRect.height);
        ax = static_cast<int>(std::lround(std::clamp(gx / dw, 0.0, 1.0) * kAbsMax));
        ay = static_cast<int>(std::lround(std::clamp(gy / dh, 0.0, 1.0) * kAbsMax));
    }

    // ---- gamepad (uinput Xbox-layout joystick) ----

    static void SetupAbs(int fd, uint16_t code, int32_t min, int32_t max, int32_t fuzz = 0,
                         int32_t flat = 0) {
        if (::ioctl(fd, UI_SET_ABSBIT, code) < 0) return;
        uinput_abs_setup absSetup{};
        absSetup.code = code;
        absSetup.absinfo.minimum = min;
        absSetup.absinfo.maximum = max;
        absSetup.absinfo.fuzz = fuzz;
        absSetup.absinfo.flat = flat;
        ::ioctl(fd, UI_ABS_SETUP, &absSetup);
    }

    int CreateGamepadDevice() {
        // O_RDWR: the FF feedback path must read UI_FF_UPLOAD/ERASE requests.
        const int fd = ::open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return -1;
        if (::ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ::ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0 ||
            ::ioctl(fd, UI_SET_EVBIT, EV_FF) < 0 || ::ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0) {
            ::close(fd);
            return -1;
        }
        for (int code = BTN_SOUTH; code <= BTN_THUMBR; ++code) {
            if (::ioctl(fd, UI_SET_KEYBIT, code) < 0) {
                ::close(fd);
                return -1;
            }
        }
        if (::ioctl(fd, UI_SET_FFBIT, FF_RUMBLE) < 0) {
            ::close(fd);
            return -1;
        }
        // Xbox layout: sticks ±32767 (positive Y = down, SDL/evdev
        // convention), analog triggers 0..255, hat -1..1.
        SetupAbs(fd, ABS_X, -32768, 32767, 16, 128);
        SetupAbs(fd, ABS_Y, -32768, 32767, 16, 128);
        SetupAbs(fd, ABS_RX, -32768, 32767, 16, 128);
        SetupAbs(fd, ABS_RY, -32768, 32767, 16, 128);
        SetupAbs(fd, ABS_Z, 0, 255);    // left trigger
        SetupAbs(fd, ABS_RZ, 0, 255);   // right trigger
        SetupAbs(fd, ABS_HAT0X, -1, 1);
        SetupAbs(fd, ABS_HAT0Y, -1, 1);
        uinput_setup setup{};
        const std::string name = "Osmium Linux Gamepad" + (tag.empty() ? "" : " " + tag);
        SetupCommon(setup, name.c_str(), 3);
        setup.ff_effects_max = 16;
        if (::ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) {
            ::close(fd);
            return -1;
        }
        padFd = fd;
        ffRunning.store(true);
        ffThread = std::thread([this] { FfLoop(); });
        return fd;
    }

    // FF_RUMBLE feedback path: host-side games upload/queue effects on the
    // virtual pad; the kernel hands us the requests here and we surface motor
    // magnitudes through rumbleSink (forwarded as HostGamepadRumblePayload).
    void FfLoop() {
        while (ffRunning.load()) {
            const int fd = padFd;
            if (fd < 0) return;
            pollfd pfd{fd, POLLIN, 0};
            if (::poll(&pfd, 1, 100) <= 0) continue;
            for (;;) {
                input_event evs[16];
                const ssize_t n = ::read(fd, evs, sizeof(evs));
                if (n <= 0) break;
                const size_t count = static_cast<size_t>(n) / sizeof(input_event);
                for (size_t i = 0; i < count; ++i) {
                    const input_event& ev = evs[i];
                    std::lock_guard<std::mutex> lock(mutex);
                    if (ev.type == EV_UINPUT && ev.code == UI_FF_UPLOAD) {
                        uinput_ff_upload up{};
                        up.request_id = static_cast<uint32_t>(ev.value);
                        if (::ioctl(padFd, UI_BEGIN_FF_UPLOAD, &up) == 0) {
                            if (up.effect.type == FF_RUMBLE) {
                                ffEffects[up.effect.id] = {up.effect.u.rumble.weak_magnitude,
                                                           up.effect.u.rumble.strong_magnitude};
                            }
                            up.retval = 0;
                            ::ioctl(padFd, UI_END_FF_UPLOAD, &up);
                        }
                    } else if (ev.type == EV_UINPUT && ev.code == UI_FF_ERASE) {
                        uinput_ff_erase er{};
                        er.request_id = static_cast<uint32_t>(ev.value);
                        if (::ioctl(padFd, UI_BEGIN_FF_ERASE, &er) == 0) {
                            ffEffects.erase(er.effect_id);
                            er.retval = 0;
                            ::ioctl(padFd, UI_END_FF_ERASE, &er);
                        }
                    } else if (ev.type == EV_FF) {
                        // Playback request: value = play count (0 = stop).
                        uint8_t left = 0, right = 0;
                        const auto it = ffEffects.find(ev.code);
                        if (ev.value > 0 && it != ffEffects.end()) {
                            left = static_cast<uint8_t>(it->second.second >> 8);  // strong = low freq
                            right = static_cast<uint8_t>(it->second.first >> 8); // weak = high freq
                        }
                        if (rumbleSink) rumbleSink(0, left, right);
                    }
                }
            }
        }
    }

    bool InjectGamepadStateLocked(uint8_t /*index*/, bool connected, uint16_t buttons,
                                  uint8_t leftTrigger, uint8_t rightTrigger, int16_t leftX,
                                  int16_t leftY, int16_t rightX, int16_t rightY) {
        if (padFd < 0 && CreateGamepadDevice() < 0) {
            LogWarn("cannot create uinput gamepad device");
            return false;
        }
        if (!connected) {
            buttons = 0;
            leftTrigger = rightTrigger = 0;
            leftX = leftY = rightX = rightY = 0;
        }
        // ---- mapping knobs (Windows gamepad quick settings) ----
        if (padSwapFaces) {
            // A<->B (0x1000 / 0x2000) and X<->Y (0x4000 / 0x8000).
            const uint16_t a = (buttons & 0x1000) ? 0x2000 : 0;
            const uint16_t b = (buttons & 0x2000) ? 0x1000 : 0;
            const uint16_t x = (buttons & 0x4000) ? 0x8000 : 0;
            const uint16_t y = (buttons & 0x8000) ? 0x4000 : 0;
            buttons = static_cast<uint16_t>((buttons & ~0xF000u) | a | b | x | y);
        }
        if (padSwapTriggers) {
            std::swap(leftTrigger, rightTrigger);
        }
        if (padDeadzonePercent > 0) {
            const int32_t dz = static_cast<int32_t>(kAbsMax) * padDeadzonePercent / 100;
            auto shape = [dz](int16_t v) -> int16_t {
                const int32_t a = std::abs(static_cast<int32_t>(v));
                if (a <= dz) return 0;
                const int32_t span = static_cast<int32_t>(kAbsMax) - dz;
                const int32_t remapped = (a - dz) * static_cast<int32_t>(kAbsMax) / span;
                const int32_t clamped = std::clamp<int32_t>(remapped, 0, kAbsMax);
                return static_cast<int16_t>(v < 0 ? -clamped : clamped);
            };
            leftX = shape(leftX);
            leftY = shape(leftY);
            rightX = shape(rightX);
            rightY = shape(rightY);
        }
        std::vector<Ev> events;
        for (const PadButtonMap& mapping : kPadButtons) {
            const bool down = (buttons & mapping.mask) != 0;
            const size_t slot = mapping.code - BTN_SOUTH;
            if (slot < padHeld.size() && padHeld[slot] != down) {
                padHeld[slot] = down;
                events.push_back({EV_KEY, mapping.code, down ? 1 : 0});
            }
        }
        // D-pad bits 0x1 up / 0x2 down / 0x4 left / 0x8 right -> hat axes.
        events.push_back({EV_ABS, ABS_HAT0X, !!(buttons & 0x08) - !!(buttons & 0x04)});
        events.push_back({EV_ABS, ABS_HAT0Y, !!(buttons & 0x02) - !!(buttons & 0x01)});
        // Wire thumbs follow the SDL/evdev convention (positive Y = down), so
        // the i16 axes copy straight through (ClientInputCapture.cpp truth).
        events.push_back({EV_ABS, ABS_X, leftX});
        events.push_back({EV_ABS, ABS_Y, leftY});
        events.push_back({EV_ABS, ABS_RX, rightX});
        events.push_back({EV_ABS, ABS_RY, rightY});
        events.push_back({EV_ABS, ABS_Z, leftTrigger});
        events.push_back({EV_ABS, ABS_RZ, rightTrigger});
        return EmitBatch(padFd, events.data(), events.size());
    }

    // ---- touch (uinput MT protocol B) ----

    int FindTouchSlot(int contactId) const {
        for (size_t s = 0; s < touchSlots.size(); ++s) {
            if (touchSlots[s].active && touchSlots[s].contactId == contactId) {
                return static_cast<int>(s);
            }
        }
        return -1;
    }

    int AssignTouchSlot(int contactId) {
        for (size_t s = 0; s < touchSlots.size(); ++s) {
            if (!touchSlots[s].active) {
                touchSlots[s].active = true;
                touchSlots[s].contactId = contactId;
                return static_cast<int>(s);
            }
        }
        return -1;
    }

    int CreateTouchDevice() {
        const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return -1;
        if (::ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ::ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0 ||
            ::ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0 ||
            ::ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT) < 0 ||
            ::ioctl(fd, UI_SET_KEYBIT, BTN_TOUCH) < 0) {
            ::close(fd);
            return -1;
        }
        SetupAbs(fd, ABS_MT_SLOT, 0, static_cast<int32_t>(touchSlots.size()) - 1);
        SetupAbs(fd, ABS_MT_TRACKING_ID, 0, 0x7FFFFFFF);
        SetupAbs(fd, ABS_MT_POSITION_X, 0, kAbsMax);
        SetupAbs(fd, ABS_MT_POSITION_Y, 0, kAbsMax);
        // Legacy single-touch axes mirror the first active contact.
        SetupAbs(fd, ABS_X, 0, kAbsMax);
        SetupAbs(fd, ABS_Y, 0, kAbsMax);
        uinput_setup setup{};
        const std::string name = "Osmium Linux Touchscreen" + (tag.empty() ? "" : " " + tag);
        SetupCommon(setup, name.c_str(), 4);
        if (::ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) {
            ::close(fd);
            return -1;
        }
        touchFd = fd;
        return fd;
    }

    bool InjectTouchLocked(const proto::InputTouchPayload& pkt, size_t len) {
        if (touchFd < 0 && CreateTouchDevice() < 0) {
            LogWarn("cannot create uinput touch device");
            return false;
        }
        const size_t maxContacts =
            (len - proto::kInputTouchHeaderSize) / sizeof(proto::InputTouchContact);
        const size_t count = std::min<size_t>({pkt.count, maxContacts,
                                               proto::kMaxTouchContacts});
        std::vector<Ev> events;
        bool anyActive = false;
        for (size_t i = 0; i < count; ++i) {
            const proto::InputTouchContact& contact = pkt.contacts[i];
            if (!std::isfinite(contact.x) || !std::isfinite(contact.y)) continue;
            const auto phase = static_cast<proto::TouchPhase>(contact.phase);
            int slot = FindTouchSlot(contact.id);
            if (phase == proto::TouchPhase::Down) {
                if (slot < 0) slot = AssignTouchSlot(contact.id);
                if (slot < 0) continue;
                events.push_back({EV_ABS, ABS_MT_SLOT, slot});
                touchSlots[static_cast<size_t>(slot)].trackingId = nextTrackingId++;
                events.push_back({EV_ABS, ABS_MT_TRACKING_ID,
                                  static_cast<int32_t>(touchSlots[static_cast<size_t>(slot)].trackingId)});
            } else if (phase == proto::TouchPhase::Move) {
                if (slot < 0) continue;
                events.push_back({EV_ABS, ABS_MT_SLOT, slot});
            } else {  // Up / Cancel
                if (slot < 0) continue;
                events.push_back({EV_ABS, ABS_MT_SLOT, slot});
                events.push_back({EV_ABS, ABS_MT_TRACKING_ID, -1});
                touchSlots[static_cast<size_t>(slot)] = TouchSlot{};
                continue;
            }
            int ax = 0, ay = 0;
            MapToAbsLocked(contact.x, contact.y, ax, ay);
            events.push_back({EV_ABS, ABS_MT_POSITION_X, ax});
            events.push_back({EV_ABS, ABS_MT_POSITION_Y, ay});
            anyActive = true;
            // Legacy single-touch mirror of the lowest active slot.
            if (slot == 0) {
                events.push_back({EV_ABS, ABS_X, ax});
                events.push_back({EV_ABS, ABS_Y, ay});
            }
        }
        if (events.empty()) return true;
        if (!anyActive) {
            events.push_back({EV_ABS, ABS_X, 0});
            events.push_back({EV_ABS, ABS_Y, 0});
        }
        return EmitBatch(touchFd, events.data(), events.size());
    }
};

// ---------------------------------------------------------------------------
// LinuxInput (public surface)
// ---------------------------------------------------------------------------

LinuxInput::LinuxInput() : impl_(new Impl()) {}

LinuxInput::~LinuxInput() {
    Shutdown();
    delete impl_;
    impl_ = nullptr;
}

bool LinuxInput::Init(const char* tag) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->ready) return true;
    impl_->tag = tag ? tag : "";
    impl_->kbdFd = impl_->CreateKeyboardDevice();
    impl_->mouseFd = impl_->CreatePointerDevice();
    if (impl_->kbdFd < 0 || impl_->mouseFd < 0) {
        const int err = errno;
        LogWarn("cannot open /dev/uinput (%s): input injection disabled",
                std::strerror(err));
        impl_->DestroyDevice(impl_->kbdFd);
        impl_->DestroyDevice(impl_->mouseFd);
        impl_->ready = false;
        return false;
    }
    impl_->ready = true;
    return true;
}

void LinuxInput::Shutdown() {
    if (!impl_) return;
    // Stop the FF feedback thread first (it reads padFd), outside the lock so
    // it can finish a pending critical section.
    std::thread ff;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->ffRunning.store(false);
        ff = std::move(impl_->ffThread);
    }
    if (ff.joinable()) ff.join();
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ReleaseAllLocked();
    impl_->DestroyDevice(impl_->kbdFd);
    impl_->DestroyDevice(impl_->mouseFd);
    impl_->DestroyDevice(impl_->padFd);
    impl_->DestroyDevice(impl_->touchFd);
    impl_->ready = false;
}

bool LinuxInput::ready() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->ready;
}

void LinuxInput::Key(uint16_t vkCode, uint16_t scanCode, bool isExtended, bool isDown) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    impl_->KeyLocked(vkCode, scanCode, isExtended, isDown);
}

void LinuxInput::SyncHeldKeys(const uint8_t heldKeysVkBitmap[32]) {
    if (!heldKeysVkBitmap) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    for (int vk = 0; vk < 256; ++vk) {
        const bool clientHeld = (heldKeysVkBitmap[vk >> 3] & (1u << (vk & 7))) != 0;
        if (impl_->heldVk[static_cast<size_t>(vk)].down && !clientHeld) {
            impl_->KeyLocked(static_cast<uint16_t>(vk), 0, false, false);
        }
    }
}

void LinuxInput::MoveAbsolute(float x, float y) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    impl_->MoveAbsoluteLocked(x, y);
}

void LinuxInput::MoveRelative(float dx, float dy) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    impl_->MoveRelativeLocked(dx, dy);
}

void LinuxInput::Button(int button, bool isDown) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    impl_->ButtonLocked(button, isDown);
}

void LinuxInput::SyncHeldButtons(uint8_t mouseButtonsMask) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    for (int i = 0; i < 5; ++i) {
        const bool clientHeld = (mouseButtonsMask & (1u << i)) != 0;
        if (impl_->heldButtons[static_cast<size_t>(i)] && !clientHeld) {
            impl_->ButtonLocked(i + 1, false);
        }
    }
}

void LinuxInput::Wheel(int deltaX, int deltaY) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    impl_->WheelLocked(deltaX, deltaY);
}

void LinuxInput::Text(const uint8_t* payload, size_t len) {
    if (!payload || len == 0) return;
    std::vector<uint32_t> codePoints;
    if (!DecodeUtf8(payload, len, codePoints)) {
        codePoints.clear();
        if (!DecodeUtf16Le(payload, len, codePoints)) {
            LogWarn("InputUnicodeText payload is neither valid UTF-8 nor UTF-16LE; skipped");
            return;
        }
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->ready || !impl_->EnsureAliveLocked()) return;
    // If any code point has no evdev keycode (CJK etc.), per-key typing cannot produce it — fall back to clipboard + Ctrl+V.
    // (ASCII is typed per-key; CJK is pasted as a block via clipboard.)
    bool allMapped = true;
    for (uint32_t cp : codePoints) {
        uint16_t c = 0; bool s = false;
        if (!LookupTextKey(cp, c, s)) { allMapped = false; break; }
    }
    if (!allMapped) {
        std::string text(reinterpret_cast<const char*>(payload), len);
        impl_->PasteTextViaClipboardLocked(text);
        return;
    }
    for (uint32_t cp : codePoints) {
        uint16_t code = 0;
        bool shift = false;
        if (!LookupTextKey(cp, code, shift)) {
            // Unreachable (allMapped already guarantees this); skip defensively.
            continue;
        }
        if (shift) impl_->PressEvdevLocked(KEY_LEFTSHIFT, true);
        impl_->PressEvdevLocked(code, true);
        impl_->PressEvdevLocked(code, false);
        if (shift) impl_->PressEvdevLocked(KEY_LEFTSHIFT, false);
    }
}

bool LinuxInput::InjectGamepad(const uint8_t* payload, size_t len) {
    if (!payload || len < sizeof(proto::InputGamepadPayload)) return false;
    const auto* pkt = reinterpret_cast<const proto::InputGamepadPayload*>(payload);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->InjectGamepadStateLocked(
        pkt->controllerIndex, pkt->connected != 0, pkt->buttonsMask, pkt->leftTrigger,
        pkt->rightTrigger, pkt->leftThumbX, pkt->leftThumbY, pkt->rightThumbX,
        pkt->rightThumbY);
}

bool LinuxInput::InjectTouch(const uint8_t* payload, size_t len) {
    if (!payload || len < proto::kInputTouchHeaderSize) return false;
    const auto* pkt = reinterpret_cast<const proto::InputTouchPayload*>(payload);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->InjectTouchLocked(*pkt, len);
}

void LinuxInput::SetGamepadMapping(bool swapFaces, bool swapTriggers, int deadzonePercent) {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->padSwapFaces = swapFaces;
    impl_->padSwapTriggers = swapTriggers;
    impl_->padDeadzonePercent = std::clamp(deadzonePercent, 0, 40);
}

void LinuxInput::SetRumbleSink(
    std::function<void(uint8_t, uint8_t, uint8_t)> sink) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->rumbleSink = std::move(sink);
}

void LinuxInput::ReleaseAll() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ReleaseAllLocked();
}

void LinuxInput::SetTargetDisplayRect(const DisplayRect& rect) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->targetRect = rect;
    if (impl_->desktopW <= 0) impl_->desktopW = rect.width;
    if (impl_->desktopH <= 0) impl_->desktopH = rect.height;
}

void LinuxInput::SetDesktopSize(int width, int height) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (width > 0) impl_->desktopW = width;
    if (height > 0) impl_->desktopH = height;
}

// static
int LinuxInput::EvdevFromScan(uint16_t scanCode, bool isExtended) {
    if (isExtended) {
        return LookupSet1Extended(static_cast<uint8_t>(scanCode));
    }
    if (scanCode < std::size(kSet1Base)) {
        const uint16_t code = kSet1Base[scanCode];
        return code != 0 ? code : -1;
    }
    return -1;
}

// static
int LinuxInput::EvdevFromVk(uint16_t vkCode, bool isExtended) {
    // Fallback path used only when the wire scan code is 0 (see
    // HostInputInjector.cpp::HandleKey). Mirrors the VK table of
    // AppleHost.mm::MacKey() with Linux evdev codes.
    if (vkCode >= 'A' && vkCode <= 'Z') return kLetterEvdev[vkCode - 'A'];
    if (vkCode == '0') return KEY_0;
    if (vkCode >= '1' && vkCode <= '9') return KEY_1 + (vkCode - '1');
    if (vkCode >= 0x60 && vkCode <= 0x69) {
        constexpr int kPad[] = {KEY_KP0, KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4,
                                KEY_KP5, KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9};
        return kPad[vkCode - 0x60];
    }
    if (vkCode >= 0x70 && vkCode <= 0x7B) {
        constexpr int kFn[] = {KEY_F1, KEY_F2, KEY_F3, KEY_F4,  KEY_F5,  KEY_F6,
                               KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12};
        return kFn[vkCode - 0x70];
    }
    switch (vkCode) {
        case 0x08: return KEY_BACKSPACE;
        case 0x09: return KEY_TAB;
        case 0x0D: return isExtended ? KEY_KPENTER : KEY_ENTER;
        case 0x10:
        case 0xA0: return KEY_LEFTSHIFT;
        case 0xA1: return KEY_RIGHTSHIFT;
        case 0x11:
        case 0xA2: return isExtended ? KEY_RIGHTCTRL : KEY_LEFTCTRL;
        case 0xA3: return KEY_RIGHTCTRL;
        case 0x12:
        case 0xA4: return isExtended ? KEY_RIGHTALT : KEY_LEFTALT;
        case 0xA5: return KEY_RIGHTALT;
        case 0x13: return KEY_PAUSE;
        case 0x14: return KEY_CAPSLOCK;
        case 0x1B: return KEY_ESC;
        case 0x20: return KEY_SPACE;
        case 0x21: return KEY_PAGEUP;
        case 0x22: return KEY_PAGEDOWN;
        case 0x23: return KEY_END;
        case 0x24: return KEY_HOME;
        case 0x25: return KEY_LEFT;
        case 0x26: return KEY_UP;
        case 0x27: return KEY_RIGHT;
        case 0x28: return KEY_DOWN;
        case 0x2C: return KEY_SYSRQ;
        case 0x2D: return KEY_INSERT;
        case 0x2E: return KEY_DELETE;
        case 0x5B: return KEY_LEFTMETA;
        case 0x5C: return KEY_RIGHTMETA;
        case 0x5D: return KEY_COMPOSE;
        case 0x6A: return KEY_KPASTERISK;
        case 0x6B: return KEY_KPPLUS;
        case 0x6D: return KEY_KPMINUS;
        case 0x6E: return KEY_KPDOT;
        case 0x6F: return KEY_KPSLASH;
        case 0x90: return KEY_NUMLOCK;
        case 0x91: return KEY_SCROLLLOCK;
        case 0xA6: return KEY_BACK;
        case 0xA7: return KEY_FORWARD;
        case 0xA8: return KEY_REFRESH;
        case 0xA9: return KEY_STOP;
        case 0xAA: return KEY_SEARCH;
        case 0xAC: return KEY_HOMEPAGE;
        case 0xAD: return KEY_MUTE;
        case 0xAE: return KEY_VOLUMEDOWN;
        case 0xAF: return KEY_VOLUMEUP;
        case 0xB0: return KEY_NEXTSONG;
        case 0xB1: return KEY_PREVIOUSSONG;
        case 0xB2: return KEY_STOPCD;
        case 0xB3: return KEY_PLAYPAUSE;
        case 0xBA: return KEY_SEMICOLON;
        case 0xBB: return KEY_EQUAL;
        case 0xBC: return KEY_COMMA;
        case 0xBD: return KEY_MINUS;
        case 0xBE: return KEY_DOT;
        case 0xBF: return KEY_SLASH;
        case 0xC0: return KEY_GRAVE;
        case 0xDB: return KEY_LEFTBRACE;
        case 0xDC: return KEY_BACKSLASH;
        case 0xDD: return KEY_RIGHTBRACE;
        case 0xDE: return KEY_APOSTROPHE;
        default: return -1;
    }
}

}  // namespace linux_host
}  // namespace osmium
