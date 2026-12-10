# Per-file Windows C# migration audit

Baseline: `38674b651089dc88cbe06128ced4ff5908d6bc7b` (local Git object). Current authoritative local HEAD: `feat/cpp` at `9e93ae0` (verified from the local repository; no GitHub comparison). This ledger is an inventory, not a claim of equivalence. Filename matches are only candidate locations; every method, UI entry, state transition, error path and persistence format still needs review.

Status legend: `Unreviewed` = mapping not established; `Candidate only` = current C++ files matched by normalized basename, with no method-equivalence claim.

| Old C# file (baseline) | C++ candidate(s) by name | Audit status |
| --- | --- | --- |
| `src/Osmium.App/App.Announcements.cs` | `src/Osmium.App/App.Announcements.cpp` | Candidate only; method audit pending |
| `src/Osmium.App/App.RemoteUpdate.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/App.Updates.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/App.xaml.cs` | `src/Osmium.App/App.xaml`<br>`src/Osmium.App/App.xaml.cpp`<br>`src/Osmium.App/App.xaml.ixx` | Partial: old `_remoteWindows` session-ID map compared with current `App::ConnectSelectedDevice`, `SetClientWindowHandler`, and session-window ownership; multi-window behavior is being restored; full app lifecycle crosswalk pending |
| `src/Osmium.App/Controls/CursorSurface.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Controls/OsmiumLogoControl.xaml.cs` | `src/Osmium.App/UI/Xaml/Control/OsmiumLogoControl.idl`<br>`src/Osmium.App/UI/Xaml/Control/OsmiumLogoControl.xaml`<br>`src/Osmium.App/UI/Xaml/Control/OsmiumLogoControl.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/Control/OsmiumLogoControl.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Controls/SettingsRowCard.xaml.cs` | `src/Osmium.App/UI/Xaml/Control/SettingsRowCard.idl`<br>`src/Osmium.App/UI/Xaml/Control/SettingsRowCard.xaml`<br>`src/Osmium.App/UI/Xaml/Control/SettingsRowCard.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/Control/SettingsRowCard.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Controls/TogglePasswordBox.xaml.cs` | `src/Osmium.App/UI/Xaml/Control/TogglePasswordBox.idl`<br>`src/Osmium.App/UI/Xaml/Control/TogglePasswordBox.xaml`<br>`src/Osmium.App/UI/Xaml/Control/TogglePasswordBox.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/Control/TogglePasswordBox.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Controls/VerticallyAlignedTextBox.cs` | `src/Osmium.App/UI/Xaml/Control/VerticallyAlignedTextBox.cpp`<br>`src/Osmium.App/UI/Xaml/Control/VerticallyAlignedTextBox.h`<br>`src/Osmium.App/UI/Xaml/Control/VerticallyAlignedTextBox.idl` | Candidate only; method audit pending |
| `src/Osmium.App/Controls/VolumeSliderMenuItem.cs` | `src/Osmium.App/UI/Xaml/Control/VolumeSliderMenuItem.cpp`<br>`src/Osmium.App/UI/Xaml/Control/VolumeSliderMenuItem.h`<br>`src/Osmium.App/UI/Xaml/Control/VolumeSliderMenuItem.idl` | Candidate only; method audit pending |
| `src/Osmium.App/Helpers/DeviceRenameDialogHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/DisplayHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/HeroCardShadowHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/ImmersiveWindowHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/PopupCornerHelper.cs` | `src/Osmium.App/UI/Shell/PopupCornerHelper.cpp`<br>`src/Osmium.App/UI/Shell/PopupCornerHelper.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Helpers/QrCodeBitmap.cs` | `src/Osmium.App/Core/QrCodeBitmap.cpp`<br>`src/Osmium.App/Core/QrCodeBitmap.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Helpers/RemotePowerDialogHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/StartupHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/SystemServiceHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/TaskbarFlashHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/TrayIconHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/TrimmedToolTip.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/WallpaperHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Helpers/Win32CursorHelper.cs` | `src/Osmium.App/Core/Win32CursorHelper.cpp`<br>`src/Osmium.App/Core/Win32CursorHelper.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Helpers/WindowManagerHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/MainWindow.NavigationAndDialogs.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/MainWindow.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Windows/MainWindow.idl`<br>`src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml`<br>`src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Program.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Services/AnnouncementService.cs` | `src/Osmium.App/Core/AnnouncementService.cpp`<br>`src/Osmium.App/Core/AnnouncementService.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Services/LocalizationService.cs` | `src/Osmium.App/Core/LocalizationService.cpp`<br>`src/Osmium.App/Core/LocalizationService.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Services/PortMappingMessages.cs` | `src/Osmium.App/Core/PortMappingMessages.cpp`<br>`src/Osmium.App/Core/PortMappingMessages.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Services/StartupWindowsUpdate.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Services/UpdateService.cs` | `src/Osmium.App/Core/UpdateService.cpp`<br>`src/Osmium.App/Core/UpdateService.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Views/AccountPage.AuthFlows.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/AccountPage.OAuth.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/AccountPage.Paging.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/AccountPage.QrLogin.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/AccountPage.SecurityAndDevices.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/AccountPage.TouchLayouts.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/AccountPage.TwoFaAndKeys.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/AccountPage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/AccountPage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/AccountPage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/AccountPage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/AccountPage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/CloudCaptchaWindow.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Windows/CloudCaptchaWindow.idl`<br>`src/Osmium.App/UI/Xaml/View/Windows/CloudCaptchaWindow.xaml`<br>`src/Osmium.App/UI/Xaml/View/Windows/CloudCaptchaWindow.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Windows/CloudCaptchaWindow.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/FileTransferPage.Queue.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/FileTransferPage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/FileTransferPage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/FileTransferPage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/FileTransferPage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/FileTransferPage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/FileWorkspaceQueue.cs` | `src/Osmium.App/Core/FileWorkspaceQueue.cpp`<br>`src/Osmium.App/Core/FileWorkspaceQueue.ixx` | Candidate only; method audit pending |
| `src/Osmium.App/Views/GamepadMapperPage.PollingAndVisuals.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/GamepadMapperPage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/GamepadMapperPage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/GamepadMapperPage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/GamepadMapperPage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/GamepadMapperPage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/PeerDevicePage.ActionsAndWallpaper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/PeerDevicePage.RemoteUpdate.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/PeerDevicePage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/PeerDevicePage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/PeerDevicePage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/PeerDevicePage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/PeerDevicePage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/PortMappingPage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/PortMappingPage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/PortMappingPage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/PortMappingPage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/PortMappingPage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/QuickLaunchPage.AddDialog.cs` | `src/Osmium.App/UI/Xaml/View/Pages/QuickLaunchPage.xaml`, `ViewModels/QuickLaunchViewModel.*`, `App.xaml.cpp` | Partial audit: host selection, browse/validate/save flow mapped; current one-panel Expander does not preserve the old 3-step eligible-host wizard, icon preview or step animation |
| `src/Osmium.App/Views/QuickLaunchPage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/QuickLaunchPage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/QuickLaunchPage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/QuickLaunchPage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/QuickLaunchPage.xaml.h`, `ViewModels/QuickLaunchViewModel.*`, `App.xaml.cpp` | Partial audit: C# manually populated string `ComboBoxItem`s; C++ binds object entries through `DisplayMemberPath`. The latter conflicted with the global style's `ItemTemplate`; `OsmiumDesignSystem.xaml` now keeps ComboBox styles presentation-only. Fetch/filter/browse/validate/launch/cancel/delete are mapped; old saved-app icon/status tiles remain missing. Runtime crash fix is verified |
| `src/Osmium.App/Views/RemoteConnectPage.Connection.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteConnectPage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/RemoteConnectPage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/RemoteConnectPage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/RemoteConnectPage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/RemoteConnectPage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/RemoteHomePage.ExtendedDisplay.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteHomePage.StatusAndActions.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteHomePage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/RemoteHomePage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/RemoteHomePage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/RemoteHomePage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/RemoteHomePage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/RemoteSessionWindow.AudioVolume.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.ClipboardAndFiles.cs` | `src/Osmium.App/UI/Xaml/View/Windows/RemoteSessionWindow.xaml.cpp`, `Core/EmbeddedClientSession.ixx`, `Core/RemoteSessionCoordinator.cpp`, `App.xaml.cpp`, `App.FileWorkspace.cpp` | Partial: per-session clipboard feature state and activated-session send routing mapped; session-local remote clipboard sequence and host Aux isolation are present. Transfer progress, incoming/outgoing file operations, file workspace, port mapping, cancel/close cleanup, and preferences remain method-audit items |
| `src/Osmium.App/Views/RemoteSessionWindow.DisplayMode.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.HostDisplaySettings.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.InputAndHooks.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.Keyboard.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.MenuAndOsd.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.NetworkOsd.cs` | `src/Osmium.App/UI/Xaml/View/Windows/RemoteSessionWindow.NetworkOsd.cpp` | Candidate only; method audit pending |
| `src/Osmium.App/Views/RemoteSessionWindow.SessionVirtualDisplay.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.SmartMouse.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.TitleBar.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.Win32AndPacer.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/RemoteSessionWindow.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Windows/RemoteSessionWindow.idl`<br>`src/Osmium.App/UI/Xaml/View/Windows/RemoteSessionWindow.xaml`<br>`src/Osmium.App/UI/Xaml/View/Windows/RemoteSessionWindow.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h` | Partial: lifecycle is mapped by session ID through `RemoteSessionCoordinator` and `App::m_clientSessionWindows`; display/input/audio UI audit remains pending. Legacy `RemoteSessionWindow.ClipboardAndFiles.cs` owns a per-window Aux channel. Current App clipboard polling selects the activated session ID and calls session-ID-scoped Aux feature/send methods; each PendingSession records its received clipboard sequence. Native host Aux now uses a host-only channel. Static source review only; build/runtime verification pending. |
| `src/Osmium.App/Views/ServerAnnouncementWindow.cs` | `src/Osmium.App/UI/Xaml/View/Windows/ServerAnnouncementWindow.idl`<br>`src/Osmium.App/UI/Xaml/View/Windows/ServerAnnouncementWindow.xaml`<br>`src/Osmium.App/UI/Xaml/View/Windows/ServerAnnouncementWindow.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Windows/ServerAnnouncementWindow.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/SettingsPage.Advanced.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/SettingsPage.HandlersAndDevices.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/SettingsPage.ShellCredentials.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/SettingsPage.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Pages/SettingsPage.idl`<br>`src/Osmium.App/UI/Xaml/View/Pages/SettingsPage.xaml`<br>`src/Osmium.App/UI/Xaml/View/Pages/SettingsPage.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Pages/SettingsPage.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/ShellAssistanceWindow.Terminal.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/ShellAssistanceWindow.cs` | `src/Osmium.App/UI/Xaml/View/Windows/ShellAssistanceWindow.idl`<br>`src/Osmium.App/UI/Xaml/View/Windows/ShellAssistanceWindow.xaml`<br>`src/Osmium.App/UI/Xaml/View/Windows/ShellAssistanceWindow.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Windows/ShellAssistanceWindow.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.App/Views/TouchLayoutManager.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.App/Views/UpdateAnnouncementWindow.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Helpers/DpapiStorageHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Helpers/QrCodeEncoder.cs` | `src/Osmium.App/Core/QrCodeEncoder.cpp`<br>`src/Osmium.App/Core/QrCodeEncoder.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Interop/NativeMethods.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Interop/WindowsCompatibility.cs` | `src/Osmium.App/Core/WindowsCompatibility.cpp`<br>`src/Osmium.App/Core/WindowsCompatibility.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Interop/WindowsPowerStatus.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Models/AccountModels.cs` | `src/Osmium.App/Core/AccountModels.cpp`<br>`src/Osmium.App/Core/AccountModels.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Models/AppVersionInfo.cs` | `src/Osmium.App/Core/AppVersionInfo.cpp`<br>`src/Osmium.App/Core/AppVersionInfo.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Models/DeviceIdentity.cs` | `src/Osmium.App/Core/DeviceIdentity.cpp`<br>`src/Osmium.App/Core/DeviceIdentity.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Models/OsmiumSettings.cs` | `src/Osmium.App/Core/OsmiumSettings.cpp`<br>`src/Osmium.App/Core/OsmiumSettings.ixx` | Partial method review: `RecentSessionRecord` fields/derived display properties and the default-false `HostLockScreenAfterSession` preference are represented in C++. Full model/default crosswalk remains pending |
| `src/Osmium.Core/Models/ServerAnnouncement.cs` | `src/Osmium.App/Core/ServerAnnouncement.cpp`<br>`src/Osmium.App/Core/ServerAnnouncement.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/AuxTransferChannel.cs` | `src/Osmium.App/Core/AuxTransferChannel.cpp`<br>`src/Osmium.App/Core/AuxTransferChannel.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/CloudRelayTransport.cs` | `src/Osmium.App/Core/CloudRelayTransport.cpp`<br>`src/Osmium.App/Core/CloudRelayTransport.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/DirectRelayRecovery.cs` | `src/Osmium.App/Core/DirectRelayRecovery.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/FileWorkspace.cs` | `src/Osmium.App/Core/FileWorkspaceClient.ixx/.cpp`, `FileWorkspaceStorage`, `RemoteSessionCoordinator`, `App.FileWorkspace.cpp` | Partial: C++ workspace methods now resolve a `FileWorkspaceClient` through the requested session ID; full browse/queue/cancel/progress/persistence method crosswalk remains pending |
| `src/Osmium.Core/Network/LocalProxyPolicy.cs` | `src/Osmium.App/Core/LocalProxyPolicy.cpp`<br>`src/Osmium.App/Core/LocalProxyPolicy.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/P2PCoordinator.ExtendedDisplay.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Network/P2PCoordinator.HostSession.cs` | `src/Osmium.App/Core/RemoteSessionCoordinator.cpp/.ixx`, `WindowsPowerManagement.cpp/.ixx`, `SettingsService.cpp`, `SettingsPage.xaml(.cpp)`, `SettingsViewModel.*` | Partial method review: incoming host teardown snapshots established state and the setting, restores native/display/power resources, then requests workstation lock. Cloud `session_confirm` and LAN peer Ready establish the flag; setup failure/rejection does not. Static source only; app and service-host runtime behavior unverified |
| `src/Osmium.Core/Network/P2PCoordinator.SessionVirtualDisplay.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Network/P2PCoordinator.cs` | `src/Osmium.App/Core/RemoteSessionCoordinator.cpp/.ixx`, `src/Osmium.App/Core/Engine.ixx`, `src/Osmium.App/App.xaml.cpp` | P0 partial audit: old `_clientSessions` supports multiple outgoing sessions and simultaneous host/controller roles; current Core/App singleton guards were identified and changed to per-target session checks plus session-ID window map. Other per-session resources and runtime behavior remain unaudited |
| `src/Osmium.Core/Network/PortMappingClient.cs` | `src/Osmium.App/Core/PortMappingBridge.ixx/.cpp`, `PortMappingProtocol`, `RemoteSessionCoordinator`, `App.xaml.cpp` | Method review: per-session bridge; same allow/approval/stop/open/data/end/reset flow; 60s approval, 12s open and 16-connection limits match. C++ `StartAcceptLoop` timeout aligned from 10s to 12s. Bridge/session teardown and persistence compatibility still need end-to-end review |
| `src/Osmium.Core/Network/PortMappingHost.cs` | `src/Osmium.App/Core/PortMappingBridge.ixx/.cpp`, `PortMappingProtocol`, `App.xaml.cpp` | Method review: per-host-session bridge; same 32-rule and 16-connection limits, approval serialization, shell authorization and TCP forwarding. Thread/queue backpressure and teardown behavior still need review; no build/runtime verification |
| `src/Osmium.Core/Network/RelayDiagnostics.cs` | `src/Osmium.App/Core/RelayDiagnostics.cpp`<br>`src/Osmium.App/Core/RelayDiagnostics.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/RelaySendWindow.cs` | `src/Osmium.App/Core/RelaySendWindow.cpp`<br>`src/Osmium.App/Core/RelaySendWindow.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/SignalingClient.Protocol.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Network/SignalingClient.RemoteUpdate.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Network/SignalingClient.SessionLifecycle.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Network/SignalingClient.cs` | `src/Osmium.App/Core/SignalingClient.cpp`<br>`src/Osmium.App/Core/SignalingClient.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/StaggeredTcpConnect.cs` | `src/Osmium.App/Core/StaggeredTcpConnect.cpp`<br>`src/Osmium.App/Core/StaggeredTcpConnect.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Network/WebRtcPeerTransport.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/AccountService.HttpAndStorage.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/AccountService.TouchLayouts.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/AccountService.cs` | `src/Osmium.App/Core/AccountService.cpp`<br>`src/Osmium.App/Core/AccountService.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Services/DeviceWallpaperStore.cs` | `src/Osmium.App/Core/DeviceWallpaperStore.cpp`<br>`src/Osmium.App/Core/DeviceWallpaperStore.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Services/EngineService.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/LoggingService.cs` | `src/Osmium.App/Core/LoggingService.cpp`<br>`src/Osmium.App/Core/LoggingService.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Services/QuickLaunchHostService.cs` | `src/Osmium.App/Core/QuickLaunchHostService.cpp`<br>`src/Osmium.App/Core/QuickLaunchHostService.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Services/RemotePowerService.cs` | `src/Osmium.App/Core/RemotePowerService.cpp`<br>`src/Osmium.App/Core/RemotePowerService.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Services/ServiceAutoStartHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/ServiceBootHostSupervisor.cs` | `src/Osmium.App/Core/ServiceBootHostSupervisor.cpp`<br>`src/Osmium.App/Core/ServiceBootHostSupervisor.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Services/SettingsService.ExtendedDisplay.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/SettingsService.cs` | `src/Osmium.App/Core/SettingsService.cpp`<br>`src/Osmium.App/Core/SettingsService.ixx` | Recent-history methods now have matching camelCase JSON read/write for device ID, alias, nullable remark, UTC timestamp, formatted ID and display name; app cap is 12. Static comparison only; build and settings.json round trip remain unverified. Other settings methods still need member-level review |
| `src/Osmium.Core/Services/ShellCredentialStore.cs` | `src/Osmium.App/Core/ShellCredentialStore.cpp`<br>`src/Osmium.App/Core/ShellCredentialStore.ixx` | Candidate only; method audit pending |
| `src/Osmium.Core/Services/WakeOnLanService.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/WindowsClipboardHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/WindowsEnergySaverSession.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/WindowsFileClipboard.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/WindowsSleepPrevention.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Core/Services/WindowsWallpaperHelper.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Update/ReleaseIndex.cs` | `src/Osmium.App/Core/ReleaseIndex.cpp`<br>`src/Osmium.App/Core/ReleaseIndex.ixx` | Candidate only; method audit pending |
| `src/Osmium.Update/UpdateDownloadClient.cs` | `src/Osmium.App/Core/UpdateDownloadClient.cpp`<br>`src/Osmium.App/Core/UpdateDownloadClient.ixx` | Candidate only; method audit pending |
| `src/Osmium.Update/UpdateHandoff.cs` | `src/Osmium.App/Core/UpdateHandoff.cpp`<br>`src/Osmium.App/Core/UpdateHandoff.ixx` | Candidate only; method audit pending |
| `src/Osmium.Update/WindowsUpdateLocation.cs` | `src/Osmium.App/Core/WindowsUpdateLocation.cpp`<br>`src/Osmium.App/Core/WindowsUpdateLocation.ixx` | Candidate only; method audit pending |
| `src/Osmium.Updater/InstalledService.cs` | `src/Osmium.Updater/InstalledService.cpp`<br>`src/Osmium.Updater/InstalledService.ixx` | Candidate only; method audit pending |
| `src/Osmium.Updater/MainWindow.xaml.cs` | `src/Osmium.App/UI/Xaml/View/Windows/MainWindow.idl`<br>`src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml`<br>`src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml.cpp`<br>`src/Osmium.App/UI/Xaml/View/Windows/MainWindow.xaml.h` | Candidate only; method audit pending |
| `src/Osmium.Updater/Program.cs` | — | Unreviewed; manual mapping required |
| `src/Osmium.Updater/UpdateTransaction.cs` | `src/Osmium.App/Core/UpdateTransaction.cpp`<br>`src/Osmium.App/Core/UpdateTransaction.ixx` | Candidate only; method audit pending |
| `src/Osmium.Updater/UpdaterStrings.cs` | — | Unreviewed; manual mapping required |

## Current C# reference fragments added after the baseline

These are not part of the 137-file baseline but remain in the current source tree.

| Current C# file | C++ candidate | Audit status |
| --- | --- | --- |
| `src/Osmium.Core/Network/P2PCoordinator.Lan.cs` | `src/Osmium.App/Core/RemoteSessionCoordinator.cpp/.ixx`, `Core/Engine.ixx` | LAN coordinator method crosswalk pending |
| `src/Osmium.Core/Network/Lan/LanRemoteService.cs` | `src/Osmium.App/Core/LanRemoteService.cpp/.ixx`, `LanDiscovery`, `LanProtocol`, `LanPairing`, `LanIdentityStore` | LAN service method crosswalk pending |

## Quick Launch method-level audit (partial)

| Old C# behavior/methods | Current C++ path | Finding |
| --- | --- | --- |
| `QuickLaunchPage_Loaded`, `QuickLaunchPage_Unloaded`, `LoadAppsAsync`, `RebuildDeviceFilterCombo`, `ResolveDeviceDisplayName`, `GetLiveDeviceStatus` | `App::RefreshQuickLaunchApps`, `App::RefreshQuickLaunchPageState`, `QuickLaunchViewModel::ReplaceSavedApps`, `ApplyDeviceFilter`, `QuickLaunchEntry` | Data fetch, login state, account-device filtering, and notifications are mapped. App owns signaling/account subscriptions instead of a page Loaded/Unloaded subscription pair. Static review only. |
| `BuildAppIconTile`, `LoadIconIntoImageAsync`, `DecodeDataUriToBitmapAsync`, `DecodeGrayscaleDataUriToBitmapAsync`, `RenderLauncherGrid` | `QuickLaunchPage.xaml`, `QuickLaunchEntry`, `QuickLaunchViewModel` | Current UI is a text `ListView`; the old app-icon tiles, cached/gray icon display, online/availability status dot, tooltip, and tile context menu are absent. |
| `HandleAppTileClickedAsync` | `App::HandleQuickLaunchAction`, `StartQuickLaunch`, `MainWindow::ConfirmLocalQuickLaunchAsync`, `HandleQuickLaunchStartResponse`, `RemoteSessionCoordinator`, `RemoteConnectViewModel` | Remote saved-app launch and readiness-to-session flow are present. Local saved-app launch now displays the old confirmation prompt before `LaunchLocalExecutable`. Source mapping complete for this behavior; build/runtime verification pending. |
| `ConfirmDeleteAppAsync` | `App::DeleteQuickLaunchApp` | Confirmation dialog and refresh-on-success are mapped. |
| `OpenAddWizard`, `BuildEligibleHostList`, `PopulateWizardHostChoices`, `SelectWizardHost`, `TransitionWizardStep`, `ValidateAndAdvanceAsync`, `SubmitWizardAddAsync` | `QuickLaunchPage.xaml`, `QuickLaunchViewModel`, `App::HandleQuickLaunchAction`, `BrowseQuickLaunchDirectory`, `ValidateQuickLaunchPath`, `AddQuickLaunchApp` | Browse, validate, and save are present, but the old 3-step wizard's explicit eligible-host picker, confirmation/preview page, and animated step transitions were replaced by a single Expander form. `RequestSelected` depends on the device selected on Remote Connect instead of presenting the old eligible host list. Behavior/UI parity is partial. |
| `.11600.dmp` Quick Launch crash | `QuickLaunchPage.xaml`, `Styles/OsmiumDesignSystem.xaml`, local `ItemsControl_Partial.cpp` source | The page ComboBox combined `DisplayMemberPath` with a `Style`-supplied `ItemTemplate`; local WinUI source rejects that pair with `E_UNEXPECTED` during container preparation. The app-wide style no longer injects item/content templates. The dump lacks the stowed payload and does not identify the exact loaded XAML DLL revision; runtime causation remains unverified. |

The migration still needs a C++ Quick Launch UI parity pass: restore the user-visible eligible-host choice, the remaining confirmation/preview flow, saved-app icon/status presentation, and trace the measure failure with a full dump if it reproduces. No build or runtime validation was done in this pass.
## Multi-session transport and remote-window audit (P0, partial)

| Old C# source/behavior | Current C++ source | Finding |
| --- | --- | --- |
| `P2PCoordinator.cs`: `_clientSessions`, `IsControllingDevice`, `IsControlledByDevice`, `ConnectToRemoteAsync`; explicit comment that host and controller roles can run at the same time | `Core/RemoteSessionCoordinator.cpp/.ixx`: `sessions_`, `hostSessions_`, `m_extendedDisplays`, `Connect`, `HandleIncomingConnect`, `IsControlledByDevice`, `IsControllingDevice` | The C++ singleton guards (`sessions_.empty()` and cross-role checks) contradicted the old per-session dictionary. This worktree now allows distinct target sessions and client/host coexistence while rejecting same-target reverse/duplicate sessions. Incoming host approval reservations are tracked by session ID; normal host sessions remain single-host. Static only. |
| `App.xaml.cs`: `_remoteWindows` keyed by session ID; `LaunchRemoteSessionWindowAsync` replaces only a window for the same session | `App.xaml.cpp/.ixx`: `ConnectSelectedDevice`, `SetClientWindowHandler`, `m_clientSessionWindows`, `m_pendingRemoteConnectionWindow` | The former primary-window singleton is now an active-window map plus a separate pending connection window. The app permits another connection after the previous stream reaches its own window. Runtime behavior is unverified. |
| Per-session Aux, port mapping, file workspace, cancellation, transport and window close | `PendingSession` owns transport/relay/embedded/Aux/port mapping/workspace; native host Aux callback has a separate host-only channel; workspace and port-mapping lookups accept session/target IDs | Clipboard polling follows the activated window session ID and calls session-scoped Aux operations. Workspace and port-mapping lookups resolve by target/session ID with no client-workspace singleton alias. Method-level lifecycle parity and runtime behavior remain unaudited. |

No build was run, per the current toolchain constraint. The remaining work is to verify all session-scoped operations and teardown paths, and to audit session-window settings/input state against the C# partials.
| `RemoteSessionWindow.ClipboardAndFiles.cs` per-window Aux/copy/file routing | `RemoteSessionWindow.xaml.cpp`, `EmbeddedClientSession`, `RemoteSessionCoordinator`, `App::SynchronizeClipboard`, `App.FileWorkspace.cpp` | Current App polling captures the activated session ID and sends clipboard text/images/files through that session's Aux channel. `PendingSession` tracks remote clipboard sequence, while the native host callback uses host-owned Aux. The app workspace and port-mapping APIs now resolve sessions by target/session ID. Static mapping only; clipboard edge cases, transfer queue parity and per-session teardown still need method review/runtime verification. |
