# Osmium Linux Host UI (Stage 1)

Flutter Linux desktop shell for the Osmium Linux host (the controlled side), mirroring the
macOS client architecture: a Flutter shell handles signaling in Dart, then
hands sessions to the engine FFI (`libosmium_linux_engine.so`).

## Architecture

```
linux/host_ui/
├── lib/
│   ├── main.dart                       # entry: init controller → runApp
│   ├── app.dart                        # MaterialApp (zh-CN locale, Osmium theme)
│   ├── core/
│   │   ├── constants/osmium_constants.dart   # protocol version, error codes
│   │   └── models/
│   │       ├── device_identity.dart          # 9-digit ID, access code gen
│   │       └── account_models.dart           # account DTOs
│   ├── services/
│   │   ├── signaling/
│   │   │   ├── signaling_client.dart         # [reused from mac] WebSocket signaling
│   │   │   └── local_proxy_policy.dart       # [reused from mac] proxy bypass
│   │   ├── engine/
│   │   │   └── linux_engine_bindings.dart    # OsmiumLinux_* FFI bindings
│   │   ├── storage/
│   │   │   ├── linux_host_store.dart         # identity.txt + ui_settings.json
│   │   │   └── host_log.dart                 # line logger → stdout + file
│   │   └── host/
│   ├── state/
│   │   └── host_controller.dart              # ChangeNotifier: identity, code, signaling
│   └── ui/
│       ├── shell/linux_shell.dart            # left rail (This Device / Settings)
│       ├── host/host_page.dart               # device code + access code + status
│       ├── settings/settings_page.dart       # name, code reset, tray stub
│       ├── theme/osmium_linux_theme.dart     # Osmium brand tokens
│       └── widgets/osmium_card.dart          # card, section header, settings row
├── test/
│   ├── widget_test.dart                      # smoke: host page renders
│   └── render_evidence_test.dart             # renders docs/stage1_*.png
├── docs/
│   ├── stage1_host_page.png                  # widget-rendered host page
│   └── stage1_settings_page.png              # widget-rendered settings page
└── linux/                                    # GTK runner (flutter create shell)
```

## Module provenance

| Module | Source |
|--------|--------|
| `signaling_client.dart` | **Reused** from `mac/lib/services/signaling/` (byte-identical except one `registerErrorStream` port delta) |
| `local_proxy_policy.dart` | **Reused** from `mac/lib/services/signaling/` (byte-identical) |
| `device_identity.dart` | **Reused** from `mac/lib/core/models/` (byte-identical) |
| `account_models.dart` | **Reused** from `mac/lib/core/models/` (byte-identical) |
| `osmium_constants.dart` | Adapted: `userAgent` → `Osmium-Linux`, `osVersion` → Linux |
| `linux_engine_bindings.dart` | **New**: mirrors `mac/lib/services/engine/native_bindings.dart` binding style, symbols from `linux/engine/LinuxHost.h` |
| `linux_host_store.dart` | **New**: identity persistence aligned with `LinuxDaemon.cpp` |
| `host_controller.dart` | **New**: host state machine (identity, code, signaling, settings) |
| UI pages/theme/widgets | **New**: Material 3 port of mac `ui/` composition |

## Identity persistence

`~/.config/osmium-linux-host/identity.txt` — two lines (`deviceId\ndeviceSecret\n`),
the same file read/written by `osmium-linux-daemon`. The UI and daemon share one
identity without conflict: the file wins on load, and a server-side deviceId
reassignment is persisted by whoever received it.

## Registration (Stage 1 evidence)

The app registers with the real signaling server (`wss://api.osmiumremote.org`)
via the reused Dart `signaling_client.dart`. The status light turns green
(`Signaling connected`) on success. The device code shown is the 9-digit code from the
shared identity file.

## Build

```bash
flutter build linux --release
# → build/linux/x64/release/bundle/osmium_linux_host
```

## Stage 2: session bridge (host sessions)

The UI is now a complete host: it accepts sessions itself, no daemon needed.

Flow (ported from `mac/lib/services/session/host_session_controller.dart::_connect`,
same orchestration as `linux/engine/LinuxDaemon.cpp::RunSession`):

1. `incoming_connect` → guards (busy / WebRTC / extended-display / daemon mutex)
2. ECDH P-256 keypair + challenge nonce → `OsmiumLinux_DeriveHostMaterial`
   (temporary code and optional fixed code, dual-tag constant-time compare)
3. `connect_challenge` → `connect_auth` verify → `connect_auth_verified`
   (candidates piggybacked, mac 2-RTT handshake)
4. `bridge_ready` → relay-first transport (`HostRelayPump`, daemon `RelayPump`
   policy) with direct-punch fallback → `OsmiumLinux_StartHostConfigured`
   (the proven auth tag, view-only flag, 5.5s/12s timeouts)
5. Status loop (`OsmiumLinux_HostStatus`, `session_confirm` keepsakes), aux
   clipboard pump (`aux_channel.dart` reused verbatim + `LinuxClipboardBridge`),
   audio transport attach (`OsmiumLinux_AttachHostAudio`, best effort),
   gamepad reports drained (uinput sink = Stage 3)
6. Teardown: `OsmiumLinux_CancelHostTransport` + `OsmiumLinux_StopHost` +
   `session_end`

UI state: session card (phase light, controller name, elapsed, Disconnect button) +
daemon mutual-exclusion banner (one-click Stop/Start service). New modules:

```
lib/services/session/host_session_controller.dart   # orchestration (DI'd engine ops)
lib/services/session/session_signaling.dart         # SessionSignaling iface + adapter
lib/services/session/relay_pump.dart                # daemon-parity host relay pump
lib/services/session/linux_clipboard_bridge.dart    # wl-paste/xclip clipboard bridge
lib/services/session/aux_channel.dart               # [reused from mac] aux framing
lib/services/session/clipboard_image.dart           # [reused from mac]
lib/services/session/relay_packets.dart             # [reused from mac] verbatim
lib/services/engine/osmium_engine.dart               # OsmiumEngine wrapper (mac API 1:1)
lib/services/host/daemon_guard.dart                  # pgrep/systemctl mutex guard
tool/fake_client.dart                                # scripted client (handshake probe)
```

### Verification status

* `flutter test`: 8 tests — full handshake flow (challenge/verified/bridge/
  engine args/streaming/disconnect), fixed-code path, wrong-code reject,
  HOST_BUSY, daemon mutex, plus widget + render evidence.
* Live server: registration + 4024 conflict + daemon banner verified against
  `wss://api.osmiumremote.org`. A LIVE `connect_request` needs a logged-in
  `ltoken` while the server keeps `guestControllerEnabled=false`
  ("only logged-in accounts in good standing can initiate remote control; the controlled side need not log in"); account-less
  requests are silently dropped for UI and daemon alike. `tool/fake_client.dart
  --ltoken <token>` completes the live handshake when a token is available.
* `osmium_host_protocol_test` (engine-side host pipeline): exit 0.

## Stage 3 checklist (TODO)

1. **Gamepad → uinput**: `OsmiumLinux_PollHostGamepad` reports are drained and
   dropped; needs a uinput joystick sink (no `OsmiumLinux_*` export exists —
   either a new C++ export wrapping `LinuxInput` or a dart:ffi uinput writer).
2. **File transfer UI**: `aux_channel.dart` framing is in place (fileBatch
   supported), needs the send/receive surface + temp-dir policy.
3. **Community relay v2** (`_HostRelay.follow` route offers, replacement
   routes) and relay fallback requests (`sendRelayFallback`/`waitForRelayAllocation`).
4. **Approval dialog** ("access code + on-device confirmation") and fixed-code setting UI
   (dual-tag verify code is wired; `fixedAccessCode` getter is plumbed).
5. **Audio polish**: audio transport is punch/relay best-effort; add the
   audio-channel fallback fan-out + bitrate policy.
6. **Tray icon** for `startMinimizedToTray` (preference persisted, stub).
7. **Extended display** (engine virtual-display stubs, `StartHostExtended`).
8. **Settings unification** with `osmium_settings.dart` (capture limits UI).
