import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../../core/constants/osmium_constants.dart';
import '../../../core/constants/osmium_strings.dart';
import '../../../core/models/osmium_settings.dart';
import '../../../core/models/touch_key_layout.dart';
import '../../../core/theme/osmium_theme.dart';
import '../../../services/session/remote_session_controller.dart';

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
    this.gameMode = true,
    this.lookSpeed = 1.0,
    this.lookSensitivity = 1.0,
    this.displayMode = DisplayMode.fit,
    this.devicePixelRatio = 1.0,
    this.onEditButton,
    this.onApply,
    this.editorOpen = false,
    this.onCloseEditor,
    this.tapAsTouch = false,
    this.onTapModeChanged,
  });

  final RemoteSessionController controller;
  final List<TouchButtonSpec> buttons;
  final bool editing;
  final ValueChanged<List<TouchButtonSpec>> onButtonsChanged;
  final bool enabled;

  /// Long press in edit mode opens the single-button editor.
  final ValueChanged<TouchButtonSpec>? onEditButton;

  /// Floating Apply button in edit mode: commits staged edits and exits.
  final VoidCallback? onApply;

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

class _TouchKeyOverlayState extends State<TouchKeyOverlay> {
  /// Keys the virtual stick currently holds down.
  final Set<WinKeySpec> _stickDown = {};

  /// Shift held by a sprint stick, tracked separately so releasing it never
  /// interferes with a Shift pressed by another virtual button.
  bool _sprintShiftHeld = false;

  /// Current stick offset while acting as a mouse wheel. A timer keeps
  /// scrolling while the stick is held off-center, like a real wheel.
  Offset _wheelOffset = Offset.zero;
  double _wheelRadius = 1.0;
  Timer? _wheelTimer;

  /// Button being dragged. Kept locally so a pan only rebuilds this overlay;
  /// persisting on every frame was writing SharedPreferences at 60 fps and
  /// made dragging feel heavily damped.
  TouchButtonSpec? _draggingButton;

  /// Button currently being resized via its corner handle.
  TouchButtonSpec? _resizingButton;

  @override
  void dispose() {
    _wheelTimer?.cancel();
    _wheelTimer = null;
    _releaseStickKeys();
    super.dispose();
  }

  void _releaseStickKeys() {
    for (final key in _stickDown.toList()) {
      widget.controller.sendKey(key, false);
    }
    _stickDown.clear();
    if (_sprintShiftHeld) {
      widget.controller.sendKey(WinKeys.shift, false);
      _sprintShiftHeld = false;
    }
    _wheelTimer?.cancel();
    _wheelTimer = null;
    _wheelOffset = Offset.zero;
  }

  void _trigger(TouchButtonSpec button) {
    final controller = widget.controller;
    switch (button.action) {
      case TouchButtonAction.key:
        final spec = resolveTouchKey(button.keyLabel);
        if (spec != null) controller.tapKey(spec);
        break;
      case TouchButtonAction.combo:
        final keys = <WinKeySpec>[];
        for (final label in button.comboLabels) {
          final spec = resolveTouchKey(label);
          if (spec != null) keys.add(spec);
        }
        if (keys.isNotEmpty) controller.sendCombo(keys);
        break;
      case TouchButtonAction.mouse:
        if (button.mouseButton > 0) {
          controller.sendMouseClick(button.mouseButton);
        }
        break;
      case TouchButtonAction.joystick:
        // The stick acts while it is dragged; a tap does nothing.
        break;
    }
  }

  void _startWheelTimer() {
    if (_wheelTimer != null) return;
    // Mouse wheel needs Windows WHEEL_DELTA (120) units per notch. Fire every
    // 40ms so a fully pushed stick scrolls ~1 notch/tick, scaling with how
    // far the stick is tilted. Sign: stick up (dy<0) scrolls up (dy>0).
    _wheelTimer = Timer.periodic(const Duration(milliseconds: 40), (_) {
      if (!mounted) return;
      final off = _wheelOffset;
      if (off.distance < 2) return;
      const notch = 120.0;
      final dx = (off.dx / _wheelRadius * notch).round();
      final dy = (-off.dy / _wheelRadius * notch).round();
      if (dx != 0 || dy != 0) {
        widget.controller.sendMouseWheel(dx: dx, dy: dy);
      }
    });
  }

  void _onStickDirection(TouchButtonSpec button, Offset delta, double radius) {
    // Wheel mode: the stick scrolls continuously while held off-center,
    // like a real wheel. Speed scales with how far it is pushed; releasing
    // (onRelease -> _releaseStickKeys) stops the timer.
    if (button.stickAsWheel) {
      _wheelOffset = delta;
      _wheelRadius = math.max(1.0, radius);
      _startWheelTimer();
      return;
    }

    final labels = button.stickLabels.isEmpty
        ? touchStickPalette
        : button.stickLabels;
    // Labels are ordered up, left, down, right.
    final up = labels.isNotEmpty ? labels[0] : '';
    final left = labels.length > 1 ? labels[1] : '';
    final down = labels.length > 2 ? labels[2] : '';
    final right = labels.length > 3 ? labels[3] : '';

    // Eight directions: a stick that only does up/down/left/right feels broken
    // in games, and a diagonal is two keys held at the same time.
    final wanted = <String>{};
    if (delta.distance >= radius * 0.22) {
      final angle = math.atan2(delta.dy, delta.dx);
      // 0 = right, 1 = down-right, 2 = down, ... 7 = up-right.
      final sector = (angle / (math.pi / 4)).round() % 8;
      switch (sector) {
        case 0:
          wanted.add(right);
          break;
        case 1:
          wanted.addAll([right, down]);
          break;
        case 2:
          wanted.add(down);
          break;
        case 3:
          wanted.addAll([left, down]);
          break;
        case 4:
          wanted.add(left);
          break;
        case 5:
          wanted.addAll([left, up]);
          break;
        case 6:
          wanted.add(up);
          break;
        case 7:
          wanted.addAll([right, up]);
          break;
      }
    }

    final wantedKeys = <WinKeySpec>{};
    for (final label in wanted) {
      final spec = resolveTouchKey(label);
      if (spec != null) wantedKeys.add(spec);
    }

    // Release only the directions that changed, so no key flickers.
    for (final key in _stickDown.toList()) {
      if (!wantedKeys.contains(key)) {
        widget.controller.sendKey(key, false);
        _stickDown.remove(key);
      }
    }
    for (final key in wantedKeys) {
      if (!_stickDown.contains(key)) {
        widget.controller.sendKey(key, true);
        _stickDown.add(key);
      }
    }

    // Sprint: hold Shift while the stick points somewhere.
    final moving = wantedKeys.isNotEmpty;
    final needShift = button.sprintShift && moving;
    if (needShift && !_sprintShiftHeld) {
      widget.controller.sendKey(WinKeys.shift, true);
      _sprintShiftHeld = true;
    } else if (!needShift && _sprintShiftHeld) {
      widget.controller.sendKey(WinKeys.shift, false);
      _sprintShiftHeld = false;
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
    setState(() {
      _draggingButton = current.copyWith(
        x: (current.x + delta.dx / math.max(1.0, area.width))
            .clamp(0.0, 1.0)
            .toDouble(),
        y: (current.y + delta.dy / math.max(1.0, area.height))
            .clamp(0.0, 1.0)
            .toDouble(),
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
    final nextSize =
        (current.size + grow / math.max(1.0, base)).clamp(0.06, 0.34);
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
    if (!widget.enabled) return const SizedBox.shrink();
    if (widget.buttons.isEmpty && !widget.gameMode) {
      return const SizedBox.shrink();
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
            if (widget.gameMode && !widget.editing)
              Positioned.fill(
                child: _AimPad(
                  controller: widget.controller,
                  lookSpeed: widget.lookSpeed,
                  lookSensitivity: widget.lookSensitivity,
                  tapAsTouch: widget.tapAsTouch,
                  displayMode: widget.displayMode,
                  devicePixelRatio: widget.devicePixelRatio,
                ),
              ),
            // Tap mode toggle: click vs native touch on the picture.
            if (widget.gameMode && !widget.editing)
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
            // Explicit commit: edits stay staged until this button is tapped.
            if (widget.editing && widget.onApply != null)
              Positioned(
                top: 12,
                left: 0,
                right: 0,
                child: Center(
                  child: FilledButton.icon(
                    icon: const Icon(Icons.check, size: 18),
                    label: Text(OsmiumStrings.apply),
                    style: FilledButton.styleFrom(
                      backgroundColor: OsmiumColors.accentOnGlass,
                      foregroundColor: Colors.black,
                      minimumSize: const Size(0, 40),
                    ),
                    onPressed: widget.onApply,
                  ),
                ),
              ),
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
    final left = button.x * area.width - diameter / 2;
    final top = button.y * area.height - diameter / 2;

    Widget face;
    if (button.action == TouchButtonAction.joystick) {
      face = _StickPad(
        button: button,
        diameter: diameter,
        editing: widget.editing,
        onDirection: (delta, radius) =>
            _onStickDirection(button, delta, radius),
        onRelease: _releaseStickKeys,
        onBeginMove: () => _beginMove(button),
        onMove: (delta) => _updateMove(delta, area),
        onEndMove: _endMove,
        onLongPress: () => widget.onEditButton?.call(button),
        onTap: widget.editorOpen ? () => widget.onEditButton?.call(button) : null,
      );
    } else {
      face = GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: widget.editorOpen
            ? () => widget.onEditButton?.call(button)
            : (widget.editing ? null : () => _trigger(button)),
        onLongPress: () => widget.onEditButton?.call(button),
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
          face,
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
      left: left,
      top: top,
      width: diameter,
      height: diameter,
      child: face,
    );
  }
}

class _ButtonFace extends StatelessWidget {
  const _ButtonFace({
    required this.label,
    required this.opacity,
    required this.editing,
    required this.diameter,
  });

  final String label;
  final double opacity;
  final bool editing;
  final double diameter;

  @override
  Widget build(BuildContext context) {
    // The session surface is always dark, regardless of the app theme.
    final fill = OsmiumColors.sessionGlassFill;
    final border = editing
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
    required this.button,
    required this.diameter,
    required this.editing,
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
  final bool editing;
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

  void _reset() {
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

    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: widget.onTap,
      onLongPress: widget.onLongPress,
      onPanStart: widget.editing
          ? (_) => widget.onBeginMove?.call()
          : (details) => _update(details.localPosition),
      onPanUpdate: widget.editing
          ? (details) => widget.onMove(details.delta)
          : (details) => _update(details.localPosition),
      onPanEnd: widget.editing
          ? (_) => widget.onEndMove?.call()
          : (_) => _reset(),
      onPanCancel:
          widget.editing ? () => widget.onEndMove?.call() : _reset,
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
    required this.controller,
    required this.lookSpeed,
    required this.lookSensitivity,
    required this.tapAsTouch,
    required this.displayMode,
    required this.devicePixelRatio,
  });

  final RemoteSessionController controller;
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
    final dist = delta.distance;
    final accel = dist < 3.5
        ? 0.45 * widget.lookSensitivity
        : dist < 10.0
            ? 0.9 * widget.lookSensitivity
            : 1.0 + ((dist - 10.0) * 0.04);
    final gain = widget.lookSpeed * accel;
    widget.controller.sendRelativeMouse(delta.dx * gain, delta.dy * gain);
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
    final rect = _videoRect(area);
    final nx = ((local.dx - rect.left) / math.max(1.0, rect.width))
        .clamp(0.0, 1.0)
        .toDouble();
    final ny = ((local.dy - rect.top) / math.max(1.0, rect.height))
        .clamp(0.0, 1.0)
        .toDouble();

    if (!widget.tapAsTouch) {
      // Mouse mode: click at the current cursor, no absolute move, no drift.
      widget.controller.sendMouseClick(1);
      return;
    }

    // Touch mode means "click exactly where I tapped". Native touch injection
    // is unreliable in games: the host disables it for locked sessions and
    // raw-input games ignore synthetic touch entirely. An absolute mouse move
    // + click is what reliably lands on the tapped spot in a game.
    widget.controller.sendAbsoluteMouse(nx, ny);
    widget.controller.sendMouseClick(1);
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
