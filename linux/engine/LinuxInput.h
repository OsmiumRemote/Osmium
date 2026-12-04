// LinuxInput.h — Linux host port of AppleHost.mm (input-injection half:
// the MacKey() translation + CGEvent posting section) backed by /dev/uinput.
//
// Wire input arrives as the shared Osmium protocol payloads
// (native/osmium-engine/include/OsmiumProtocol.h): Windows VK + set-1 scan
// code + extended flag for keys, normalized/pixel floats for the mouse, and
// UTF-8 text for InputUnicodeText. See native/osmium-engine/src/
// HostInputInjector.cpp for the Windows reference implementation of the same
// packet parsing and held-state machine.
//
// ioctl-level pitfalls (UI_DEV_SETUP 92-byte struct, 0..32767 ABS mapping,
// REL_WHEEL + hi-res double emit, pressed-state tracking + ReleaseAll) follow
// the proven constants/structures of /home/luis/scripts/uinput_injector.py.
//
// TODO(phase 2): InputUnicodeText injection of non-keymapped code points via
// zwp_virtual_keyboard_v1 (custom xkb keymap); uinput MT protocol for
// InputTouch; uinput joystick + FF_RUMBLE for InputGamepad.
#pragma once

#include <cstddef>
#include <cstdint>

namespace osmium {
namespace linux_host {

// Pixel rectangle of the targeted display inside the global desktop space;
// used to map normalized absolute coordinates onto the uinput ABS range.
struct DisplayRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

class LinuxInput {
   public:
    LinuxInput();
    ~LinuxInput();
    LinuxInput(const LinuxInput&) = delete;
    LinuxInput& operator=(const LinuxInput&) = delete;

    // Creates the uinput keyboard + pointer devices. `tag` is an optional
    // device-name suffix (e.g. session id) to help debugging in libinput.
    // Returns false when /dev/uinput is missing or not writable.
    bool Init(const char* tag = nullptr);
    void Shutdown();
    bool ready() const;

    // ---- keyboard (InputKeyPayload) ----
    // The set-1 scan code (+E0 extended flag) is the primary mapping source;
    // the Windows VK is only a fallback when scanCode == 0 (see
    // HostInputInjector.cpp::HandleKey). Repeated downs of a held key are
    // ignored (the compositor owns key autorepeat, as on macOS).
    void Key(uint16_t vkCode, uint16_t scanCode, bool isExtended, bool isDown);
    // InputStateSync: release every held key whose VK bit is missing from the
    // 32-byte client-held bitmap (heldKeys[vk >> 3] & (1 << (vk & 7))).
    void SyncHeldKeys(const uint8_t heldKeysVkBitmap[32]);

    // ---- mouse ----
    // Absolute: normalized 0..1 over the target display rect. Values > 1.5
    // are treated as raw pixel coordinates inside the rect (defensive branch).
    // Relative: raw pixel deltas (REL_X/REL_Y with float accumulation).
    void MoveAbsolute(float x, float y);
    void MoveRelative(float dx, float dy);
    // Wire button numbering: 1=left 2=middle 3=right 4=side(back)
    // 5=side(forward) (same as HostInputInjector.cpp::HandleMouseButtonLocal).
    void Button(int button, bool isDown);
    // InputStateSync: release held buttons whose bit is missing (bit i is
    // wire button i+1).
    void SyncHeldButtons(uint8_t mouseButtonsMask);
    // Wire deltas are WHEEL_DELTA(120)-per-notch units on both axes (see
    // ClientInputCapture.cpp / OsmiumMobile_SendMouseWheel). Emits both the
    // conventional axis (REL_WHEEL/REL_HWHEEL, notch-granular) and the
    // high-resolution axis (120 units = one notch) like uinput_injector.py.
    void Wheel(int deltaX, int deltaY);

    // ---- text (InputUnicodeText) ----
    // MVP: char -> keysym -> evdev + Shift pairs (US keymap, like
    // uinput_injector.py's keysym approach). Unmappable code points are
    // logged (rate-limited) and skipped; TODO(phase 2) inject them via
    // zwp_virtual_keyboard_v1 which can carry arbitrary code points.
    void Text(const uint8_t* payload, size_t len);

    // ---- touch (InputTouch, 10-contact MT) / gamepad (InputGamepad) ----
    // Stubs in MVP: always return false ("not implemented"). TODO(phase 2):
    // uinput multitouch (ABS_MT_POSITION_* + INPUT_PROP_DIRECT) and uinput
    // joystick (BTN_SOUTH / ABS_Z.. per Xbox layout, FF_RUMBLE feedback).
    bool Touch(const uint8_t* payload, size_t len);
    bool Gamepad(const uint8_t* payload, size_t len);

    // Releases every held key/button and resets wheel accumulators. Must run
    // on disconnect / session end so no key is left stuck down.
    void ReleaseAll();

    // ---- multi-display mapping ----
    // Target display rect inside the desktop (SetTargetDisplayRect mirrors
    // HostInputInjector::SetTargetDisplayRect) and the global desktop size the
    // ABS axis range spans. When only one display is known both are equal and
    // absolute coordinates map straight onto ABS 0..32767.
    void SetTargetDisplayRect(const DisplayRect& rect);
    void SetDesktopSize(int width, int height);

    // Mapping tables exposed for tests/diagnostics. Return -1 when unmapped.
    static int EvdevFromScan(uint16_t scanCode, bool isExtended);
    static int EvdevFromVk(uint16_t vkCode, bool isExtended);

   private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace linux_host
}  // namespace osmium
