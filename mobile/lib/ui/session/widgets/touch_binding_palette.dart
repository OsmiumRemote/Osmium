import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';

import 'package:osmium_mobile/core/constants/osmium_constants.dart';
import 'package:osmium_mobile/core/constants/osmium_strings.dart';
import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/models/touch_key_layout.dart';

class TouchBinding {
  const TouchBinding({
    required this.action,
    this.keyLabel = '',
    this.comboLabels = const <String>[],
    this.mouseButton = 0,
    this.stickLabels = const <String>[],
  });

  final TouchButtonAction action;
  final String keyLabel;
  final List<String> comboLabels;
  final int mouseButton;
  final List<String> stickLabels;

  String get label {
    switch (action) {
      case TouchButtonAction.key:
        return keyLabel;
      case TouchButtonAction.combo:
        final text = comboLabels.join('+');
        final limit = TouchButtonSpec.maxLabelLength;
        return text.length <= limit ? text : '${text.substring(0, limit - 1)}…';
      case TouchButtonAction.mouse:
        return mouseButton == 1
            ? OsmiumStrings.shortMouseLeft
            : mouseButton == 2
            ? OsmiumStrings.shortMouseMiddle
            : OsmiumStrings.shortMouseRight;
      case TouchButtonAction.joystick:
        return OsmiumStrings.joystick;
      case TouchButtonAction.wheelUp:
        return OsmiumStrings.touchWheelUp;
      case TouchButtonAction.wheelDown:
        return OsmiumStrings.touchWheelDown;
      case TouchButtonAction.toggleVisibility:
        return OsmiumStrings.touchToggleButtons;
    }
  }

  TouchButtonSpec applyTo(TouchButtonSpec button) {
    final isStick = action == TouchButtonAction.joystick;
    final wasStick = button.action == TouchButtonAction.joystick;
    return button.copyWith(
      label: label,
      action: action,
      keyLabel: keyLabel,
      comboLabels: comboLabels,
      mouseButton: mouseButton,
      stickLabels: stickLabels,
      toggle: action.canHold && button.toggle,
      aimDrag: isStick == wasStick ? null : !isStick,
      sprintShift: isStick && button.sprintShift,
      stickAsWheel: isStick && button.stickAsWheel,
      size: isStick && button.size < 0.20 ? 0.20 : button.size,
    );
  }
}

const List<List<String>> _keyboardRows = <List<String>>[
  ['1', '2', '3', '4', '5', '6', '7', '8', '9', '0'],
  ['Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P'],
  ['A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L'],
  ['LShift', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', 'RShift'],
  ['LCtrl', 'RCtrl', 'LAlt', 'RAlt', 'Win', 'RWin', 'Menu'],
  ['F1', 'F2', 'F3', 'F4', 'F5', 'F6'],
  ['F7', 'F8', 'F9', 'F10', 'F11', 'F12'],
  ['Space', 'Esc', 'Enter', 'Tab', 'Backspace', 'CapsLock'],
  ['Insert', 'Delete', 'Home', 'End', 'PageUp', 'PageDown'],
  ['Up', 'Down', 'Left', 'Right', 'PrintScreen', 'Pause'],
  ['`', '-', '=', '[', ']', '\\', ';', "'", ',', '.', '/'],
];

class TouchBindingPalette extends StatefulWidget {
  const TouchBindingPalette({
    super.key,
    required this.onSelected,
    this.initialButton,
  });

  final ValueChanged<TouchBinding> onSelected;
  final TouchButtonSpec? initialButton;

  @override
  State<TouchBindingPalette> createState() => _TouchBindingPaletteState();
}

class _TouchBindingPaletteState extends State<TouchBindingPalette> {
  late final _combo = <WinKeySpec, String>{
    if (widget.initialButton case final button?)
      if (button.action == TouchButtonAction.combo)
        for (final label in button.comboLabels.take(
          TouchButtonSpec.maxComboKeys,
        ))
          ?resolveTouchKey(label): label,
  };

  int get _initialTab => switch (widget.initialButton?.action) {
    TouchButtonAction.combo => 1,
    TouchButtonAction.mouse ||
    TouchButtonAction.wheelUp ||
    TouchButtonAction.wheelDown ||
    TouchButtonAction.toggleVisibility => 2,
    TouchButtonAction.joystick => 3,
    _ => 0,
  };

  @override
  Widget build(BuildContext context) {
    final l10n = context.l10n;
    return DefaultTabController(
      length: 4,
      initialIndex: _initialTab,
      child: Column(
        children: [
          TabBar(
            isScrollable: true,
            tabAlignment: TabAlignment.start,
            labelPadding: const EdgeInsets.symmetric(horizontal: 12),
            tabs: [
              Tab(text: l10n.singleKey),
              Tab(text: l10n.comboKey),
              Tab(text: l10n.mouse),
              Tab(text: l10n.joystick),
            ],
          ),
          Expanded(
            child: TabBarView(
              children: [
                _keyList(
                  (label) => widget.onSelected(
                    TouchBinding(
                      action: TouchButtonAction.key,
                      keyLabel: label,
                    ),
                  ),
                ),
                _comboPicker(),
                _mouseGrid(),
                _stickGrid(),
              ],
            ),
          ),
        ],
      ),
    );
  }

  Widget _keyList(ValueChanged<String> onKey, {bool combo = false}) {
    return ListView(
      padding: const EdgeInsets.symmetric(vertical: 8),
      children: [
        for (final row in _keyboardRows)
          Wrap(
            children: [
              for (final label in row) _keyChip(label, onKey, combo: combo),
            ],
          ),
      ],
    );
  }

  Widget _keyChip(
    String label,
    ValueChanged<String> onKey, {
    required bool combo,
  }) {
    final selected = combo && _combo.containsKey(resolveTouchKey(label));
    final enabled =
        !combo || selected || _combo.length < TouchButtonSpec.maxComboKeys;
    return _KeyChip(
      label: label,
      selected: selected,
      onTap: enabled ? () => onKey(label) : null,
    );
  }

  void _toggleComboKey(String label) {
    final key = resolveTouchKey(label);
    if (key == null) return;
    setState(() {
      if (_combo.remove(key) == null &&
          _combo.length < TouchButtonSpec.maxComboKeys) {
        _combo[key] = label;
      }
    });
  }

  Widget _comboPicker() {
    final l10n = context.l10n;
    return Column(
      children: [
        Row(
          children: [
            Expanded(
              child: Text(
                _combo.isEmpty
                    ? l10n.touchComboHint
                    : _combo.values.join(' + '),
                maxLines: 2,
                overflow: TextOverflow.ellipsis,
              ),
            ),
            TextButton(
              onPressed: _combo.length < 2
                  ? null
                  : () => widget.onSelected(
                      TouchBinding(
                        action: TouchButtonAction.combo,
                        comboLabels: _combo.values.toList(),
                      ),
                    ),
              child: Text(l10n.actionConfirm),
            ),
          ],
        ),
        Expanded(child: _keyList(_toggleComboKey, combo: true)),
      ],
    );
  }

  Widget _mouseGrid() {
    final l10n = context.l10n;
    return ListView(
      padding: EdgeInsets.zero,
      children: [
        for (final entry in [
          (1, l10n.mouseLeft),
          (2, l10n.mouseMiddle),
          (3, l10n.mouseRight),
        ])
          ListTile(
            leading: const Icon(Icons.mouse),
            title: Text(entry.$2),
            onTap: () => widget.onSelected(
              TouchBinding(
                action: TouchButtonAction.mouse,
                mouseButton: entry.$1,
              ),
            ),
          ),
        for (final (action, icon, label) in [
          (TouchButtonAction.wheelUp, Icons.arrow_upward, l10n.touchWheelUp),
          (
            TouchButtonAction.wheelDown,
            Icons.arrow_downward,
            l10n.touchWheelDown,
          ),
          (
            TouchButtonAction.toggleVisibility,
            Icons.visibility_outlined,
            l10n.touchToggleButtons,
          ),
        ])
          ListTile(
            leading: Icon(icon),
            title: Text(label),
            onTap: () => widget.onSelected(TouchBinding(action: action)),
          ),
      ],
    );
  }

  Widget _stickGrid() {
    return ListView(
      padding: EdgeInsets.zero,
      children: [
        for (final set in const [
          ['W', 'A', 'S', 'D'],
          ['Up', 'Left', 'Down', 'Right'],
        ])
          ListTile(
            leading: const Icon(Icons.gamepad),
            title: Text(set.join(' / ')),
            onTap: () => widget.onSelected(
              TouchBinding(
                action: TouchButtonAction.joystick,
                stickLabels: set,
              ),
            ),
          ),
      ],
    );
  }
}

class _KeyChip extends StatelessWidget {
  const _KeyChip({
    required this.label,
    required this.selected,
    required this.onTap,
  });

  final String label;
  final bool selected;
  final VoidCallback? onTap;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 1.5, vertical: 2),
      child: MiuixButton(
        onPressed: onTap,
        colors: selected
            ? MiuixButtonDefaults.buttonColorsPrimary(context)
            : null,
        cornerRadius: 8,
        minWidth: 34,
        minHeight: 34,
        insideMargin: const EdgeInsets.symmetric(horizontal: 4, vertical: 6),
        child: Text(
          label,
          maxLines: 1,
          overflow: TextOverflow.ellipsis,
          style: const TextStyle(fontSize: 11),
        ),
      ),
    );
  }
}
