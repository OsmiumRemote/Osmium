# UI XAML and code-behind migration plan

Updated: 2026-12-11  
Reference: local `feat/cpp` worktree at `d209209`, with the subsequent Remote Session title-tab batch tracked below.

This plan covers visual controls that are currently assembled in C++ code-behind and the remaining screen-by-screen layout parity review. It does not treat all code-behind as a problem: Win32 integration, window lifetime, pointer/input hooks, native capture setup, and event adapters still belong in C++ where they express platform behavior.

## Current findings

Static source inspection found UI construction mixed into application orchestration and page/window implementations:

| Area | Current C++ location | Candidate extraction |
| --- | --- | --- |
| Extended-display picker and progress dialog | `src/Osmium.App/App.ExtendedDisplay.cpp` | Empty/progress content and candidate rows now use shared AppResources templates; C++ retains the `ListView` instance, selected index, dialog lifetime, and invite flow |
| Local and account-device rename form | `App.LocalDevice.cpp`, `App.xaml.cpp::RunPeerManagement` | Completed in this batch: both entry points use one `DeviceRenameDialogViewModel` and the shared XAML `DeviceRenameDialogContentTemplate`; save/clear actions, session locks, async account call, error feedback and post-save refresh stay in App. Static review only; build/runtime verification pending |
| Port-mapping rule editor and approval dialogs | `App.xaml.cpp::EditPortMapping`, `Styles/AppResources.xaml`, `ViewModels/PortMappingRuleDialogViewModel.*` | Rule fields/error state now render in a shared typed XAML template; App retains address/port validation, persistence, replacement and activation policy. The existing host approval message remains data-bound through MainWindow's XAML dialog. Static review only; runtime flow pending |
| Touch Layout rename/delete prompts | `App.TouchLayouts.cpp`, `ViewModels/TouchLayoutsViewModel.*`, `Styles/AppResources.xaml` | Rename input now binds to the existing page ViewModel; delete confirmation uses the shared message template. App retains owner/revision checks and service calls; import/export and editor visuals remain separate audit items |
| Account-device list cards and paging | `src/Osmium.App/Views/AccountPage.SecurityAndDevices.cs`, `src/Osmium.App/UI/Xaml/Control/AccountDevicesPane.xaml`, `src/Osmium.App/App.xaml.cpp::ApplyAccountDeviceList` | The shared XAML card now separates the legacy device title from localized status/OS/IP details. The C# flow removes a device directly without a confirmation dialog; per-device action placement, device count, and 100-item pagination remain to be restored or explicitly mapped. `AccountDevicesPane` is also used by Remote Connect, where `SelectedAccountDevice` is the connection target; keep the page-management selection separate when restoring row actions |
| Session virtual-display configuration | `RemoteSessionWindow.xaml`, `ViewModels/SessionVirtualDisplayDialogViewModel.*`, `RemoteSessionWindow.xaml.cpp` | Completed in this batch: a typed XAML template/resource owns the form and dialog; a small ViewModel holds values and validation state. The window retains XamlRoot/theme, input release/restore, request submission, and session result handling. Static review only; build/runtime layout review remains open |
| Remote-session title display tabs | `RemoteSessionWindow.xaml`, `RemoteSessionWindow.TitleBar.cpp`, `ViewModels/RemoteDisplayTabEntry.*` | The display tabs, path shapes, button template, tooltip and text stay in XAML; the entry exposes the active font weight and legacy 185/150-DIP width rule as bindings. C++ supplies display labels and updates selection/hover/theme state without constructing controls |
| Remote keyboard text input | `RemoteSessionWindow.xaml`, `ViewModels/RemoteSessionViewModel.*`, `RemoteSessionWindow.xaml.cpp` | The multiline input and localized dialog use a XAML template bound to the existing session ViewModel; the window retains input permission checks, keyboard-capture suspension/restoration and native text send |
| Remote Home extended-display card and rows | `src/Osmium.App/App.ExtendedDisplay.cpp`, `src/Osmium.App/UI/Xaml/View/Pages/RemoteHomePage.xaml.cpp` | Completed in the current batch: an `IVectorView<ListEntry>` carries session ID, device label, and detail fields; XAML owns the card header, active-count badge, action buttons, and row template. Runtime review remains pending |
| LAN pair/forget confirmation content | `src/Osmium.App/UI/Xaml/View/Pages/LanDevicesPage.xaml.cpp` | A shared AppResources `DataTemplate` now renders the dynamic message string; dialog ownership, cancellation, timeout, and action handling remain in C++ |
| Local Quick Launch confirmation message | `MainWindow.xaml.cpp::ConfirmLocalQuickLaunchAsync` | The body TextBlock now renders through a shared AppResources template with the existing 13-DIP typography and 400-DIP width; MainWindow keeps the XamlRoot, theme, title, buttons and result |
| Peer power/update and Quick Launch delete message content | `App.xaml.cpp`, `Styles/AppResources.xaml` | Three repeated wrapped-message TextBlocks now use shared 400-DIP, 420-DIP, or unconstrained XAML templates; App keeps action policy, data, title, XamlRoot, theme and button semantics |
| Settings option collections | `src/Osmium.App/UI/Xaml/View/Pages/SettingsPage.xaml.cpp` | Fixed startup-window-mode and host-display-behavior choices now use XAML `ComboBoxItem` elements and matching locale `x:Uid` keys; keep capability-dependent choices data-driven and audit the remaining rows |
| Appearance preferences and window theme refresh | `App.xaml.cpp`, `Core/LocalizationService.cpp`, `AccountChallengePresenter.cpp`, `CloudCaptchaWindow.xaml.cpp`, `WindowThemeService.cpp` | Preference persistence/restart policy and app-owned window refresh now live in `App.Appearance.cpp`; `auto` leaves the new process language override unset, while explicit languages are applied before XAML startup. Active CAPTCHA windows follow the selected theme; the native frame reads the root's `ActualTheme`, and caption button colors are reset for `System` |
| Boss-key capture dialog | `MainWindow.xaml`, `App.BossKey.cpp` | The dialog and read-only capture TextBox now live in MainWindow XAML; C++ retains modifier/key capture and hotkey registration. An event revoker removes the capture handler when the dialog closes |
| SSH host-key trust prompt | `ShellAssistanceWindow.xaml`, `ShellAssistanceWindow.xaml.cpp` | The ContentDialog and fingerprint text block now live in XAML with localized title/actions; C++ still owns the fingerprint comparison, cancellation/deadline, trust decision and session lifecycle |
| Quick Launch page and wizard transitions | `QuickLaunchPage.xaml`, `QuickLaunchPage.xaml.cpp` | The three-stage page, host/browser/preview templates, stepper, transforms and content layout are in XAML. C++ still constructs the page/step Storyboards and their `DoubleAnimation`/easing objects because the outgoing/incoming targets and direction vary and transitions are cancelled by generation. See the focused extraction plan below |
| Device and audio menu items | `RemoteSessionWindow.HostDisplaySettings.cpp`, `RemoteSessionWindow.AudioVolume.cpp` | Consider data-bound menu items where the control supports the needed template/command behavior; retain code that depends on live OS device enumeration |

The SettingsPage batches restore the legacy standalone icon row for startup window mode and the host-display selector's icon and 240–360 DIP width limits. Fixed startup/host choices and the launch-animation, keep-awake, boss-key, automatic-relay, fixed-frame-rate, wake-display, energy-saver, capture-permission, driver-approval, host-alert, popup, and host-session-lock labels now live in XAML resources. Remaining settings handlers and layout still need review.

The Remote Home batch moves the virtual-display card's fixed labels, active-count badge, action buttons, and dynamic rows into XAML. `ListEntry.Id` remains the session ID used by the disconnect action, while the row model carries the device name and formatted output detail separately. XAML renders the legacy title/subtitle hierarchy, count badge, two-line row typography, border, spacing, and disconnect button. Runtime review remains pending.

The LAN devices page now uses one XAML message template for the forget-confirmation and pairing dialogs. C++ supplies each localized or remote message as the template data and retains the dialog `XamlRoot`, pairing deadline, cancellation, and result handling.

The shared `AppResources.xaml` now contains message, progress, and extended-display target-row templates. LAN messages, shell approval, and extended-display empty/progress/candidate content supply data; their event, approval, timeout, selected-index, and cancellation flows remain in their current owners.

The largest visual code-behind files are `RemoteSessionWindow.xaml.cpp`, `ShellAssistanceWindow.xaml.cpp`, and `MainWindow.xaml.cpp`. Appearance policy has been split from `App.xaml.cpp` into `App.Appearance.cpp`; this removes preference and window-refresh orchestration from the application entry implementation without moving platform window operations into XAML. File size alone is not a reason to split the remaining files: first move static visual structure and bindable state, then split behavior by domain.

## Migration rules

1. Compare each old C# view and its partial classes with the current XAML, IDL, ViewModel, and C++ call path before changing it. Record missing behavior and resources first.
2. Put fixed visual structure, labels, spacing, templates, states, and accessibility metadata in XAML. Keep `x:Uid` and the existing `.resw` resource model.
3. Represent repeated rows and options as typed data plus `DataTemplate`/`ItemsControl` bindings. Do not construct a second visual tree for every item in page code.
4. Keep event handlers as thin adapters. Move persistence, validation, network requests, and session state to the owning ViewModel or service; do not make XAML own transport or account policy.
5. Preserve platform-specific code-behind for HWND/AppWindow operations, title-bar integration, raw input, pointer capture, native media setup, and lifetime-sensitive WinUI event wiring.
6. Reuse the shared design resources for spacing, typography, row cards, separators, button styles, and empty/error states. Avoid page-specific inline values when an existing token already represents that intent.
7. Keep dialog ownership explicit: each `ContentDialog` must use the correct `XamlRoot`, requested theme, button semantics, cancellation path, and async lifetime. Do not move a dialog to a static/global owner.
8. Update `MIGRATION_FILE_AUDIT.md` for every completed view with source file/method, C++ implementation, user entry point, localization, persistence, and remaining runtime checks.

## Recommended batches

### Batch A — reusable dialog foundation

Create XAML-backed dialogs for local/account device rename, port-mapping rule editing, and destructive confirmations. Add only the IDL and project entries required by those real runtime classes. Keep field validation in the existing owner until a ViewModel change is part of the same batch.

### Batch B — list and picker templates

Move the extended-display choices and Remote Home active-session rows into XAML templates. Preserve progress, cancellation, per-item actions, and empty states. Convert settings collections only where the choices are static; capability-dependent options remain driven by current host data.

### Batch C — remote-session configuration dialogs

Move virtual-display settings and other stable dialog layouts from `RemoteSessionWindow.xaml.cpp` into XAML. Keep media, native renderer, display topology, keyboard hook, pointer, and window-management logic in their existing domain files.

### Batch D — screen-by-screen visual parity

Compare the local C# baseline and C++ XAML for Main Window/navigation, Remote Home, Remote Connect, Peer Device, Account, LAN Devices, Quick Launch, Settings, File Transfer, Port Mapping, Touch Layouts, Remote Session, and Shell Assistance. Record each comparison by region: title/header, spacing, widths/minimum sizes, responsive layout, selection/hover/disabled states, loading/empty/error states, keyboard/focus behavior, animations, icons, `x:Uid`, and light/dark/system theme behavior.

### Batch E — code-behind reduction and audit closeout

After each view's controls and state are bound, split large remaining C++ files only along stable behavior boundaries (for example audio, display settings, keyboard hooks, or terminal lifetime). Keep generated XAML connector methods and required event handlers intact. Re-run the per-file crosswalk and resolve every `partial`, `missing`, or `candidate` entry before calling the UI migration complete.

### Quick Launch transition extraction plan

The legacy wizard already uses the same 260 ms horizontal slide, 210 ms opacity fade, exponential slide ease, cubic fade ease, and separate page/stage transitions. The C++ page currently creates those animation objects dynamically so it can switch among the main page and three stage panels, choose forward/backward offsets, stop an in-flight transition, and ignore stale completion callbacks.

Move the animation definitions into named XAML `Storyboard` resources with explicit targets for the page enter/exit pair and each wizard-stage transition direction. Keep a thin page adapter that selects the resource from `(transition kind, source step, destination step)`, sets visibility/input state, stops the previous storyboard, and retains the generation check before finalizing transforms. Do not let a storyboard completion callback capture an unowned page or an obsolete target. Verify repeated `Begin`/`Stop` behavior for a resource in the current WinUI version before sharing one resource instance; if reuse is not supported, use separate XAML storyboard instances per direction.

Acceptance: C++ no longer constructs `Storyboard`, `DoubleAnimation`, `ExponentialEase`, or `CubicEase`; the slide distance, duration, easing, and targets are inspectable in XAML; opening, closing, back/next navigation, rapid repeated step changes, and page destruction preserve the current generation and cleanup behavior. Runtime verification is pending because the local Visual Studio toolchain is unavailable.

### Account device management parity plan

The legacy `AccountPage.SecurityAndDevices.cs::LoadDevicesTabAsync` and `RenderDevicesList` build a dedicated management page: a device-count/capacity label, 100 devices per page, previous/next controls, and a `SettingsRowCard` per device with remote-power, rename, and remove actions. The current C++ `AccountDevicesPane` is a shared selection panel used by both Account and Remote Connect, and its `RemoteConnectViewModel.SelectedAccountDevice` also drives the remote connection target. Reusing that selection for row actions would couple the management page to connection state.

Split Account management into a dedicated `AccountDeviceManagementViewModel` and `AccountDeviceEntry`, hosted by a management-specific XAML control used only on AccountPage. Keep the existing AccountDevicesPane and RemoteConnectViewModel as the remote connection picker. The page ViewModel should own the current page entries, offset, total/capacity text, loading/error state, and next/previous availability. The current `AccountService::GetDevicesPage(int)` returns raw `AccountApiResult`; `RefreshDevices()` aggregates offset pages into the shared cache, and the existing `AccountDevicesListData` fields are not currently used. Have `AccountService` expose a typed page result using `Devices`, `MaxDevices`, `NextOffset`, and `TotalDevices` so App does not parse endpoint JSON or duplicate account transport logic. Keep `RefreshDevices()` aggregation for other account-device consumers.

The XAML item template should use `SettingsRowCard.ActionContent` for the legacy inline actions. Keep the old eligibility rules: only non-local computer devices with remote power enabled show power controls; offline devices show Wake and require a valid WOL target plus a complete profile; online devices show Restart and Shutdown; host streaming disables mutation actions. Rename should reuse the existing XAML rename form and account authorization. Remove should remain immediate, as it was in C#, then update hidden sidebar IDs, refresh navigation, report the result, and reload the current page. Remote-power actions should pass the selected page record to the existing helper and refresh the same page afterward.

Use one typed action request carrying both action and device ID from the page ViewModel to App; do not encode command and identity in a delimited string or mutate RemoteConnectViewModel selection as an action side effect. Acceptance requires exact 100-item paging/count behavior, action visibility/enabled rules, loading/error recovery, removal/rename/power refresh, and independent Remote Connect selection. This is a planned extraction; no implementation or runtime verification is claimed for these remaining behaviors.

## Acceptance checklist

- No fixed dialog or repeated-row visual tree remains hand-built in App orchestration when it can be represented by a XAML view/template.
- Each migrated view retains its user entry point, event behavior, validation, cancellation, persistence, localization, accessibility, and keyboard/focus behavior.
- XAML resource keys match both locale files; no string is replaced with a hard-coded fallback as part of extraction.
- Theme preference refreshes every open app-owned window; `System` remains `ElementTheme::Default` so Windows can follow later system changes.
- File audit records static comparison separately from build and runtime verification.
- Build and runtime review is performed after the local Visual Studio toolchain is repaired; this worktree has not been compiled as requested.
