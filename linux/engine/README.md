# Osmium Linux host engine (linux-host branch)

> Goal: let existing Osmium clients (Android / Web / Windows / macOS) connect directly to a Linux host (the controlled side).
> Structure follows the `mac/macos/engine/` precedent: standalone engine tree + reuse of `native/osmium-engine/include/`
> (protocol/transport pieces) and `mobile/android/app/src/main/cpp/` (MobileTransport/MobileCrypto).
> Porting map: the porting-map doc.

## Modules

| File | Responsibility | Status |
|---|---|---|
| `LinuxHost.h/.cpp` | Session orchestration (mirrors `AppleHost.mm`): auth → capture thread → VideoChunk chunked encrypted send → receive/inject | In progress |
| `LinuxCapture.h/.cpp` | Mutter ScreenCast direct capture → PipeWire → BGRA frames (mirrors `HostCapture.cpp`) | In progress |
| `LinuxEncoder.h/.cpp` | FFmpeg NVENC (falling back to libx264) (mirrors `HostVideoEncoder.cpp`) | In progress |
| `LinuxInput.h/.cpp` | uinput injection: VK/scancode→evdev, mouse/wheel/touch (mirrors `HostInputInjector.cpp`) | In progress |

## Build

```bash
sudo apt install cmake libpipewire-0.3-dev libpulse-dev libavcodec-dev libavutil-dev \
                 libswresample-dev libopus-dev libmbedtls-dev
cmake -S linux/engine -B linux/engine/build -DCMAKE_BUILD_TYPE=Release
cmake --build linux/engine/build -j
```

Output: `libosmium_linux_engine.so` + `osmium_host_protocol_test` (protocol regression, reusing mac's test baseline).

## Platform-difference notes (PR description material)

- Screen capture: on GNOME via `org.gnome.Mutter.ScreenCast` (self-authorized direct capture without a portal dialog);
  unattended authorization semantics differ from Windows services/secure desktop — see the porting map §3.1/§7.
- Input: `/dev/uinput` device-level injection; `InputUnicodeText` has no evdev counterpart (MVP uses keycode mapping,
  phase 2 `zwp_virtual_keyboard_v1`).
- Virtual display / virtual HID driver: not needed on Linux (Mutter virtual output + uinput gamepad);
  the corresponding exports are stubbed to return "not supported".
