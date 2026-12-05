import '../constants/osmium_constants.dart';
import '../constants/osmium_strings.dart';

/// What a virtual on-screen button does when it is used (#11).
enum TouchButtonAction {
  /// A single key, e.g. "F" or "Space".
  key,

  /// A key combination, e.g. Ctrl+C.
  combo,

  /// A mouse button: 1 = left, 2 = middle, 3 = right.
  mouse,

  /// A virtual stick mapped to up to four direction keys, e.g. WASD.
  joystick,
}

/// One virtual button of a touch layout.
class TouchButtonSpec {
  const TouchButtonSpec({
    required this.id,
    required this.label,
    required this.action,
    this.keyLabel = '',
    this.comboLabels = const <String>[],
    this.mouseButton = 0,
    this.stickLabels = const <String>[],
    this.sprintShift = false,
    this.stickAsWheel = false,
    this.x = 0.5,
    this.y = 0.85,
    this.size = 0.12,
    this.opacity = 0.85,
  });

  /// Stable id, so a button keeps its identity while it is edited.
  final String id;

  /// Text drawn on the button.
  final String label;
  final TouchButtonAction action;

  /// Key label for [TouchButtonAction.key].
  final String keyLabel;

  /// Ordered key labels for [TouchButtonAction.combo]; modifiers come first.
  final List<String> comboLabels;

  /// Mouse button id for [TouchButtonAction.mouse].
  final int mouseButton;

  /// Direction labels for [TouchButtonAction.joystick]: up, left, down, right.
  final List<String> stickLabels;

  /// Joystick only: hold Shift while any direction is pushed (sprint).
  final bool sprintShift;

  /// Joystick only: hold the middle mouse button while steering.
  final bool stickAsWheel;

  /// Normalized position inside the picture area.
  final double x;
  final double y;

  /// Normalized diameter of the button.
  final double size;

  /// Opacity of the button, 0.2 .. 1.
  final double opacity;

  TouchButtonSpec copyWith({
    String? id,
    String? label,
    TouchButtonAction? action,
    String? keyLabel,
    List<String>? comboLabels,
    int? mouseButton,
    List<String>? stickLabels,
    bool? sprintShift,
    bool? stickAsWheel,
    double? x,
    double? y,
    double? size,
    double? opacity,
  }) {
    return TouchButtonSpec(
      id: id ?? this.id,
      label: label ?? this.label,
      action: action ?? this.action,
      keyLabel: keyLabel ?? this.keyLabel,
      comboLabels: comboLabels ?? this.comboLabels,
      mouseButton: mouseButton ?? this.mouseButton,
      stickLabels: stickLabels ?? this.stickLabels,
      sprintShift: sprintShift ?? this.sprintShift,
      stickAsWheel: stickAsWheel ?? this.stickAsWheel,
      x: x ?? this.x,
      y: y ?? this.y,
      size: size ?? this.size,
      opacity: opacity ?? this.opacity,
    );
  }

  Map<String, dynamic> toJson() => {
    'id': id,
    'label': label,
    'action': action.index,
    'keyLabel': keyLabel,
    'comboLabels': comboLabels,
    'mouseButton': mouseButton,
    'stickLabels': stickLabels,
    'sprintShift': sprintShift,
    'stickAsWheel': stickAsWheel,
    'x': x,
    'y': y,
    'size': size,
    'opacity': opacity,
  };

  factory TouchButtonSpec.fromJson(Map<String, dynamic> json) {
    final actionIndex = (json['action'] as num?)?.toInt() ?? 0;
    return TouchButtonSpec(
      id: (json['id'] ?? '').toString(),
      label: (json['label'] ?? '').toString(),
      action: actionIndex >= 0 && actionIndex < TouchButtonAction.values.length
          ? TouchButtonAction.values[actionIndex]
          : TouchButtonAction.key,
      keyLabel: (json['keyLabel'] ?? '').toString(),
      comboLabels: _stringList(json['comboLabels']),
      mouseButton: (json['mouseButton'] as num?)?.toInt() ?? 0,
      stickLabels: _stringList(json['stickLabels']),
      sprintShift: json['sprintShift'] == true,
      stickAsWheel: json['stickAsWheel'] == true,
      x: ((json['x'] as num?)?.toDouble() ?? 0.5).clamp(0.0, 1.0).toDouble(),
      y: ((json['y'] as num?)?.toDouble() ?? 0.85).clamp(0.0, 1.0).toDouble(),
      size: ((json['size'] as num?)?.toDouble() ?? 0.12).clamp(0.04, 0.4).toDouble(),
      opacity: ((json['opacity'] as num?)?.toDouble() ?? 0.85).clamp(0.2, 1.0).toDouble(),
    );
  }

  static List<String> _stringList(dynamic raw) {
    if (raw is! List) return const <String>[];
    return raw.map((e) => e.toString()).toList();
  }
}

/// A named set of virtual buttons the user can switch between.
class TouchLayoutPreset {
  const TouchLayoutPreset({
    required this.id,
    required this.name,
    this.buttons = const <TouchButtonSpec>[],
    this.builtIn = false,
  });

  final String id;
  final String name;
  final List<TouchButtonSpec> buttons;

  /// Built-in presets cannot be deleted; copy them to make an editable one.
  final bool builtIn;

  TouchLayoutPreset copyWith({
    String? id,
    String? name,
    List<TouchButtonSpec>? buttons,
    bool? builtIn,
  }) {
    return TouchLayoutPreset(
      id: id ?? this.id,
      name: name ?? this.name,
      buttons: buttons ?? this.buttons,
      builtIn: builtIn ?? this.builtIn,
    );
  }

  Map<String, dynamic> toJson() => {
    'id': id,
    'name': name,
    'buttons': buttons.map((b) => b.toJson()).toList(),
    'builtIn': builtIn,
  };

  factory TouchLayoutPreset.fromJson(Map<String, dynamic> json) {
    final raw = json['buttons'];
    final buttons = <TouchButtonSpec>[];
    if (raw is List) {
      for (final item in raw) {
        if (item is Map) {
          buttons.add(
            TouchButtonSpec.fromJson(Map<String, dynamic>.from(item)),
          );
        }
      }
    }
    return TouchLayoutPreset(
      id: (json['id'] ?? '').toString(),
      name: (json['name'] ?? '').toString(),
      buttons: buttons,
      builtIn: json['builtIn'] == true,
    );
  }
}

/// Maps a key label to the virtual key the host injector expects.
WinKeySpec? resolveTouchKey(String label) {
  final trimmed = label.trim();
  if (trimmed.isEmpty) return null;
  final named = _namedTouchKeys[trimmed.toLowerCase()];
  if (named != null) return named;
  return WinKeys.byLabel[trimmed];
}

const Map<String, WinKeySpec> _namedTouchKeys = {
  'ctrl': WinKeys.ctrl,
  'control': WinKeys.ctrl,
  'alt': WinKeys.alt,
  'shift': WinKeys.shift,
  'win': WinKeys.lWin,
  'meta': WinKeys.lWin,
  'space': WinKeys.space,
  'esc': WinKeys.esc,
  'escape': WinKeys.esc,
  'enter': WinKeys.enter,
  'return': WinKeys.enter,
  'tab': WinKeys.tab,
  'backspace': WinKeys.backspace,
  'delete': WinKeys.delete,
  'insert': WinKeys.insert,
  'home': WinKeys.home,
  'end': WinKeys.end,
  'pageup': WinKeys.pageUp,
  'pagedown': WinKeys.pageDown,
  'up': WinKeys.arrowUp,
  'down': WinKeys.arrowDown,
  'left': WinKeys.arrowLeft,
  'right': WinKeys.arrowRight,
  'f1': WinKeys.f1,
  'f2': WinKeys.f2,
  'f3': WinKeys.f3,
  'f4': WinKeys.f4,
  'f5': WinKeys.f5,
  'f6': WinKeys.f6,
  'f7': WinKeys.f7,
  'f8': WinKeys.f8,
  'f9': WinKeys.f9,
  'f10': WinKeys.f10,
  'f11': WinKeys.f11,
  'f12': WinKeys.f12,
};

/// Key labels offered by the picker, in reading order.
const List<String> touchKeyPalette = <String>[
  'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M',
  'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
  '0', '1', '2', '3', '4', '5', '6', '7', '8', '9',
  'F1', 'F2', 'F3', 'F4', 'F5', 'F6', 'F7', 'F8', 'F9', 'F10', 'F11', 'F12',
  'Space', 'Esc', 'Enter', 'Tab', 'Backspace', 'Delete',
  'Up', 'Down', 'Left', 'Right',
];

/// Modifier labels that can prefix a combination.
const List<String> touchModifierPalette = <String>[
  'Ctrl',
  'Alt',
  'Shift',
  'Win',
];

/// Default direction labels of a virtual stick.
const List<String> touchStickPalette = <String>['W', 'A', 'S', 'D'];

/// Short description of a button, used by the layout editor.
String describeTouchButton(TouchButtonSpec button) {
  switch (button.action) {
    case TouchButtonAction.key:
      return button.keyLabel.isEmpty ? OsmiumStrings.unbound : button.keyLabel;
    case TouchButtonAction.combo:
      return button.comboLabels.isEmpty
          ? OsmiumStrings.unbound
          : button.comboLabels.join(' + ');
    case TouchButtonAction.mouse:
      switch (button.mouseButton) {
        case 1:
          return OsmiumStrings.mouseLeft;
        case 2:
          return OsmiumStrings.mouseMiddle;
        case 3:
          return OsmiumStrings.mouseRight;
        default:
          return OsmiumStrings.unbound;
      }
    case TouchButtonAction.joystick:
      final dirs = button.stickLabels.isEmpty
          ? OsmiumStrings.joystick
          : button.stickLabels.join(' / ');
      final mods = <String>[
        if (button.sprintShift) 'Shift',
        if (button.stickAsWheel) OsmiumStrings.wheelKey,
      ];
      return mods.isEmpty ? dirs : '$dirs + ${mods.join(' + ')}';
  }
}
