import 'dart:convert';
import 'dart:io';

import '../../core/models/device_identity.dart';

/// Persistent state of the Linux host UI.
///
/// The device identity lives in `~/.config/osmium-linux-host/identity.txt` —
/// the exact file the daemon (`linux/engine/LinuxDaemon.cpp`) reads and
/// writes, in the exact two-line format `deviceId\ndeviceSecret\n`. The file
/// is the single source of truth for the 9-digit device code, so the UI and
/// the daemon share one identity and never fight over it: whoever registers
/// first seeds the file, the other adopts it on load, and a server-side
/// deviceId reassignment is persisted by whoever received it (mirroring the
/// daemon's `SaveIdentity` right after registration).
///
/// UI-only settings (device name, start-minimized-to-tray) live next to it in
/// `ui_settings.json`; they do not touch the daemon's own options.
class LinuxHostStore {
  LinuxHostStore({String? configDir}) : configDir = configDir ?? _defaultDir();

  final String configDir;

  static String _defaultDir() {
    final home = Platform.environment['HOME'] ?? '.';
    return '$home/.config/osmium-linux-host';
  }

  String get identityPath => '$configDir/identity.txt';
  String get uiSettingsPath => '$configDir/ui_settings.json';
  String get logPath => '$configDir/host_ui.log';

  /// Returns the persisted `deviceId\ndeviceSecret` pair, or null when the
  /// file is missing or malformed. Mirrors the daemon's `LoadIdentity`.
  ({String deviceId, String deviceSecret})? loadIdentity() {
    final file = File(identityPath);
    if (!file.existsSync()) return null;
    try {
      final lines = file.readAsLinesSync();
      if (lines.length < 2) return null;
      final id = DeviceIdentity.normalizeDeviceId(lines[0].trim());
      final secret = lines[1].trim();
      if (id.isEmpty || secret.isEmpty) return null;
      return (deviceId: id, deviceSecret: secret);
    } catch (_) {
      return null;
    }
  }

  /// Writes the identity pair with the daemon's `SaveIdentity` semantics:
  /// `mkdir` the directory with mode 0700 and truncate the file to
  /// `deviceId\ndeviceSecret\n`.
  Future<void> saveIdentity(String deviceId, String deviceSecret) async {
    final dir = Directory(configDir);
    if (!dir.existsSync()) {
      dir.createSync(recursive: true);
      // dart:io has no chmod; match the daemon's 0700 via coreutils.
      try {
        await Process.run('chmod', ['700', configDir]);
      } catch (_) {
        // Best effort only; the file itself still gets written below.
      }
    }
    final file = File(identityPath);
    await file.writeAsString('$deviceId\n$deviceSecret\n', flush: true);
    try {
      await Process.run('chmod', ['600', identityPath]);
    } catch (_) {
      // Best effort only.
    }
  }

  /// UI-only settings; unknown/corrupt JSON falls back to defaults.
  UiHostSettings loadUiSettings() {
    final file = File(uiSettingsPath);
    if (!file.existsSync()) return const UiHostSettings();
    try {
      final map = jsonDecode(file.readAsStringSync()) as Map<String, dynamic>;
      return UiHostSettings.fromJson(map);
    } catch (_) {
      return const UiHostSettings();
    }
  }

  Future<void> saveUiSettings(UiHostSettings settings) async {
    final dir = Directory(configDir);
    if (!dir.existsSync()) dir.createSync(recursive: true);
    await File(uiSettingsPath).writeAsString(
      const JsonEncoder.withIndent('  ').convert(settings.toJson()),
      flush: true,
    );
  }
}

/// Host settings: device display name, the start-minimized-to-tray switch
/// (the tray itself is a Stage 2 stub) and the video/session preferences that
/// mirror the Windows OsmiumSettings host fields. Video values of 0 / 'auto'
/// mean "engine default", so the daemon behaves exactly as before when unset.
class UiHostSettings {
  const UiHostSettings({
    this.deviceName = defaultDeviceName,
    this.startMinimizedToTray = false,
    this.maxFps = 0,
    this.maxBitrateKbps = 0,
    this.codec = 'auto',
    this.encoder = 'auto',
    this.displayIndex = 0,
    this.audioMuted = false,
    this.hideCursor = false,
    this.allowInput = true,
    this.sharedClipboard = true,
    this.sharedClipboardImages = true,
    this.fixedAccessCode = '',
    this.signalingOverride = '',
    this.relayOnly = false,
    this.theme = 'system',
    this.showOsd = true,
    this.windowMode = 'windowed',
    this.gamepadSwapFaces = false,
    this.gamepadSwapTriggers = false,
    this.gamepadDeadzone = 0,
    this.requireApproval = false,
    this.approvalTimeoutSec = 60,
    this.micPlayback = false,
    this.privacyScreen = false,
    this.fileTransfer = false,
    this.hdr = false,
    this.yuv444 = false,
    this.conservativeNat = false,
    this.bypassLocalProxy = false,
    this.audioChannels = 2,
    this.language = 'zh',
  });

  /// Same default as the daemon's `--name`.
  static const defaultDeviceName = 'Osmium Linux Host';

  final String deviceName;
  final bool startMinimizedToTray;

  // ---- video/session (Windows RemoteSessionProfile / OsmiumSettings parity) ----
  final int maxFps; // 0 = engine default
  final int maxBitrateKbps; // 0 = engine default
  final String codec; // auto | h264 | hevc | av1
  final String encoder; // auto | hardware | software
  final int displayIndex; // 0 = primary
  final bool audioMuted; // daemon --no-audio
  final bool hideCursor; // daemon --no-cursor
  // ---- access / security / audio / clipboard (Windows host rows) ----
  final bool allowInput; // false -> --view-only (Host_RowInput)
  final bool sharedClipboard; // false -> --no-clipboard (Session_SharedClipboardHeader)
  final bool sharedClipboardImages; // sync clipboard images alongside text
  final String fixedAccessCode; // --fixed-code (Host_RowFixedSwitch/Box)
  final String signalingOverride; // --signaling (Set_SignalingServer)
  final bool relayOnly; // --relay-only (Set_RelayOnly)
  // ---- UI (Set_Theme / Set_PerfOverlay) ----
  final String theme; // system | light | dark
  final bool showOsd; // performance/status OSD overlay
  final String windowMode; // windowed | maximized | fullscreen | borderless
  // ---- gamepad quick settings (Windows gamepad mapping) ----
  final bool gamepadSwapFaces; // --gamepad-swap-faces
  final bool gamepadSwapTriggers; // --gamepad-swap-triggers
  final int gamepadDeadzone; // --gamepad-deadzone 0..40
  // ---- access approval (Windows RequireApprovalDialog) ----
  final bool requireApproval; // --require-approval
  final int approvalTimeoutSec; // --approval-timeout 5..600
  final bool micPlayback; // --mic-playback (Windows VirtualMic)
  final bool privacyScreen; // --privacy-screen (Windows privacy cover)
  final bool fileTransfer; // --file-transfer (Windows HostAllowFileTransfer)
  final bool hdr; // --hdr (Windows Set_Hdr, 10-bit)
  final bool yuv444; // --yuv444 (Windows Set_Yuv444)
  final bool conservativeNat; // --conservative-nat (Windows ConservativeNatPunch)
  final bool bypassLocalProxy; // --bypass-local-proxy (Windows BypassLocalProxy)
  final int audioChannels; // 1 = mono, 2 = stereo (Windows AudioChannelConfig)
  final String language; // zh | en (Windows Set_Language)

  factory UiHostSettings.fromJson(Map<String, dynamic> json) {
    final name = (json['deviceName'] ?? '').toString().trim();
    int asInt(Object? v, int fallback) => v is int ? v : int.tryParse('$v') ?? fallback;
    String asChoice(Object? v, List<String> allowed, String fallback) {
      final s = (v ?? '').toString().trim().toLowerCase();
      return allowed.contains(s) ? s : fallback;
    }

    return UiHostSettings(
      deviceName: name.isEmpty ? defaultDeviceName : name,
      startMinimizedToTray: json['startMinimizedToTray'] == true,
      maxFps: asInt(json['maxFps'], 0),
      maxBitrateKbps: asInt(json['maxBitrateKbps'], 0),
      codec: asChoice(json['codec'], const ['auto', 'h264', 'hevc', 'av1'], 'auto'),
      encoder: asChoice(json['encoder'], const ['auto', 'hardware', 'software'], 'auto'),
      displayIndex: asInt(json['displayIndex'], 0),
      audioMuted: json['audioMuted'] == true,
      hideCursor: json['hideCursor'] == true,
      allowInput: json['allowInput'] != false,
      sharedClipboard: json['sharedClipboard'] != false,
      sharedClipboardImages: json['sharedClipboardImages'] != false,
      fixedAccessCode: (json['fixedAccessCode'] ?? '').toString().trim(),
      signalingOverride: (json['signalingOverride'] ?? '').toString().trim(),
      relayOnly: json['relayOnly'] == true,
      theme: asChoice(json['theme'], const ['system', 'light', 'dark'], 'system'),
      showOsd: json['showOsd'] != false,
      windowMode: asChoice(json['windowMode'],
          const ['windowed', 'maximized', 'fullscreen', 'borderless'], 'windowed'),
      gamepadSwapFaces: json['gamepadSwapFaces'] == true,
      gamepadSwapTriggers: json['gamepadSwapTriggers'] == true,
      gamepadDeadzone: asInt(json['gamepadDeadzone'], 0),
      requireApproval: json['requireApproval'] == true,
      approvalTimeoutSec: asInt(json['approvalTimeoutSec'], 60),
      micPlayback: json['micPlayback'] == true,
      privacyScreen: json['privacyScreen'] == true,
      fileTransfer: json['fileTransfer'] == true,
      hdr: json['hdr'] == true,
      yuv444: json['yuv444'] == true,
      conservativeNat: json['conservativeNat'] == true,
      bypassLocalProxy: json['bypassLocalProxy'] == true,
      audioChannels: asInt(json['audioChannels'], 2),
      language: asChoice(json['language'], const ['zh', 'en'], 'zh'),
    );
  }

  Map<String, dynamic> toJson() => {
    'deviceName': deviceName,
    'startMinimizedToTray': startMinimizedToTray,
    'maxFps': maxFps,
    'maxBitrateKbps': maxBitrateKbps,
    'codec': codec,
    'encoder': encoder,
    'displayIndex': displayIndex,
    'audioMuted': audioMuted,
    'hideCursor': hideCursor,
    'allowInput': allowInput,
    'sharedClipboard': sharedClipboard,
    'sharedClipboardImages': sharedClipboardImages,
    'fixedAccessCode': fixedAccessCode,
    'signalingOverride': signalingOverride,
    'relayOnly': relayOnly,
    'theme': theme,
    'showOsd': showOsd,
    'windowMode': windowMode,
    'gamepadSwapFaces': gamepadSwapFaces,
    'gamepadSwapTriggers': gamepadSwapTriggers,
    'gamepadDeadzone': gamepadDeadzone,
    'requireApproval': requireApproval,
    'approvalTimeoutSec': approvalTimeoutSec,
    'micPlayback': micPlayback,
    'privacyScreen': privacyScreen,
    'fileTransfer': fileTransfer,
    'hdr': hdr,
    'yuv444': yuv444,
    'conservativeNat': conservativeNat,
    'bypassLocalProxy': bypassLocalProxy,
    'audioChannels': audioChannels,
    'language': language,
  };

  UiHostSettings copyWith({
    String? deviceName,
    bool? startMinimizedToTray,
    int? maxFps,
    int? maxBitrateKbps,
    String? codec,
    String? encoder,
    int? displayIndex,
    bool? audioMuted,
    bool? hideCursor,
    bool? allowInput,
    bool? sharedClipboard,
    bool? sharedClipboardImages,
    String? fixedAccessCode,
    String? signalingOverride,
    bool? relayOnly,
    String? theme,
    bool? showOsd,
    String? windowMode,
    bool? gamepadSwapFaces,
    bool? gamepadSwapTriggers,
    int? gamepadDeadzone,
    bool? requireApproval,
    int? approvalTimeoutSec,
    bool? micPlayback,
    bool? privacyScreen,
    bool? fileTransfer,
    bool? hdr,
    bool? yuv444,
    bool? conservativeNat,
    bool? bypassLocalProxy,
    int? audioChannels,
    String? language,
  }) {
    return UiHostSettings(
      deviceName: deviceName ?? this.deviceName,
      startMinimizedToTray: startMinimizedToTray ?? this.startMinimizedToTray,
      maxFps: maxFps ?? this.maxFps,
      maxBitrateKbps: maxBitrateKbps ?? this.maxBitrateKbps,
      codec: codec ?? this.codec,
      encoder: encoder ?? this.encoder,
      displayIndex: displayIndex ?? this.displayIndex,
      audioMuted: audioMuted ?? this.audioMuted,
      hideCursor: hideCursor ?? this.hideCursor,
      allowInput: allowInput ?? this.allowInput,
      sharedClipboard: sharedClipboard ?? this.sharedClipboard,
      sharedClipboardImages:
          sharedClipboardImages ?? this.sharedClipboardImages,
      fixedAccessCode: fixedAccessCode ?? this.fixedAccessCode,
      signalingOverride: signalingOverride ?? this.signalingOverride,
      relayOnly: relayOnly ?? this.relayOnly,
      theme: theme ?? this.theme,
      showOsd: showOsd ?? this.showOsd,
      windowMode: windowMode ?? this.windowMode,
      gamepadSwapFaces: gamepadSwapFaces ?? this.gamepadSwapFaces,
      gamepadSwapTriggers: gamepadSwapTriggers ?? this.gamepadSwapTriggers,
      gamepadDeadzone: gamepadDeadzone ?? this.gamepadDeadzone,
      requireApproval: requireApproval ?? this.requireApproval,
      approvalTimeoutSec: approvalTimeoutSec ?? this.approvalTimeoutSec,
      micPlayback: micPlayback ?? this.micPlayback,
      privacyScreen: privacyScreen ?? this.privacyScreen,
      fileTransfer: fileTransfer ?? this.fileTransfer,
      hdr: hdr ?? this.hdr,
      yuv444: yuv444 ?? this.yuv444,
      conservativeNat: conservativeNat ?? this.conservativeNat,
      bypassLocalProxy: bypassLocalProxy ?? this.bypassLocalProxy,
      audioChannels: audioChannels ?? this.audioChannels,
      language: language ?? this.language,
    );
  }

  /// The daemon CLI flags that realise these video preferences. Empty parts
  /// are omitted so unset fields keep the engine defaults.
  List<String> get daemonVideoArgs {
    final args = <String>[];
    if (displayIndex > 0) args.addAll(['--display', '$displayIndex']);
    if (maxFps > 0) args.addAll(['--max-fps', '$maxFps']);
    if (maxBitrateKbps > 0) args.addAll(['--max-bitrate', '$maxBitrateKbps']);
    if (codec != 'auto') args.addAll(['--codec', codec]);
    if (encoder != 'auto') args.addAll(['--encoder', encoder]);
    if (audioMuted) args.add('--no-audio');
    if (hideCursor) args.add('--no-cursor');
    if (!allowInput) args.add('--view-only');
    if (!sharedClipboard) args.add('--no-clipboard');
    if (fixedAccessCode.isNotEmpty) args.addAll(['--fixed-code', fixedAccessCode]);
    if (signalingOverride.isNotEmpty) {
      args.addAll(['--signaling', signalingOverride]);
    }
    if (relayOnly) args.add('--relay-only');
    if (gamepadSwapFaces) args.add('--gamepad-swap-faces');
    if (gamepadSwapTriggers) args.add('--gamepad-swap-triggers');
    if (gamepadDeadzone > 0) args.addAll(['--gamepad-deadzone', '$gamepadDeadzone']);
    if (micPlayback) args.add('--mic-playback');
    if (privacyScreen) args.add('--privacy-screen');
    if (fileTransfer) args.add('--file-transfer');
    if (hdr) args.add('--hdr');
    if (yuv444) args.add('--yuv444');
    if (conservativeNat) args.add('--conservative-nat');
    if (bypassLocalProxy) args.add('--bypass-local-proxy');
    if (audioChannels != 2) args.addAll(['--audio-channels', '$audioChannels']);
    if (requireApproval) {
      args.add('--require-approval');
      args.addAll(['--approval-timeout', '$approvalTimeoutSec']);
    }
    return args;
  }
}
