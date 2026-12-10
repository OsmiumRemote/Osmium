import 'dart:convert';

import 'package:shared_preferences/shared_preferences.dart';

import 'package:osmium_mobile/core/constants/osmium_strings.dart';
import 'package:osmium_mobile/core/models/touch_key_layout.dart';
import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';

/// Persists the virtual touch button layouts (#11).
///
/// Layouts live next to the settings but in their own key: they are a list of
/// presets, not a flat setting, and they are shared by every session.
class TouchLayoutStore {
  static const _kLayouts = 'osmium_touch_layouts_v1';
  static const maxConfigBytes =
      TouchLayoutPreset.maxSaved * TouchLayoutPreset.maxBytes + 64 * 1024;

  static String accountStorageScope(String baseUrl, String userId) =>
      jsonEncode([baseUrl, userId]);

  String _storageKey(String? accountScope) => accountScope == null
      ? _kLayouts
      : '$_kLayouts.${base64Url.encode(utf8.encode(accountScope))}';

  SharedPreferences? _prefs;

  Future<SharedPreferences> _ensurePrefs() async {
    return _prefs ??= await SharedPreferences.getInstance();
  }

  /// The stored presets, the active one, and whether the buttons are drawn.
  /// The buttons are opt-in: a fresh install must not cover the remote picture.
  Future<
    ({
      List<TouchLayoutPreset> presets,
      String activeId,
      bool enabled,
      bool gameMode,
    })
  >
  load({String? accountScope, bool refresh = false}) async {
    final prefs = await _ensurePrefs();
    if (refresh) await prefs.reload();
    final raw = prefs.getString(_storageKey(accountScope));
    if (raw == null || raw.isEmpty) return _defaults();
    try {
      final config = TouchLayoutConfig.decode(raw);
      // Ensure built-in presets are always present, even in configs saved
      // before they were added (e.g. an existing install upgrading).
      final presets = List<TouchLayoutPreset>.of(config.presets);
      for (final builtIn in defaultTouchLayoutPresets()) {
        final idx = presets.indexWhere((p) => p.id == builtIn.id);
        if (idx < 0) {
          presets.add(builtIn);
        } else {
          // Keep the shipped definition authoritative for built-ins.
          presets[idx] = builtIn;
        }
      }
      return (
        presets: presets,
        activeId: config.activeId,
        enabled: config.enabled,
        gameMode: config.gameMode,
      );
    } catch (_) {
      return _defaults();
    }
  }

  ({
    List<TouchLayoutPreset> presets,
    String activeId,
    bool enabled,
    bool gameMode,
  })
  _defaults() => (
    presets: defaultTouchLayoutPresets(),
    activeId: defaultTouchLayoutId,
    enabled: false,
    gameMode: true,
  );

  Future<void> save(
    List<TouchLayoutPreset> presets,
    String activeId, {
    required bool enabled,
    required bool gameMode,
    String? accountScope,
  }) async {
    final prefs = await _ensurePrefs();
    final config = TouchLayoutConfig(
      presets: presets,
      activeId: activeId,
      enabled: enabled,
      gameMode: gameMode,
    );
    try {
      if (!await prefs.setString(_storageKey(accountScope), config.encode())) {
        throw StateError('Could not save touch layouts');
      }
    } catch (_) {
      await prefs.reload();
      rethrow;
    }
  }

  Future<void> changeExistingPreset(
    String id,
    TouchLayoutPreset? replacement, {
    String? accountScope,
  }) async {
    final config = await load(accountScope: accountScope);
    final index = config.presets.indexWhere(
      (preset) => preset.id == id && !preset.builtIn,
    );
    if (index < 0) return;
    final presets = [...config.presets];
    if (replacement == null) {
      presets.removeAt(index);
    } else {
      presets[index] = replacement;
    }
    final activeId = replacement == null && config.activeId == id
        ? defaultTouchLayoutId
        : config.activeId;
    await save(
      presets,
      activeId,
      enabled: config.enabled,
      gameMode: config.gameMode,
      accountScope: accountScope,
    );
  }
}

/// Portable representation of the whole touch layout setup.
///
/// The same format is used for the on-device SharedPreferences entry and for
/// files exported from / imported into the layout editor, so a backup can be
/// restored on another device.
class TouchLayoutConfig {
  const TouchLayoutConfig({
    required this.presets,
    required this.activeId,
    required this.enabled,
    required this.gameMode,
  });

  final List<TouchLayoutPreset> presets;
  final String activeId;
  final bool enabled;
  final bool gameMode;

  static const int formatVersion = 1;

  static const String _errNotObject = 'Config is not a JSON object';
  static const String _errVersion = 'Unsupported config version';
  static const String _errNoPresets = 'Config has no valid presets';

  Map<String, dynamic> toJson() => {
    'version': formatVersion,
    'active': activeId,
    'enabled': enabled,
    'gameMode': gameMode,
    'presets': presets.map((p) => p.toJson()).toList(),
  };

  String encode() => jsonEncode(toJson());

  /// Parses a config saved by this app or supplied by the user.
  ///
  /// External files are untrusted: cap sizes, drop malformed entries and fall
  /// back to the first preset when the active id does not exist. Throws
  /// [FormatException] only when the file cannot be used at all.
  static TouchLayoutConfig decode(String raw) {
    if (utf8.encode(raw).length > TouchLayoutStore.maxConfigBytes) {
      throw const FormatException('Touch layout file is too large');
    }
    final decoded = jsonDecode(raw);
    if (decoded is! Map) throw const FormatException(_errNotObject);
    final map = Map<String, dynamic>.from(decoded);

    final version = (map['version'] as num?)?.toInt() ?? 1;
    if (version < 1 || version > formatVersion) {
      throw const FormatException(_errVersion);
    }

    final rawPresets = map['presets'];
    if (rawPresets is! List) {
      throw const FormatException(_errNoPresets);
    }
    final presets = <TouchLayoutPreset>[];
    final ids = <String>{};
    var saved = 0;
    for (final item in rawPresets.take(
      TouchLayoutPreset.maxSaved + defaultTouchLayoutPresets().length,
    )) {
      if (item is! Map) continue;
      final preset = TouchLayoutPreset.fromJson(
        Map<String, dynamic>.from(item),
      );
      if (preset.id.isEmpty || preset.name.isEmpty || !ids.add(preset.id)) {
        continue;
      }
      final builtIn =
          preset.id == defaultTouchLayoutId || preset.id == vrchatTouchLayoutId;
      if (!builtIn && saved >= TouchLayoutPreset.maxSaved) continue;
      if (!builtIn) saved++;
      presets.add(
        preset.copyWith(
          name: _clip(preset.name, TouchLayoutPreset.maxNameLength),
          builtIn: builtIn,
          buttons: [
            for (final button in preset.buttons.take(
              TouchLayoutPreset.maxButtons,
            ))
              button.copyWith(
                label: _clip(button.label, TouchButtonSpec.maxLabelLength),
              ),
          ],
        ),
      );
    }
    if (presets.isEmpty) throw const FormatException(_errNoPresets);

    var activeId = (map['active'] ?? '').toString();
    if (!presets.any((p) => p.id == activeId)) activeId = presets.first.id;

    return TouchLayoutConfig(
      presets: presets,
      activeId: activeId,
      enabled: map['enabled'] == true,
      gameMode: map['gameMode'] == true,
    );
  }

  static String _clip(String value, int max) =>
      value.length > max ? value.substring(0, max) : value;
}

/// Id of the preset that ships with the app.
const String defaultTouchLayoutId = 'default';
const String vrchatTouchLayoutId = 'vrchat';

/// The starter layout: a stick plus a few common keys.
List<TouchLayoutPreset> defaultTouchLayoutPresets() => [
  TouchLayoutPreset(
    id: defaultTouchLayoutId,
    name: OsmiumStrings.defaultPreset,
    builtIn: true,
    buttons: [
      TouchButtonSpec(
        id: 'default-stick',
        label: OsmiumStrings.joystick,
        action: TouchButtonAction.joystick,
        stickLabels: touchStickPalette,
        x: 0.18,
        y: 0.75,
        size: 0.26,
      ),
      TouchButtonSpec(
        id: 'default-esc',
        label: 'Esc',
        action: TouchButtonAction.key,
        keyLabel: 'Esc',
        x: 0.12,
        y: 0.18,
        size: 0.11,
      ),
      const TouchButtonSpec(
        id: 'default-ctrl-c',
        label: 'Ctrl+C',
        action: TouchButtonAction.combo,
        comboLabels: ['Ctrl', 'C'],
        x: 0.25,
        y: 0.18,
        size: 0.12,
      ),
      TouchButtonSpec(
        id: 'default-aim',
        label: OsmiumStrings.shortMouseLeft,
        action: TouchButtonAction.mouse,
        mouseButton: 1,
        aimDrag: true,
        x: 0.88,
        y: 0.61,
        size: 0.17,
      ),
      TouchButtonSpec(
        id: 'default-secondary',
        label: OsmiumStrings.shortMouseRight,
        action: TouchButtonAction.mouse,
        mouseButton: 3,
        aimDrag: true,
        x: 0.80,
        y: 0.44,
        size: 0.13,
      ),
      const TouchButtonSpec(
        id: 'default-interact',
        label: 'E',
        action: TouchButtonAction.key,
        keyLabel: 'E',
        x: 0.92,
        y: 0.34,
        size: 0.11,
      ),
      const TouchButtonSpec(
        id: 'default-reload',
        label: 'R',
        action: TouchButtonAction.key,
        keyLabel: 'R',
        x: 0.77,
        y: 0.71,
        size: 0.11,
      ),
      const TouchButtonSpec(
        id: 'default-jump',
        label: 'Space',
        action: TouchButtonAction.key,
        keyLabel: 'Space',
        x: 0.87,
        y: 0.88,
        size: 0.14,
      ),
    ],
  ),
  _vrchatPreset(),
];

TouchLayoutPreset _vrchatPreset() {
  TouchButtonSpec key(
    String id,
    String label,
    String keyLabel,
    double x,
    double y, [
    double size = 0.11,
  ]) => TouchButtonSpec(
    id: 'vr-$id',
    label: label,
    action: TouchButtonAction.key,
    keyLabel: keyLabel,
    x: x,
    y: y,
    size: size,
  );
  return TouchLayoutPreset(
    id: vrchatTouchLayoutId,
    name: OsmiumStrings.vrchatPreset,
    builtIn: true,
    buttons: [
      // Left: movement stick only.
      TouchButtonSpec(
        id: 'vr-move',
        label: OsmiumStrings.joystick,
        action: TouchButtonAction.joystick,
        stickLabels: touchStickPalette,
        sprintShift: true,
        x: 0.11,
        y: 0.78,
        size: 0.30,
      ),
      // Right edge column, below the top-right safety menu.
      key('chatbubble', OsmiumI18n.current.chat, 'Y', 0.93, 0.38, 0.10),
      key('radial', OsmiumI18n.current.radial, 'R', 0.93, 0.53, 0.10),
      key('mic', OsmiumI18n.current.mic, 'V', 0.93, 0.68, 0.10),
      // Top row: menu first, then third-person toggle.
      key('menu', OsmiumI18n.current.menu, 'Esc', 0.35, 0.10, 0.10),
      key(
        'thirdperson',
        OsmiumI18n.current.thirdPerson,
        'F5',
        0.50,
        0.10,
        0.10,
      ),
      // Bottom row: movement, left to right.
      key('crouch', OsmiumI18n.current.crouch, 'C', 0.38, 0.93, 0.10),
      key('prone', OsmiumI18n.current.prone, 'Z', 0.52, 0.93, 0.10),
      key('jump', OsmiumI18n.current.jump, 'Space', 0.66, 0.93, 0.11),
    ],
  );
}
