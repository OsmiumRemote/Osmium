// LinuxHost.h — Linux host port of AppleHost.mm.
//
// Session orchestration for the Osmium Linux *host* (the controlled side), plus the
// extern "C" FFI surface the Flutter/Linux shell binds. The semantic set
// mirrors OsmiumMac_* in mac/lib/services/engine/native_bindings.dart one to
// one so the shared shell code can bind either backend:
//
//   OsmiumMac_*                          OsmiumLinux_*
//   DeriveHostMaterial                   DeriveHostMaterial
//   SetHostRole                          SetHostRole
//   StartHostConfigured                  StartHostConfigured
//   StartHostExtended                    StartHostExtended (stub, MVP)
//   StartHost                            StartHost
//   HostStatus                           HostStatus
//   SendHostAux / PollHostAux            SendHostAux / PollHostAux
//   PollHostGamepad                      PollHostGamepad
//   AttachHostAudio                      AttachHostAudio
//   CancelHostTransport                  CancelHostTransport
//   StopHost                             StopHost
//   IsVirtualDisplaySupported            IsVirtualDisplaySupported (stub)
//   CreateVirtualDisplay                 CreateVirtualDisplay (stub)
//   DestroyVirtualDisplay                DestroyVirtualDisplay (stub)
//   DestroyAllVirtualDisplays            DestroyAllVirtualDisplays (stub)
//   IsHardwareDecodeSupported            IsHardwareDecodeSupported (stub)
//
// The wire protocol is shared (native/osmium-engine/include/OsmiumProtocol.h)
// and the transport/crypto layers are the portable MobileTransport /
// MobileCrypto from mobile/android/app/src/main/cpp — exactly how AppleHost.mm
// is wired, which is what keeps Linux hosts protocol-compatible with every
// existing client (Android / Web / Windows / macOS).
//
// Status codes (OsmiumLinux_HostStatus), same as OsmiumMac_HostStatus:
//   0 = starting, 1 = streaming, -1 = session ended, -2 = capture/encode error.
//
// Return codes of StartHost*: 1 = started, 0 = timeout/cancelled,
// -1 = auth tag mismatch, -2 = platform/permission error.
#pragma once

#include <stdint.h>

#ifndef OSMIUM_LINUX_API
#define OSMIUM_LINUX_API __attribute__((visibility("default")))
#endif

extern "C" {

// Derives the shared session material for a host role (ECDH P-256 +
// sessionToken16 + challengeNonce + access code -> AES key + auth tag).
// `key` is an osmium::mobile::EcdhKeyPair*, `peer` is the client SPKI DER.
OSMIUM_LINUX_API int32_t OsmiumLinux_DeriveHostMaterial(void* key, const uint8_t* peer,
                                                        int32_t peerLen, const uint8_t* token,
                                                        const uint8_t* nonce, int32_t nonceLen,
                                                        const char* code, uint8_t* aes,
                                                        uint8_t* tag);

// Flags a MobileTransport as the host side of the session.
OSMIUM_LINUX_API void OsmiumLinux_SetHostRole(void* transport);

// Starts a host session on an authenticated transport. `tag` is the expected
// 32-byte auth tag; `settings` is the 8x int32 capture config block:
//   [0] displayIndex  [1] maxWidth    [2] maxHeight   [3] maxFps
//   [4] maxBitrate    [5] codec       [6] encoder     [7] udpVideoMtu
// `flags`: bit0 = view-only, bit1 = hide cursor, bit2 = mute audio capture,
//          bit3 = allow privacy screen (macOS-only, ignored on Linux),
//          bit4 = render the peer's mic locally (VirtualMic parity).
OSMIUM_LINUX_API int32_t OsmiumLinux_StartHostConfigured(void* handle, const uint8_t* tag,
                                                         int32_t flags, int32_t timeout,
                                                         void** outHost, const int32_t* settings,
                                                         const char* wallpaperPath);

// Extended-display sessions need a virtual display, which Linux does not
// provide in MVP (virtual display exports are stubs below); always -2.
OSMIUM_LINUX_API int32_t OsmiumLinux_StartHostExtended(void* handle, const uint8_t* tag,
                                                       int32_t flags, int32_t timeout,
                                                       void** outHost, const int32_t* settings,
                                                       const char* wallpaperPath,
                                                       uint32_t targetDisplayId);

// StartHostConfigured with all-zero settings and no wallpaper.
OSMIUM_LINUX_API int32_t OsmiumLinux_StartHost(void* handle, const uint8_t* tag, int32_t flags,
                                               int32_t timeout, void** outHost);

OSMIUM_LINUX_API int32_t OsmiumLinux_HostStatus(void* host);

// Host -> shell out-of-band channel (clipboard etc., AuxData above the wire).
OSMIUM_LINUX_API int32_t OsmiumLinux_SendHostAux(void* handle, const uint8_t* data, int32_t len);
OSMIUM_LINUX_API int32_t OsmiumLinux_PollHostAux(void* handle, uint8_t* data, int32_t capacity);

// Latest pending virtual-gamepad report (14 bytes: index + 13-byte report),
// consumed by the shell's virtual HID / uinput joystick layer.
OSMIUM_LINUX_API int32_t OsmiumLinux_PollHostGamepad(void* handle, uint8_t* data,
                                                     int32_t capacity);

// Injects a gamepad state into the host's uinput Xbox-layout pad. Accepts the
// wire InputGamepadPayload (sizeof) or the 14-byte OsmiumMobileGamepadState
// body layout (controllerIndex, connected, buttonsMask, triggers, thumbs —
// the same layout OsmiumMac_PollHostGamepad hands out). Wire InputGamepad
// packets are injected automatically; this entry exists for shell-driven and
// test-driven injection. Returns 1 on success.
OSMIUM_LINUX_API int32_t OsmiumLinux_SendGamepadReport(void* handle, const uint8_t* state,
                                                       int32_t len);

// Gamepad mapping knobs (Windows gamepad quick-settings parity): swap the
// A/B and X/Y faces, swap the analog triggers, and set a 0..40 % stick
// deadzone. Applies to every later gamepad injection; safe to call mid-session.
OSMIUM_LINUX_API int32_t OsmiumLinux_SetHostGamepadMapping(void* handle, int32_t swapFaces,
                                                          int32_t swapTriggers,
                                                          int32_t deadzonePercent);

// Attaches the secondary MobileTransport used for audio packets.
OSMIUM_LINUX_API void OsmiumLinux_AttachHostAudio(void* handle, void* audio);

OSMIUM_LINUX_API void OsmiumLinux_CancelHostTransport(void* transport);
OSMIUM_LINUX_API void OsmiumLinux_StopHost(void* host);

// Virtual displays (Mutter virtual outputs) are phase 2; stubs keep the FFI
// surface identical to OsmiumMac_*.
OSMIUM_LINUX_API int32_t OsmiumLinux_IsVirtualDisplaySupported(void);
OSMIUM_LINUX_API int32_t OsmiumLinux_CreateVirtualDisplay(uint32_t slotId, int32_t width,
                                                          int32_t height, int32_t refreshHz,
                                                          int32_t physicalWidthMm,
                                                          int32_t physicalHeightMm,
                                                          uint32_t* outDisplayId,
                                                          int32_t* outActualWidth,
                                                          int32_t* outActualHeight);
OSMIUM_LINUX_API void OsmiumLinux_DestroyVirtualDisplay(uint32_t slotId);
OSMIUM_LINUX_API void OsmiumLinux_DestroyAllVirtualDisplays(void);

// Client-side hardware decode probe (NVDEC/VAAPI); stub returns 0 = software
// decode until the FFmpeg hwaccel probe lands.
OSMIUM_LINUX_API int32_t OsmiumLinux_IsHardwareDecodeSupported(int32_t codec);

// Upstream b3da7ce bound auth tag:
// HMAC-SHA256(aesKey32, "OSM1-CONNECT-AUTH-V2" || tag32). Lets the host UI
// verify bound connect_auth tags with the same single implementation the
// engine/daemon use (P2PCoordinator.BindSignalingAuthTag parity).
OSMIUM_LINUX_API int32_t OsmiumLinux_BindSignalingAuthTag(const uint8_t* aesKey32,
                                                          const uint8_t* tag32, uint8_t* out32);

}  // extern "C"
