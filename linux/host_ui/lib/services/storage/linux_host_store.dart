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

/// The minimal settings set of Stage 1: device display name and the
/// start-minimized-to-tray switch (the tray itself is a Stage 2 stub).
class UiHostSettings {
  const UiHostSettings({
    this.deviceName = defaultDeviceName,
    this.startMinimizedToTray = false,
  });

  /// Same default as the daemon's `--name`.
  static const defaultDeviceName = 'Osmium Linux Host';

  final String deviceName;
  final bool startMinimizedToTray;

  factory UiHostSettings.fromJson(Map<String, dynamic> json) {
    final name = (json['deviceName'] ?? '').toString().trim();
    return UiHostSettings(
      deviceName: name.isEmpty ? defaultDeviceName : name,
      startMinimizedToTray: json['startMinimizedToTray'] == true,
    );
  }

  Map<String, dynamic> toJson() => {
    'deviceName': deviceName,
    'startMinimizedToTray': startMinimizedToTray,
  };

  UiHostSettings copyWith({String? deviceName, bool? startMinimizedToTray}) {
    return UiHostSettings(
      deviceName: deviceName ?? this.deviceName,
      startMinimizedToTray: startMinimizedToTray ?? this.startMinimizedToTray,
    );
  }
}
