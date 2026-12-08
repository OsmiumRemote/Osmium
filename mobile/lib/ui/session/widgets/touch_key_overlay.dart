import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';

import 'package:osmium_mobile/core/constants/osmium_constants.dart';
import 'package:osmium_mobile/core/constants/osmium_strings.dart';
import 'package:osmium_mobile/core/models/osmium_settings.dart';
import 'package:osmium_mobile/core/models/touch_key_layout.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';
import 'package:osmium_mobile/services/session/remote_session_controller.dart';
import 'package:osmium_mobile/services/session/touch_input_router.dart';

Offset _scaledAimDelta(Offset delta, double speed, double sensitivity) {
  final distance = delta.distance;
  final acceleration = distance < 3.5
      ? 0.45 * sensitivity
      : distance < 10.0
      ? 0.9 * sensitivity
      : 1.0 + (distance - 10.0) * 0.04;
  return delta * (speed * acceleration);
}

/// Virtual touch buttons drawn over the remote picture (#11).
///
/// A button can send a single key, a key combination, a mouse button, or act
/// as a virtual stick mapped to the direction keys. In edit mode the buttons
/// can be dragged around; size, opacity and bindings are edited in the layout
/// editor.
class TouchKeyOverlay extends StatefulWidget {
  const TouchKeyOverlay({
    super.key,
    required this.controller,
    required this.buttons,
    required this.editing,
    required this.onButtonsChanged,
    this.enabled = true,
    this.inputEnabled = true,
    this.gameMode = true,
    this.lookSpeed = 1.0,
    this.lookSensitivity = 1.0,
    this.displayMode = DisplayMode.fit,
    this.devicePixelRatio = 1.0,
    this.onEditButton,
    this.editorOpen = false,
    this.onCloseEditor,
    this.tapAsTouch = false,
    this.onTapModeChanged,
    this.selectedButtonId,
  });

  const TouchKeyOverlay.preview({
    super.key,
    required this.buttons,
    required this.onButtonsChanged,
    required this.onEditButton,
    this.selectedButtonId,
  }) : controller = null,
       editing = true,
       enabled = false,
       inputEnabled = false,
       gameMode = false,
       lookSpeed = 1,
       lookSensitivity = 1,
       displayMode = DisplayMode.fit,
       devicePixelRatio = 1,
       editorOpen = false,
       onCloseEditor = null,
       tapAsTouch = false,
       onTapModeChanged = null;

  final RemoteSessionController? controller;
  final String? selectedButtonId;
  final List<TouchButtonSpec> buttons;
  final bool editing;
  final ValueChanged<List<TouchButtonSpec>> onButtonsChanged;
  final bool enabled;
  final bool inputEnabled;

  /// Long press in edit mode opens the single-button editor.
  final ValueChanged<TouchButtonSpec>? onEditButton;

  /// When the layout editor is open, tapping empty picture closes it.
  final bool editorOpen;
  final VoidCallback? onCloseEditor;

  /// Persisted tap mode: false = mouse click at cursor, true = tapped spot.
  final bool tapAsTouch;
  final ValueChanged<bool>? onTapModeChanged;

  /// In game mode the free side of the screen steers with a drag (relative
  /// mouse movement) and clicks on tap.
  final bool gameMode;

  /// Right-finger look: overall slide speed and fine sensitivity.
  final double lookSpeed;
  final double lookSensitivity;

  /// Needed to map a tap to normalized host coordinates when sending touch.
  final DisplayMode displayMode;
  final double devicePixelRatio;

  @override
  State<TouchKeyOverlay> createState() => _TouchKeyOverlayState();
}

class _TouchKeyOverlayState extends State<TouchKeyOverlay>
    with WidgetsBindingObserver {
  late TouchInputRouter _input = _createInputRouter();
  final Map<String, int> _buttonPointers = {};
  final Set<String> _latchedButtons = {};
  final Map<String, Set<int>> _stickDirections = {};
  final Map<String, Offset> _wheelMotions = {};
  Timer? _wheelTimer;
  int _inputEpoch = 0;
  TouchButtonSpec? _draggingButton;
  TouchButtonSpec? _resizingButton;

  bool get _canPlay =>
      widget.controller != null &&
      widget.enabled &&
      widget.inputEnabled &&
      !widget.editing &&
      !widget.editorOpen;

  TouchInputRouter _createInputRouter() {
    final controller = widget.controller;
    return TouchInputRouter(
      sendKey: (key, down) => controller?.sendKey(key, down),
      sendMouseButton: (button, down) => controller?.sendMouseButton(button, down),
    );
  }

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  @override
  void didUpdateWidget(covariant TouchKeyOverlay oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.enabled != widget.enabled ||
        oldWidget.inputEnabled != widget.inputEnabled ||
        oldWidget.editing != widget.editing ||
        oldWidget.editorOpen != widget.editorOpen ||
        oldWidget.gameMode != widget.gameMode ||
        oldWidget.controller != widget.controller ||
        !listEquals(oldWidget.buttons, widget.buttons)) {
      _releaseInputs();
    }
    if (oldWidget.controller != widget.controller) {
      _input = _createInputRouter();
    }
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state != AppLifecycleState.resumed) setState(_releaseInputs);
  }

  @override
  void didChangeMetrics() {
    if (mounted) setState(_releaseInputs);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _releaseInputs();
    super.dispose();
  }

  void _releaseInputs() {
    _input.releaseAll();
    _buttonPointers.clear();
    _latchedButtons.clear();
    _stickDirections.clear();
    _wheelMotions.clear();
    _wheelTimer?.cancel();
    _wheelTimer = null;
    _inputEpoch++;
  }

  void _pressButton(TouchButtonSpec button, int pointer) {
    if (!_canPlay || _buttonPointers.containsKey(button.id)) return;
    setState(() {
      _buttonPointers[button.id] = pointer;
      if (button.toggle && _latchedButtons.remove(button.id)) {
        _input.release(button.id);
        return;
      }
      if (button.toggle) _latchedButtons.add(button.id);
      if (button.action == TouchButtonAction.mouse) {
        if (button.mouseButton >= 1 && button.mouseButton <= 5) {
          _input.setMouseButton(button.id, button.mouseButton);
        }
      } else {
        final labels = button.action == TouchButtonAction.combo
            ? button.comboLabels
            : [button.keyLabel];
        _input.setKeys(
          button.id,
          labels.map(resolveTouchKey).whereType<WinKeySpec>(),
        );
      }
    });
  }

  void _releaseButton(
    TouchButtonSpec button,
    int pointer, {
    bool canceled = false,
  }) {
    if (_buttonPointers[button.id] != pointer) return;
    setState(() {
      _buttonPointers.remove(button.id);
      if (canceled) _latchedButtons.remove(button.id);
      if (!_latchedButtons.contains(button.id)) _input.release(button.id);
    });
  }

  void _dragAimButton(TouchButtonSpec button, PointerMoveEvent event) {
    if (!_canPlay ||
        !button.aimDrag ||
        _buttonPointers[button.id] != event.pointer) {
      return;
    }
    final offset = _scaledAimDelta(
      event.delta,
      widget.lookSpeed,
      widget.lookSensitivity,
    );
    widget.controller?.sendRelativeMouse(offset.dx, offset.dy);
  }

  void _tapAimPad(Offset? position) {
    if (!_canPlay) return;
    final controller = widget.controller!;
    if (_input.isMouseButtonHeld(1)) {
      if (position != null) controller.sendAbsoluteMouse(position.dx, position.dy);
      return;
    }
    controller.sendMouseClick(1, x: position?.dx, y: position?.dy);
  }

  void _onStickDirection(TouchButtonSpec button, Offset delta, double radius) {
    if (!_canPlay) return;
    if (button.stickAsWheel) {
      final tilt = delta / math.max(1.0, radius);
      if (tilt.distance < 0.2) {
        _releaseStick(button.id);
        return;
      }
      _wheelMotions[button.id] = Offset(tilt.dx, -tilt.dy);
      _wheelTimer ??= Timer.periodic(const Duration(milliseconds: 40), (_) {
        final wheel = _wheelMotions.values.fold(
          Offset.zero,
          (sum, motion) => sum + motion,
        );
        final dx = (wheel.dx * 120).round();
        final dy = (wheel.dy * 120).round();
        if (dx != 0 || dy != 0) {
          widget.controller?.sendMouseWheel(dx: dx, dy: dy);
        }
      });
      return;
    }

    final previous = _stickDirections[button.id] ?? const <int>{};
    final distance = delta.distance;
    if (distance < radius * (previous.isEmpty ? 0.22 : 0.17)) {
      _releaseStick(button.id);
      return;
    }
    final components = [-delta.dy, -delta.dx, delta.dy, delta.dx];
    final directions = <int>{
      for (var i = 0; i < components.length; i++)
        if (components[i] / distance >= (previous.contains(i) ? 0.32 : 0.46)) i,
    };
    final labels = button.stickLabels.isEmpty
        ? touchStickPalette
        : button.stickLabels;
    final keys = directions
        .where((i) => i < labels.length)
        .map((i) => resolveTouchKey(labels[i]))
        .whereType<WinKeySpec>()
        .toList();
    _stickDirections[button.id] = directions;
    _input.setKeys(button.id, [
      if (button.sprintShift && keys.isNotEmpty) WinKeys.shift,
      ...keys,
    ]);
  }

  void _releaseStick(String id) {
    _stickDirections.remove(id);
    _input.release(id);
    _wheelMotions.remove(id);
    if (_wheelMotions.isEmpty) {
      _wheelTimer?.cancel();
      _wheelTimer = null;
    }
  }

  void _beginMove(TouchButtonSpec button) {
    if (_draggingButton?.id != button.id) {
      setState(() => _draggingButton = button);
    }
  }

  void _updateMove(Offset delta, Size area) {
    final current = _draggingButton;
    if (current == null) return;
    final radius = current.size * area.shortestSide / 2;
    double move(double position, double delta, double extent) =>
        ((position * extent).clamp(radius, extent - radius) + delta)
            .clamp(radius, extent - radius) / extent;
    setState(() {
      _draggingButton = current.copyWith(
        x: move(current.x, delta.dx, area.width),
        y: move(current.y, delta.dy, area.height),
      );
    });
  }

  void _endMove() {
    final dropped = _draggingButton;
    if (dropped == null) return;
    setState(() => _draggingButton = null);
    final buttons = widget.buttons
        .map((b) => b.id == dropped.id ? dropped : b)
        .toList();
    widget.onButtonsChanged(buttons);
  }

  void _beginResize(TouchButtonSpec button) {
    if (_resizingButton?.id != button.id) {
      setState(() => _resizingButton = button);
    }
  }

  void _updateResize(Offset delta, Size area) {
    final current = _resizingButton;
    if (current == null) return;
    final base = math.min(area.width, area.height);
    // Dragging the bottom-right handle outward grows the button. Use the
    // diagonal projection so both horizontal and vertical drags work.
    final grow = (delta.dx + delta.dy) / 2;
    final nextSize = (current.size + grow / math.max(1.0, base)).clamp(
      TouchButtonSpec.minSize,
      TouchButtonSpec.maxSize,
    );
    setState(() => _resizingButton = current.copyWith(size: nextSize));
  }

  void _endResize() {
    final dropped = _resizingButton;
    if (dropped == null) return;
    setState(() => _resizingButton = null);
    final buttons = widget.buttons
        .map((b) => b.id == dropped.id ? dropped : b)
        .toList();
    widget.onButtonsChanged(buttons);
  }

  @override
  Widget build(BuildContext context) {
    // Editing draws the buttons even when they are switched off: you cannot
    // place, resize or rebind something you are not looking at.
    final drawn = widget.enabled || widget.editing || widget.editorOpen;
    if (!drawn) {
      // With the buttons hidden the empty-picture tap still has one job: hide
      // an open layout editor, exactly like it does when they are drawn.
      return widget.editorOpen
          ? GestureDetector(
              behavior: HitTestBehavior.opaque,
              onTap: widget.onCloseEditor,
            )
          : const SizedBox.shrink();
    }
    if (widget.buttons.isEmpty && !widget.gameMode) {
      return widget.editorOpen
          ? GestureDetector(
              behavior: HitTestBehavior.opaque,
              onTap: widget.onCloseEditor,
            )
          : const SizedBox.shrink();
    }

    return LayoutBuilder(
      builder: (context, constraints) {
        final area = Size(constraints.maxWidth, constraints.maxHeight);
        if (area.width <= 0 || area.height <= 0) return const SizedBox.shrink();
        final base = math.min(area.width, area.height);

        return Stack(
          clipBehavior: Clip.none,
          children: [
            // The look/click pad sits below the virtual buttons so a stick on
            // the left and aiming on the right can be used at the same time.
            if (_canPlay && widget.gameMode)
              Positioned.fill(
                child: _AimPad(
                  key: ValueKey(_inputEpoch),
                  controller: widget.controller!,
                  onTap: _tapAimPad,
                  lookSpeed: widget.lookSpeed,
                  lookSensitivity: widget.lookSensitivity,
                  tapAsTouch: widget.tapAsTouch,
                  displayMode: widget.displayMode,
                  devicePixelRatio: widget.devicePixelRatio,
                ),
              ),
            // Tap mode toggle: click vs native touch on the picture.
            if (_canPlay && widget.gameMode)
              Positioned(
                top: 12,
                left: 12,
                child: _ModeChip(
                  label: widget.tapAsTouch
                      ? OsmiumStrings.tapAsTouch
                      : OsmiumStrings.tapAsMouse,
                  icon: widget.tapAsTouch ? Icons.touch_app : Icons.mouse,
                  onTap: () =>
                      widget.onTapModeChanged?.call(!widget.tapAsTouch),
                ),
              ),
            // While the editor is open, this sits above the look pad but
            // below the buttons: empty taps close the editor, button taps
            // still reach the buttons (and open their level-2 view).
            if (widget.editorOpen)
              Positioned.fill(
                child: GestureDetector(
                  behavior: HitTestBehavior.opaque,
                  onTap: widget.onCloseEditor,
                ),
              ),
            for (final button in widget.buttons)
              _buildButton(context, _displayButton(button), area, base),
          ],
        );
      },
    );
  }

  TouchButtonSpec _displayButton(TouchButtonSpec button) {
    if (_draggingButton?.id == button.id) return _draggingButton!;
    if (_resizingButton?.id == button.id) return _resizingButton!;
    return button;
  }

  Widget _buildButton(
    BuildContext context,
    TouchButtonSpec button,
    Size area,
    double base,
  ) {
    final diameter = button.size * base;
    final left = (button.x * area.width - diameter / 2).clamp(
      0.0,
      area.width - diameter,
    );
    final top = (button.y * area.height - diameter / 2).clamp(
      0.0,
      area.height - diameter,
    );

    Widget face;
    if (button.action == TouchButtonAction.joystick) {
      face = _StickPad(
        key: ValueKey((button.id, _inputEpoch)),
        button: button,
        diameter: diameter,
        opacity: button.opacity,
        editing: widget.editing,
        playing: _canPlay,
        onDirection: (delta, radius) =>
            _onStickDirection(button, delta, radius),
        onRelease: () => _releaseStick(button.id),
        onBeginMove: () => _beginMove(button),
        onMove: (delta) => _updateMove(delta, area),
        onEndMove: _endMove,
        onLongPress: () => widget.onEditButton?.call(button),
        onTap: widget.editorOpen || widget.editing
            ? () => widget.onEditButton?.call(button)
            : null,
      );
    } else if (_canPlay) {
      face = Listener(
        behavior: HitTestBehavior.opaque,
        onPointerDown: (event) => _pressButton(button, event.pointer),
        onPointerMove: (event) => _dragAimButton(button, event),
        onPointerUp: (event) => _releaseButton(button, event.pointer),
        onPointerCancel: (event) =>
            _releaseButton(button, event.pointer, canceled: true),
        child: _ButtonFace(
          label: button.label,
          opacity: button.opacity,
          editing: false,
          pressed:
              _latchedButtons.contains(button.id) ||
              (!button.toggle && _buttonPointers.containsKey(button.id)),
          diameter: diameter,
        ),
      );
    } else {
      face = GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.editorOpen || widget.editing
            ? () => widget.onEditButton?.call(button)
            : null,
        onLongPress: widget.editing
            ? () => widget.onEditButton?.call(button)
            : null,
        onPanStart: widget.editing ? (_) => _beginMove(button) : null,
        onPanUpdate: widget.editing
            ? (details) => _updateMove(details.delta, area)
            : null,
        onPanEnd: widget.editing ? (_) => _endMove() : null,
        onPanCancel: widget.editing ? _endMove : null,
        child: _ButtonFace(
          label: button.label,
          opacity: button.opacity,
          editing: widget.editing,
          diameter: diameter,
        ),
      );
    }

    // In picture-edit mode add a bottom-right handle for direct resizing.
    // It sits outside the face so it never steals the move gesture.
    if (widget.editing) {
      face = Stack(
        clipBehavior: Clip.none,
        children: [
          // The face must get tight constraints from the Stack, otherwise
          // the stick's circle (which has no intrinsic size) collapses to a
          // dot. Positioned.fill makes it fill the fixed diameter box.
          Positioned.fill(child: face),
          if (button.id == widget.selectedButtonId)
            Positioned.fill(
              child: IgnorePointer(
                child: DecoratedBox(
                  decoration: BoxDecoration(
                    shape: BoxShape.circle,
                    border: Border.all(color: OsmiumColors.accentOnGlass, width: 2),
                  ),
                ),
              ),
            ),
          Positioned(
            right: -6,
            bottom: -6,
            child: GestureDetector(
              behavior: HitTestBehavior.opaque,
              onPanStart: (_) => _beginResize(button),
              onPanUpdate: (details) => _updateResize(details.delta, area),
              onPanEnd: (_) => _endResize(),
              onPanCancel: _endResize,
              child: Container(
                width: 26,
                height: 26,
                decoration: BoxDecoration(
                  shape: BoxShape.circle,
                  color: OsmiumColors.accentOnGlass,
                  border: Border.all(color: Colors.black, width: 1.5),
                  boxShadow: const [
                    BoxShadow(color: Colors.black54, blurRadius: 4),
                  ],
                ),
                child: const Icon(
                  Icons.open_in_full,
                  size: 13,
                  color: Colors.black,
                ),
              ),
            ),
          ),
        ],
      );
    }

    return Positioned(
      key: ValueKey(button.id),
      left: left,
      top: top,
      width: diameter,
      height: diameter,
      child: IgnorePointer(
        ignoring: !_canPlay && !widget.editing && !widget.editorOpen,
        child: face,
      ),
    );
  }
}

class _ButtonFace extends StatelessWidget {
  const _ButtonFace({
    required this.label,
    required this.opacity,
    required this.editing,
    this.pressed = false,
    required this.diameter,
  });

  final String label;
  final double opacity;
  final bool editing;
  final bool pressed;
  final double diameter;

  @override
  Widget build(BuildContext context) {
    // The session surface is always dark, regardless of the app theme.
    final fill = pressed
        ? OsmiumColors.accentOnGlass.withValues(alpha: 0.32)
        : OsmiumColors.sessionGlassFill;
    final border = editing || pressed
        ? OsmiumColors.accentOnGlass.withValues(alpha: 0.9)
        : Colors.white.withValues(alpha: 0.35 * opacity);

    return Opacity(
      opacity: opacity.clamp(0.2, 1.0).toDouble(),
      child: Container(
        decoration: BoxDecoration(
          shape: BoxShape.circle,
          color: fill,
          border: Border.all(color: border, width: editing ? 2 : 1),
        ),
        alignment: Alignment.center,
        child: FittedBox(
          fit: BoxFit.scaleDown,
          child: Padding(
            padding: const EdgeInsets.all(4),
            child: Text(
              label,
              maxLines: 2,
              textAlign: TextAlign.center,
              style: TextStyle(
                color: Colors.white,
                fontSize: 12,
                fontWeight: FontWeight.w600,
              ),
            ),
          ),
        ),
      ),
    );
  }
}

class _StickPad extends StatefulWidget {
  const _StickPad({
    super.key,
    required this.button,
    required this.diameter,
    required this.opacity,
    required this.editing,
    required this.playing,
    required this.onDirection,
    required this.onRelease,
    required this.onMove,
    this.onBeginMove,
    this.onEndMove,
    this.onLongPress,
    this.onTap,
  });

  final TouchButtonSpec button;
  final double diameter;

  /// Same 0..1 level the labelled buttons use; kept at 0.2 minimum so the pad
  /// never becomes invisible (it would still swallow touches).
  final double opacity;
  final bool editing;
  final bool playing;
  final void Function(Offset delta, double radius) onDirection;
  final VoidCallback onRelease;
  final void Function(Offset delta) onMove;
  final VoidCallback? onBeginMove;
  final VoidCallback? onEndMove;
  final VoidCallback? onLongPress;
  final VoidCallback? onTap;

  @override
  State<_StickPad> createState() => _StickPadState();
}

class _StickPadState extends State<_StickPad> {
  Offset _knob = Offset.zero;
  int? _pointer;

  void _reset() {
    _pointer = null;
    if (_knob != Offset.zero) setState(() => _knob = Offset.zero);
    widget.onRelease();
  }

  void _update(Offset local) {
    final radius = widget.diameter / 2;
    var delta = local - Offset(radius, radius);
    final max = radius * 0.62;
    if (delta.distance > max) {
      delta = delta / delta.distance * max;
    }
    setState(() => _knob = delta);
    widget.onDirection(delta, max);
  }

  @override
  Widget build(BuildContext context) {
    final accent = OsmiumColors.accentOnGlass;
    final active = _knob.distance > 0.5;
    final radius = widget.diameter / 2;
    final knobSize = widget.diameter * 0.38;

    final face = Opacity(
      opacity: widget.opacity.clamp(0.2, 1.0).toDouble(),
      child: AnimatedContainer(
        duration: const Duration(milliseconds: 90),
        decoration: BoxDecoration(
          shape: BoxShape.circle,
          color: OsmiumColors.sessionGlassFill,
          border: Border.all(
            color: widget.editing || active
                ? accent.withValues(alpha: 0.9)
                : Colors.white.withValues(alpha: 0.28),
            width: widget.editing || active ? 2 : 1.2,
          ),
        ),
        child: Stack(
          alignment: Alignment.center,
          children: [
            // Rest position of the stick.
            Container(
              width: 6,
              height: 6,
              decoration: BoxDecoration(
                shape: BoxShape.circle,
                color: Colors.white.withValues(alpha: 0.3),
              ),
            ),
            Positioned(
              left: radius + _knob.dx - knobSize / 2,
              top: radius + _knob.dy - knobSize / 2,
              child: Container(
                width: knobSize,
                height: knobSize,
                decoration: BoxDecoration(
                  shape: BoxShape.circle,
                  color: active
                      ? accent.withValues(alpha: 0.85)
                      : Colors.white.withValues(alpha: 0.22),
                  border: Border.all(
                    color: Colors.white.withValues(alpha: 0.55),
                    width: 1,
                  ),
                  boxShadow: active
                      ? [
                          BoxShadow(
                            color: accent.withValues(alpha: 0.45),
                            blurRadius: 10,
                          ),
                        ]
                      : null,
                ),
              ),
            ),
          ],
        ),
      ),
    );
    if (widget.playing) {
      return Listener(
        behavior: HitTestBehavior.opaque,
        onPointerDown: (event) {
          if (_pointer != null) return;
          _pointer = event.pointer;
          _update(event.localPosition);
        },
        onPointerMove: (event) {
          if (_pointer == event.pointer) _update(event.localPosition);
        },
        onPointerUp: (event) {
          if (_pointer == event.pointer) _reset();
        },
        onPointerCancel: (event) {
          if (_pointer == event.pointer) _reset();
        },
        child: face,
      );
    }
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: widget.onTap,
      onLongPress: widget.onLongPress,
      onPanStart: widget.editing ? (_) => widget.onBeginMove?.call() : null,
      onPanUpdate: widget.editing
          ? (details) => widget.onMove(details.delta)
          : null,
      onPanEnd: widget.editing ? (_) => widget.onEndMove?.call() : null,
      onPanCancel: widget.editing ? widget.onEndMove : null,
      child: face,
    );
  }
}

/// In game mode this pad owns the whole picture area: a drag turns the host
/// cursor with relative mouse deltas (mouse-look), a tap clicks — either at
/// the current cursor (mouse mode) or at the tapped spot (touch mode).
///
/// It uses raw pointer events so a tap is only sent on pointer-up when the
/// finger never moved past the slop. A plain GestureDetector would fire
/// onTapDown at the START of a look swipe, landing a stray click at the swipe
/// origin and shifting the view before the drag even began.
///
/// Virtual buttons are stacked above this pad, so they keep their own taps.
class _AimPad extends StatefulWidget {
  const _AimPad({
    super.key,
    required this.controller,
    required this.onTap,
    required this.lookSpeed,
    required this.lookSensitivity,
    required this.tapAsTouch,
    required this.displayMode,
    required this.devicePixelRatio,
  });

  final RemoteSessionController controller;
  final ValueChanged<Offset?> onTap;
  final double lookSpeed;
  final double lookSensitivity;
  final bool tapAsTouch;
  final DisplayMode displayMode;
  final double devicePixelRatio;

  @override
  State<_AimPad> createState() => _AimPadState();
}

class _AimPadState extends State<_AimPad> {
  static const double _tapSlop = 8.0;

  int? _pointer;
  Offset? _downPos;
  Offset? _lastPos;
  bool _moved = false;
  Size _area = Size.zero;

  void _turn(Offset delta) {
    final offset = _scaledAimDelta(
      delta,
      widget.lookSpeed,
      widget.lookSensitivity,
    );
    widget.controller.sendRelativeMouse(offset.dx, offset.dy);
  }

  Rect _videoRect(Size area) {
    final stats = widget.controller.stats;
    final host = widget.controller.hostStatus;
    final vw = (stats.videoWidth > 0 ? stats.videoWidth : host.streamWidth)
        .toDouble();
    final vh = (stats.videoHeight > 0 ? stats.videoHeight : host.streamHeight)
        .toDouble();
    if (vw <= 0 || vh <= 0) return Offset.zero & area;
    switch (widget.displayMode) {
      case DisplayMode.stretch:
        return Offset.zero & area;
      case DisplayMode.original:
        final dpr = widget.devicePixelRatio > 0 ? widget.devicePixelRatio : 1.0;
        return Rect.fromCenter(
          center: Offset(area.width / 2, area.height / 2),
          width: vw / dpr,
          height: vh / dpr,
        );
      case DisplayMode.fit:
        final aspect = vw / vh;
        final viewAspect = area.width / math.max(1.0, area.height);
        if (viewAspect > aspect) {
          final w = area.height * aspect;
          return Rect.fromCenter(
            center: Offset(area.width / 2, area.height / 2),
            width: w,
            height: area.height,
          );
        }
        final h = area.width / aspect;
        return Rect.fromCenter(
          center: Offset(area.width / 2, area.height / 2),
          width: area.width,
          height: h,
        );
    }
  }

  void _tapAt(Offset local, Size area) {
    if (!widget.tapAsTouch) {
      widget.onTap(null);
      return;
    }
    final rect = _videoRect(area);
    final nx = ((local.dx - rect.left) / math.max(1.0, rect.width))
        .clamp(0.0, 1.0)
        .toDouble();
    final ny = ((local.dy - rect.top) / math.max(1.0, rect.height))
        .clamp(0.0, 1.0)
        .toDouble();

    widget.onTap(Offset(nx, ny));
  }

  void _onDown(PointerDownEvent e) {
    if (_pointer != null) return; // ignore extra fingers
    _pointer = e.pointer;
    _downPos = e.localPosition;
    _lastPos = e.localPosition;
    _moved = false;
  }

  void _onMove(PointerMoveEvent e) {
    if (e.pointer != _pointer || _downPos == null || _lastPos == null) return;
    if (!_moved && (e.localPosition - _downPos!).distance > _tapSlop) {
      _moved = true;
    }
    if (_moved) {
      _turn(e.localPosition - _lastPos!);
    }
    _lastPos = e.localPosition;
  }

  void _onUp(PointerUpEvent e) {
    if (e.pointer != _pointer) return;
    if (!_moved && _downPos != null) {
      _tapAt(_downPos!, _area);
    }
    _reset();
  }

  void _reset() {
    _pointer = null;
    _downPos = null;
    _lastPos = null;
    _moved = false;
  }

  @override
  Widget build(BuildContext context) {
    return LayoutBuilder(
      builder: (context, constraints) {
        _area = Size(constraints.maxWidth, constraints.maxHeight);
        return Listener(
          behavior: HitTestBehavior.opaque,
          onPointerDown: _onDown,
          onPointerMove: _onMove,
          onPointerUp: _onUp,
          onPointerCancel: (_) => _reset(),
        );
      },
    );
  }
}

/// Small floating chip that toggles tap-as-touch on the picture.
class _ModeChip extends StatelessWidget {
  const _ModeChip({
    required this.label,
    required this.icon,
    required this.onTap,
  });

  final String label;
  final IconData icon;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return GestureDetector(
      onTap: onTap,
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
        decoration: BoxDecoration(
          color: const Color(0xCC151A24),
          borderRadius: BorderRadius.circular(18),
          border: Border.all(
            color: OsmiumColors.sessionGlassBorder,
            width: 0.8,
          ),
        ),
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(icon, size: 14, color: Colors.white),
            const SizedBox(width: 6),
            Text(
              label,
              style: const TextStyle(fontSize: 11, color: Colors.white),
            ),
          ],
        ),
      ),
    );
  }
}
