import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';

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
        return comboLabels.join('+');
      case TouchButtonAction.mouse:
        return mouseButton == 1
            ? OsmiumStrings.shortMouseLeft
            : mouseButton == 2
            ? OsmiumStrings.shortMouseMiddle
            : OsmiumStrings.shortMouseRight;
      case TouchButtonAction.joystick:
        return OsmiumStrings.joystick;
    }
  }

  TouchButtonSpec applyTo(TouchButtonSpec button) {
    final isStick = action == TouchButtonAction.joystick;
    return button.copyWith(
      label: label,
      action: action,
      keyLabel: keyLabel,
      comboLabels: comboLabels,
      mouseButton: mouseButton,
      stickLabels: stickLabels,
      toggle: !isStick && button.toggle,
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
  ['F1', 'F2', 'F3', 'F4', 'F5', 'F6'],
  ['F7', 'F8', 'F9', 'F10', 'F11', 'F12'],
  ['Space', 'Esc', 'Enter', 'Tab', 'Backspace'],
  ['Delete', 'Up', 'Down', 'Left', 'Right'],
];

class TouchBindingPalette extends StatefulWidget {
  const TouchBindingPalette({super.key, required this.onSelected});

  final ValueChanged<TouchBinding> onSelected;

  @override
  State<TouchBindingPalette> createState() => _TouchBindingPaletteState();
}

class _TouchBindingPaletteState extends State<TouchBindingPalette> {
  final Set<String> _modifiers = <String>{};

  @override
  Widget build(BuildContext context) {
    final l10n = context.l10n;
    return DefaultTabController(
      length: 4,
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
                _keyList(
                  (label) => widget.onSelected(
                    TouchBinding(
                      action: TouchButtonAction.combo,
                      comboLabels: [..._modifiers, label],
                    ),
                  ),
                  modifiers: true,
                ),
                _mouseGrid(),
                _stickGrid(),
              ],
            ),
          ),
        ],
      ),
    );
  }

  Widget _keyList(ValueChanged<String> onKey, {bool modifiers = false}) {
    return ListView(
      padding: const EdgeInsets.symmetric(vertical: 8),
      children: [
        if (modifiers)
          Wrap(
            spacing: 6,
            children: [
              for (final modifier in touchModifierPalette)
                FilterChip(
                  label: Text(modifier),
                  selected: _modifiers.contains(modifier),
                  onSelected: (selected) => setState(() {
                    if (selected) {
                      _modifiers.add(modifier);
                    } else {
                      _modifiers.remove(modifier);
                    }
                  }),
                ),
            ],
          ),
        for (final row in _keyboardRows)
          Wrap(
            children: [
              for (final label in row)
                if (!modifiers || !touchModifierPalette.contains(label))
                  _KeyChip(label: label, onTap: () => onKey(label)),
            ],
          ),
      ],
    );
  }

  Widget _mouseGrid() {
    return ListView(
      padding: EdgeInsets.zero,
      children: [
        for (final entry in [
          (1, context.l10n.mouseLeft),
          (2, context.l10n.mouseMiddle),
          (3, context.l10n.mouseRight),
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
  const _KeyChip({required this.label, required this.onTap});

  final String label;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 1.5, vertical: 2),
      child: MiuixButton(
        onPressed: onTap,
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
