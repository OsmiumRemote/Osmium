# Windows C# → C++/WinRT Migration Audit

Updated: 2026-12-10
Branch: `feat/cpp`  
Local integration base: `016879f`

This is a working coverage ledger for the Windows migration. A mapped implementation means the code path exists in C++; it does not imply end-to-end runtime equivalence has been verified.

## Upstream Windows changes mapped to C++

| Upstream C# source or behavior | Current C++ implementation | Status |
| --- | --- | --- |
| `App.BossKey.cs`, `Services/BossHotkey.cs`, `Views/SettingsPage.BossKey.cs`, `Views/RemoteSessionWindow.BossKey.cs` | `src/Osmium.App/Core/BossKeyController.ixx`, `src/Osmium.App/App.BossKey.cpp`, Settings ViewModel and XAML | Ported; build/runtime verification pending |
| `Controls/LaunchSplashControl.xaml(.cs)`, launch animation in `MainWindow` | `src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml(.cpp)`, `assets/launch/osmium-launch-atlas.png` | Ported; resource packaging statically checked |
| `App.RemoteConnections.cs`, `Views/RemoteSessionWindow.Connection.cs` | `App.xaml.cpp`, `Core/RemoteSessionCoordinator.cpp`, `RemoteSessionWindow` connection-progress methods and IDL | Ported; build/runtime verification pending |
| `Helpers/Win32CursorHelper.cs`, native cursor-image callbacks | `Core/NativeEngineApi.ixx`, `Core/EmbeddedClientSession.ixx`, `Core/Win32CursorHelper.cpp` | Ported; callback ownership is session-scoped |
| `Views/RemoteSessionWindow.Immersive.cs` and desktop-pair behavior | `RemoteSessionWindow.Immersive.cpp`, `RemoteSessionWindow.xaml.cpp`, native desktop-pair ABI | Ported; runtime/display-layout verification pending |
| `DirectRelayRecovery.cs`, relay preference setting | `Core/DirectRelayRecovery.ixx`, `Core/RemoteSessionCoordinator.cpp`, settings and session menu | Ported; per-transport native API used. Latest master recovery wait and registered-signaling gate were mapped to C++ |
| `OsmiumSettings.AllowLanRemoteControl` / `LanListenPort` | `Core/OsmiumSettings.ixx`, `Core/SettingsService.cpp`, `LanDevicesPage` | JSON persistence, LAN-page controls and shared-service consumers are wired; runtime verification pending |
| Host display behavior (`HostDisplayBehavior`) | `Core/OsmiumSettings.ixx`, `Core/SettingsService.cpp`, `SettingsPage`, `Core/Engine.ixx`, `Core/RemoteSessionCoordinator.cpp` | Settings UI saves immediately using the legacy JSON key; normal and LAN host setup apply the virtual-display mode, `Only` blocks the session virtual display grant, and all host-session finish paths restore topology. Runtime verification pending |
| `LocalizationService.cs` unpackaged-resource fix (remote commit `378a19b`) | `Core/LocalizationService.cpp/.ixx`, `Osmium.App.vcxproj` | Merged and project item registered |
| `P2PCoordinator.ExtendedDisplay.cs`, `SignalingClient.Protocol.cs`, extended-display settings and UI | `Core/RemoteSessionCoordinator.cpp`, `Core/SignalingClient.cpp`, `App.ExtendedDisplay.cpp`, `SettingsService.cpp`, home and device-page actions | Main lifecycle is present: invitation/authentication, independent encrypted host transport, up to eight sessions, virtual-display placement, capture and cleanup. Runtime verification pending |

## Additional behavior inventory and remaining gaps

| Upstream C# source | Behavior | Status |
| --- | --- | --- |
| `Views/LanDevicesPage.xaml.cs`, `Network/Lan/LanRemoteService.cs`, `Network/P2PCoordinator.Lan.cs` | LAN host control, pairing, authorization/revocation, LAN media session, virtual-display behavior and device actions | `Core/LanRemoteService.cpp`, `Core/RemoteSessionCoordinator.cpp`, `Core/LanMediaOffer.ixx/.cpp`, and per-session embedded callbacks implement TLS-pinned pairing, encrypted media authentication, first-frame/Ready/Established, up to four LAN controller sessions, forget/revoke UI and host-display behavior setup/restoration. Source mapped; runtime verification pending |
| `Network/Lan/LanNetwork.cs`, `Network/LanDiscovery.cs` | Private-subnet enumeration/address validation, UDP search packets, nonce/source checks, peer parsing and responder rate limiting | `Core/LanNetwork.ixx/.cpp` and `Core/LanDiscovery.ixx/.cpp` port the subnet checks, manual IPv4/port parsing, search, nonce-checked responder and per-address/global limits; wired to the app-owned host listener |
| `Network/Lan/LanIdentityStore.cs` | ECDSA identity certificate, DPAPI-protected PFX, bounded trust list and atomic persistence | `Core/LanIdentityStore.ixx/.cpp` is used by the shared `LanRemoteService` for pinned TLS, outgoing/incoming pair approval, trust persistence and detected/paired device merging |
| `Network/Lan/LanProtocol.cs`, `LanPairing.cs` | TLS 1.2/1.3 mutual-auth channel, `osmium-lan/1` ALPN/framing, peer certificate pin checks and pairing-code commitment exchange | `Core/LanProtocol.ixx/.cpp` and `Core/LanPairing.ixx/.cpp` are wired to Probe/Pair and encrypted media-session messages |
| `Network/Lan/LanMediaOffer.cs` | Authenticated key/port offer for encrypted LAN media | Ported to `Core/LanMediaOffer.ixx/.cpp`; the 34-byte offer and HMAC auth tag feed the native per-session LAN transport |
| `Network/PortMapping.Terminal.cs`, `Services/WindowsPseudoConsole.cs`, `Views/ShellAssistanceWindow.Terminal.cs` | Terminal commands over the session channel, Windows ConPTY process/pipe lifetime, output/input/resize/cancel and UI | Not migrated. `SshTerminalSession` is the SSH client path and does not replace this host-side ConPTY feature |
| `Views/RemoteSessionWindow.KeyboardHook.cs`, keyboard-hook integration in `InputAndHooks.cs` / `Keyboard.cs` | Low-level keyboard hook, global shortcut suppression, injected-key de-duplication and hook recovery | Not migrated. Current C++ routed key events do not implement `WH_KEYBOARD_LL` behavior |

The six C# files retained in the current branch are reference fragments for remaining gaps; they are not registered in the C++ application project and are not a complete buildable C# implementation.

## Static checks completed

- `origin/master` was fetched through `7bfe237` and merged as `016879f`; its native direct-to-relay recovery changes were reviewed and mapped into C++. The two modify/delete conflicts for migrated `DirectRelayRecovery.cs` and `SignalingClient.cs` were resolved by keeping the C# files deleted and retaining the behavior in C++.
- Patch whitespace checks passed after the integration.
- The LAN and settings XAML/resource XML files parse, and all 1,913 English and Chinese resource keys match.
- The LAN helper/view-model/page files and their project entries are registered; the project XML parses, discovery/manual probe/outbound and incoming pairing strings are matched across English and Chinese, pairing is bound to the selected online unpaired peer, and App owns/injects one service instance so pages do not create independent identity stores.
- `App.xaml.ixx` now declares its direct `std` module dependency; the duplicate `import std;` in `MainWindow.xaml.h` was removed during the module audit.
- The Windows app/updater project item inventory, module dependency graph, XAML event declarations, IDL references and English/Chinese resource key parity were checked statically.
- These checks establish source and project relationships only; they do not establish runtime behavior equivalence.

## Build status and next work

At the start of this follow-up pass the fetched refs were `origin/master=7bfe237`, `my/master=b6539cd`, and `my/feat/cpp=286fce4`. Local `feat/cpp` contains merge commit `016879f` and the pushed LAN media/context commit `286fce4`.

The user-provided VS 18 x64 Debug build reached C++ compilation and reported errors in the LAN media transport wrapper, SSPI/ALPN headers, NCrypt finalization, certificate pointer constness, WinRT JSON `GetObject` macro expansion, duplicate LAN service member definitions, socket default construction, local profile scope, ContentDialog boxing, DispatcherQueue coroutine handoff, and MainWindow localization lookup. Follow-up diagnostics identified `offsetof`, `CertGetPublicKeyLength` constness, the Microsoft UI dispatcher awaiter mismatch, additional title boxing, and byte-width narrowing. Source fixes were committed through `34d03b8`; the current LAN host-display behavior and settings changes remain unbuilt for the user to verify.

An assistant-initiated solution-level build was stopped at the user's request after dependency projects began compiling; it produced no app compile result. No successful build or runtime tests are claimed.

## Startup crash triage

- CDB inspection of `Osmium.exe.25548.dmp` shows a 10-second-old process failing with `0xC000027B` in `Microsoft.UI.Xaml!FailFastWithStowedExceptions`. The stack is in `FrameworkApplication::InvokeOnLaunchActivated` and unwinds to `Application::Start` from `wWinMain`; the associated HRESULT is `0x80070002`.
- The WER file is a partial user dump and does not contain the stowed-exception object, so it cannot identify the missing file/resource or the original throw site. The manually created `Osmium.DMP` is zero bytes.
- The dump's executable image is from the 2026-12-09 23:53 build, while the local executable/PDB were regenerated at 00:13. The current PDB cannot source-map that dump. This does not by itself explain the live Visual Studio breakpoint issue; verify symbol loading for the exact running module and capture a nonempty full dump or first-chance exception log on the next reproduction.

LAN host setup, discovery responses, pairing, manual probing, encrypted media sessions, four concurrent LAN controller windows, transport callback isolation, forget/revoke controls and host virtual-display behavior are now wired through the shared service. Remaining major gaps include the terminal/ConPTY host feature and low-level keyboard hook; the wireless extended-display lifecycle and `RemoteSessionWindow` still need file-to-file behavior audits. No successful build or runtime verification is claimed; the user is running the next build.
