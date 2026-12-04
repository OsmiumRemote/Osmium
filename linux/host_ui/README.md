# Osmium Linux Host UI (Stage 1)

Flutter Linux desktop shell for the Osmium Linux host (被控端), mirroring the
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
│       ├── shell/linux_shell.dart            # left rail (本机 / 设置)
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
(`信令已连接`) on success. The device code shown is the 9-digit code from the
shared identity file.

## Build

```bash
flutter build linux --release
# → build/linux/x64/release/bundle/osmium_linux_host
```

## Stage 2 TODO (session bridge)

1. **Session orchestration**: port `host_session_controller.dart` logic — handle
   `incoming_connect`, `connect_auth`, `bridge_ready` events; drive the engine
   via `OsmiumLinux_StartHostConfigured` / `OsmiumLinux_StopHost`.
2. **Access-code verification**: derive session material via
   `OsmiumLinux_DeriveHostMaterial` (ECDH P-256 + sessionToken16 + nonce + code).
3. **Aux channel**: wire `OsmiumLinux_SendHostAux` / `OsmiumLinux_PollHostAux`
   for clipboard sync.
4. **Virtual gamepad**: consume `OsmiumLinux_PollHostGamepad` (14-byte HID
   reports) and feed uinput joystick.
5. **Audio transport**: `OsmiumLinux_AttachHostAudio` for the secondary
   MobileTransport.
6. **Tray icon**: implement `startMinimizedToTray` (currently a stub).
7. **Extended display**: `OsmiumLinux_StartHostExtended` (stub, returns -2
   until Mutter virtual outputs land).
8. **WebRTC / relay**: follow `mac/lib/services/session/` for relay fallback
   and KCP paths.
