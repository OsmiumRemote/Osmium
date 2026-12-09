# Windows C# → C++/WinRT Migration Audit

Updated: 2026-12-09  
Branch: `feat/cpp`  
Local integration commit: `02e7b58`

This is a working coverage ledger for the Windows migration. A mapped implementation means the code path exists in C++; it does not imply end-to-end runtime equivalence has been verified.

## Upstream Windows changes mapped to C++

| Upstream C# source or behavior | Current C++ implementation | Status |
| --- | --- | --- |
| `App.BossKey.cs`, `Services/BossHotkey.cs`, `Views/SettingsPage.BossKey.cs`, `Views/RemoteSessionWindow.BossKey.cs` | `src/Osmium.App/Core/BossKeyController.ixx`, `src/Osmium.App/App.BossKey.cpp`, Settings ViewModel and XAML | Ported; build/runtime verification pending |
| `Controls/LaunchSplashControl.xaml(.cs)`, launch animation in `MainWindow` | `src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml(.cpp)`, `assets/launch/osmium-launch-atlas.png` | Ported; resource packaging statically checked |
| `App.RemoteConnections.cs`, `Views/RemoteSessionWindow.Connection.cs` | `App.xaml.cpp`, `Core/RemoteSessionCoordinator.cpp`, `RemoteSessionWindow` connection-progress methods and IDL | Ported; build/runtime verification pending |
| `Helpers/Win32CursorHelper.cs`, native cursor-image callbacks | `Core/NativeEngineApi.ixx`, `Core/EmbeddedClientSession.ixx`, `Core/Win32CursorHelper.cpp` | Ported; callback ownership is session-scoped |
| `Views/RemoteSessionWindow.Immersive.cs` and desktop-pair behavior | `RemoteSessionWindow.Immersive.cpp`, `RemoteSessionWindow.xaml.cpp`, native desktop-pair ABI | Ported; runtime/display-layout verification pending |
| `DirectRelayRecovery.cs`, relay preference setting | `Core/DirectRelayRecovery.ixx`, `Core/RemoteSessionCoordinator.cpp`, settings and session menu | Ported; per-transport native API used |
| `LocalizationService.cs` unpackaged-resource fix (remote commit `378a19b`) | `Core/LocalizationService.cpp/.ixx`, `Osmium.App.vcxproj` | Merged and project item registered |
| `P2PCoordinator.ExtendedDisplay.cs`, `SignalingClient.Protocol.cs`, extended-display settings and UI | `Core/RemoteSessionCoordinator.cpp`, `Core/SignalingClient.cpp`, `App.ExtendedDisplay.cpp`, `SettingsService.cpp`, home and device-page actions | Main lifecycle is present: invitation/authentication, independent encrypted host transport, up to eight sessions, virtual-display placement, capture and cleanup. Runtime verification pending |

## Windows behavior still missing a C++ replacement

| Upstream C# source | Missing C++ behavior | Status |
| --- | --- | --- |
| `Views/LanDevicesPage.xaml.cs`, `Network/Lan/LanRemoteService.cs`, `Network/P2PCoordinator.Lan.cs` | LAN discovery, hosting, pairing approval, authorization/revocation, LAN media session and page/navigation integration | Not migrated |
| `Network/Lan/LanDiscovery.cs`, `LanIdentityStore.cs`, `LanMediaOffer.cs`, `LanNetwork.cs`, `LanPairing.cs`, `LanProtocol.cs` | Discovery limits, certificate identity/trust store, pairing and authenticated channel protocol used by LAN service | Not migrated; these helper files are present in local `origin/master` history but absent from the C++ branch |
| `Network/PortMapping.Terminal.cs`, `Services/WindowsPseudoConsole.cs`, `Views/ShellAssistanceWindow.Terminal.cs` | Terminal commands over the session channel, Windows ConPTY process/pipe lifetime, output/input/resize/cancel and UI | Not migrated. `SshTerminalSession` is the SSH client path and does not replace this host-side ConPTY feature |
| `Views/RemoteSessionWindow.KeyboardHook.cs`, keyboard-hook integration in `InputAndHooks.cs` / `Keyboard.cs` | Low-level keyboard hook, global shortcut suppression, injected-key de-duplication and hook recovery | Not migrated. Current C++ routed key events do not implement `WH_KEYBOARD_LL` behavior |

The six C# files retained in the current branch are reference fragments for these gaps; they are not registered in the C++ application project and are not a complete buildable C# implementation.

## Static checks completed

- The local `master` merge (`b75b5c9`) and remote `feat/cpp` localization commit (`378a19b`) are integrated. No merge-conflict paths remain.
- Patch whitespace checks passed after the integration.
- The Windows app/updater project item inventory, module dependency graph, XAML event declarations, IDL references and English/Chinese resource key parity were checked statically.
- These checks establish source and project relationships only; they do not establish runtime behavior equivalence.

## Build status and next work

The solution-context command `MSBuild Osmium.slnx /t:Osmium_App /p:Configuration=Debug /p:Platform=x64` did not reach the `Osmium.App` C++ compile. SDL and Updater linking failed with `LNK1101: incorrect MSPDB140.DLL version`; the installed Visual Studio instance is marked incomplete. The WDK restore also reported an SDK version fallback. No runtime tests were run.

Next migration batch: port LAN discovery/pairing as a Core service plus a C++ page/ViewModel, then wire its navigation and shared device state. After that, port the terminal/ConPTY flow and low-level keyboard hook, then resume the file-to-file behavior audit and build verification.
