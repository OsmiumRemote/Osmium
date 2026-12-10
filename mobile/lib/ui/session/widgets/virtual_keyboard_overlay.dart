import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/scheduler.dart';
import 'package:flutter/services.dart';

import 'package:osmium_mobile/core/constants/osmium_constants.dart';
import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/theme/osmium_motion.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';
import 'package:osmium_mobile/services/session/remote_session_controller.dart';

enum KeyboardOverlayMode { none, floatingIme, systemIme, shortcuts, pcFull }

/// 3-tab dark keyboard bottom sheet matching Image 6:
/// Top bar ("输入法" | "快捷键" | "电脑键盘" + circular close button),
/// modifier bar ("组合键模式" checkbox + Ctrl / Shift / Alt / Win),
/// and swipeable 2-page PC keyboard grid with pill page indicators.
class VirtualKeyboardOverlay extends StatefulWidget {
  const VirtualKeyboardOverlay({
    super.key,
    required this.mode,
    required this.opacity,
    required this.controller,
    required this.onModeChanged,
    this.railKeyboardRequest,
    this.visibleHeight,
  });

  final KeyboardOverlayMode mode;
  final double opacity;
  final RemoteSessionController controller;
  final ValueChanged<KeyboardOverlayMode> onModeChanged;
  final int? railKeyboardRequest;
  final ValueNotifier<double>? visibleHeight;

  @override
  State<VirtualKeyboardOverlay> createState() => _VirtualKeyboardOverlayState();
}

class _VirtualKeyboardOverlayState extends State<VirtualKeyboardOverlay>
    with SingleTickerProviderStateMixin {
  final TextEditingController _imeCtrl = TextEditingController();
  final FocusNode _imeFocus = FocusNode();
  final PageController _pcPageCtrl = PageController();
  late final _DirectImeClient _directIme;

  bool _comboMode = false;
  final Set<WinKeySpec> _heldModifiers = {};
  Timer? _modifierReleaseTimer;
  int _pcPage = 0;

  /// Only shown when the user toggles staging ("待发") mode inside IME tab.
  bool _draftMode = false;

  late KeyboardOverlayMode _shownMode;
  late final AnimationController _reveal;
  final GlobalKey _barKey = GlobalKey();
  final GlobalKey _floatingKey = GlobalKey();
  double _barHeight = 0;
  Alignment _floatingAlignment = const Alignment(0.85, 0.9);
  bool _floatingCollapsed = false;

  bool get _android => defaultTargetPlatform == TargetPlatform.android;

  @override
  void initState() {
    super.initState();
    _directIme = _DirectImeClient(
      onCommitText: _emitDirectText,
      onBackspace: (count) {
        _tapPcKey(WinKeys.backspace, immediate: true);
        for (var i = 1; i < count; i++) {
          widget.controller.tapKey(WinKeys.backspace, immediate: true);
        }
      },
      onKey: (key) => _tapPcKey(key, immediate: true),
    );
    HardwareKeyboard.instance.addHandler(_directIme.handleKeyEvent);
    _shownMode = widget.mode;
    _reveal =
        AnimationController(
            vsync: this,
            duration: const Duration(milliseconds: 240),
            reverseDuration: const Duration(milliseconds: 180),
          )
          ..addListener(_publishHeight)
          ..addStatusListener((status) {
            if (status == AnimationStatus.dismissed && mounted) {
              setState(() => _shownMode = KeyboardOverlayMode.none);
            }
          });
    if (widget.mode != KeyboardOverlayMode.none) {
      _reveal.value = 1;
      if (widget.mode == KeyboardOverlayMode.systemIme) {
        WidgetsBinding.instance.addPostFrameCallback((_) {
          if (mounted &&
              widget.mode == KeyboardOverlayMode.systemIme &&
              !_draftMode) {
            _directIme.open();
          }
        });
      }
    }
  }

  double get _shown =>
      Curves.easeOutCubic.transform(_reveal.value.clamp(0.0, 1.0));

  void _publishHeight() {
    final notifier = widget.visibleHeight;
    if (notifier == null) return;
    if (SchedulerBinding.instance.schedulerPhase ==
        SchedulerPhase.persistentCallbacks) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) _publishHeight();
      });
      return;
    }
    final floating = _shownMode == KeyboardOverlayMode.floatingIme;
    final directPhoneIme =
        _android && _shownMode == KeyboardOverlayMode.systemIme && !_draftMode;
    notifier.value = floating || directPhoneIme ? 0 : _barHeight * _shown;
  }

  void _measureBar(Duration _) {
    if (!mounted) return;
    final height = _barKey.currentContext?.size?.height ?? 0;
    if (height == _barHeight) return;
    _barHeight = height;
    _publishHeight();
  }

  @override
  void didUpdateWidget(covariant VirtualKeyboardOverlay oldWidget) {
    super.didUpdateWidget(oldWidget);

    if (widget.mode != KeyboardOverlayMode.none) {
      if (_shownMode != widget.mode) {
        setState(() => _shownMode = widget.mode);
      }
      if (!_reveal.isCompleted) {
        if (OsmiumMotion.reduced(context)) {
          _reveal.value = 1;
        } else {
          _reveal.forward();
        }
      }
    } else if (oldWidget.mode != KeyboardOverlayMode.none) {
      _draftMode = false;
      _releaseAllModifiers();
      if (OsmiumMotion.reduced(context)) {
        _reveal.value = 0;
      } else {
        _reveal.reverse();
      }
    }

    if (widget.mode == KeyboardOverlayMode.floatingIme &&
        oldWidget.mode != KeyboardOverlayMode.floatingIme) {
      _floatingCollapsed = false;
      _comboMode = false;
      _releaseAllModifiers();
    }

    if (widget.mode == KeyboardOverlayMode.systemIme &&
        (oldWidget.mode != KeyboardOverlayMode.systemIme ||
            (widget.railKeyboardRequest != null &&
                widget.railKeyboardRequest != oldWidget.railKeyboardRequest))) {
      _releaseAllModifiers();
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (!mounted || widget.mode != KeyboardOverlayMode.systemIme) return;
        if (_draftMode) {
          _imeFocus.requestFocus();
        } else {
          _directIme.open();
        }
      });
    } else if (widget.mode != KeyboardOverlayMode.systemIme &&
        oldWidget.mode == KeyboardOverlayMode.systemIme) {
      _directIme.close();
      _imeFocus.unfocus();
      _draftMode = false;
    }
  }

  @override
  void dispose() {
    HardwareKeyboard.instance.removeHandler(_directIme.handleKeyEvent);
    _directIme.close();
    _reveal.dispose();
    _releaseAllModifiers();
    _imeCtrl.dispose();
    _imeFocus.dispose();
    _pcPageCtrl.dispose();
    super.dispose();
  }

  void _toggleDraftMode() {
    OsmiumHaptics.selection();
    final next = !_draftMode;
    setState(() => _draftMode = next);
    if (next) {
      _directIme.close();
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted &&
            widget.mode == KeyboardOverlayMode.systemIme &&
            _draftMode) {
          _imeFocus.requestFocus();
        }
      });
    } else {
      _imeFocus.unfocus();
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted &&
            widget.mode == KeyboardOverlayMode.systemIme &&
            !_draftMode) {
          _directIme.open();
        }
      });
    }
  }

  void _emitDirectText(String text) {
    var start = 0;
    for (final match in _imeControlCharacters.allMatches(text)) {
      _sendImeTextChunk(text.substring(start, match.start));
      final key = switch (match[0]) {
        '\b' => WinKeys.backspace,
        '\t' => WinKeys.tab,
        '\x1b' => WinKeys.esc,
        '\x7f' => WinKeys.delete,
        _ => WinKeys.enter,
      };
      _tapPcKey(key, immediate: true);
      start = match.end;
    }
    _sendImeTextChunk(text.substring(start));
  }

  static final _imeControlCharacters = RegExp(r'\r\n|[\r\n\t\b\x1b\x7f]');

  void _sendImeTextChunk(String chunk) {
    if (chunk.isEmpty) return;
    if (chunk.length == 1 &&
        (_heldModifiers.contains(WinKeys.lCtrl) ||
            _heldModifiers.contains(WinKeys.lAlt) ||
            _heldModifiers.contains(WinKeys.lWin))) {
      final key = chunk == ' '
          ? WinKeys.space
          : WinKeys.byLabel[chunk.toUpperCase()];
      if (key != null) {
        _tapPcKey(key, immediate: true);
        return;
      }
    }
    widget.controller.sendUnicodeText(chunk);
  }

  void _toggleModifier(WinKeySpec key) {
    OsmiumHaptics.selection();
    setState(() {
      if (_modifierReleaseTimer != null) _releaseAllModifiers();
      final pressed = !_heldModifiers.remove(key);
      if (pressed) _heldModifiers.add(key);
      widget.controller.sendKey(key, pressed);
    });
  }

  void _releaseAllModifiers() {
    _modifierReleaseTimer?.cancel();
    _modifierReleaseTimer = null;
    for (final key in _heldModifiers) {
      widget.controller.sendKey(key, false);
    }
    _heldModifiers.clear();
  }

  void _tapPcKey(WinKeySpec key, {bool immediate = false}) {
    if (key.vk == WinKeys.enter.vk) {
      OsmiumHaptics.confirm();
    } else {
      OsmiumHaptics.selection();
    }
    widget.controller.tapKey(key, immediate: immediate);
    if (_comboMode || _heldModifiers.isEmpty) return;
    if (immediate) {
      setState(_releaseAllModifiers);
      return;
    }
    _modifierReleaseTimer?.cancel();
    _modifierReleaseTimer = Timer(
      const Duration(milliseconds: 50),
      () => setState(_releaseAllModifiers),
    );
  }

  void _submitImeText() {
    final text = _imeCtrl.text;
    if (text.isNotEmpty) {
      OsmiumHaptics.confirm();
      _emitDirectText(text);
      _imeCtrl.clear();
    }
  }

  void _openPhoneIme({bool draft = false}) {
    if (widget.mode == KeyboardOverlayMode.systemIme) {
      if (_draftMode != draft) {
        _toggleDraftMode();
      } else if (draft) {
        _imeFocus.requestFocus();
      } else {
        _directIme.open();
      }
      return;
    }
    _draftMode = draft;
    widget.onModeChanged(KeyboardOverlayMode.systemIme);
  }

  void _dragFloating(Offset delta, BoxConstraints area) {
    final size = _floatingKey.currentContext?.size;
    if (size == null) return;
    final freeWidth = area.maxWidth - size.width;
    final freeHeight = area.maxHeight - size.height;
    setState(() {
      _floatingAlignment = Alignment(
        freeWidth > 0
            ? (_floatingAlignment.x + 2 * delta.dx / freeWidth).clamp(-1.0, 1.0)
            : _floatingAlignment.x,
        freeHeight > 0
            ? (_floatingAlignment.y + 2 * delta.dy / freeHeight).clamp(
                -1.0,
                1.0,
              )
            : _floatingAlignment.y,
      );
    });
  }

  Widget _keyboardBubble({
    required String label,
    required VoidCallback onTap,
    GestureDragUpdateCallback? onDrag,
  }) => Tooltip(
    message: label,
    child: Material(
      color: OsmiumColors.keyboardHeaderBg,
      shape: const CircleBorder(),
      elevation: 5,
      child: Semantics(
        button: true,
        label: label,
        child: GestureDetector(
          behavior: HitTestBehavior.opaque,
          onTap: onTap,
          onPanUpdate: onDrag,
          child: const SizedBox.square(
            dimension: 48,
            child: Icon(Icons.keyboard_alt_outlined, color: Colors.white),
          ),
        ),
      ),
    ),
  );

  Widget _buildFloatingKeyboard(BuildContext context, bool isZh) {
    final labels = context.l10n;
    final padding = MediaQuery.viewPaddingOf(context);
    return Positioned.fill(
      child: Padding(
        padding: padding + const EdgeInsets.all(10),
        child: LayoutBuilder(
          builder: (context, area) => Align(
            alignment: _floatingAlignment,
            child: KeyedSubtree(
              key: _floatingKey,
              child: _floatingCollapsed
                  ? _keyboardBubble(
                      label: labels.expandFloatingKeyboard,
                      onTap: () => setState(() => _floatingCollapsed = false),
                      onDrag: (details) => _dragFloating(details.delta, area),
                    )
                  : FittedBox(
                      fit: BoxFit.scaleDown,
                      child: SizedBox(
                        width: 404,
                        child: Material(
                          color: OsmiumColors.keyboardBodyBg.withValues(
                            alpha: widget.opacity.clamp(0.72, 1.0),
                          ),
                          borderRadius: BorderRadius.circular(13),
                          clipBehavior: Clip.antiAlias,
                          elevation: 6,
                          child: Column(
                            mainAxisSize: MainAxisSize.min,
                            children: [
                              ColoredBox(
                                color: OsmiumColors.keyboardHeaderBg,
                                child: Row(
                                  children: [
                                    Expanded(
                                      child: GestureDetector(
                                        behavior: HitTestBehavior.opaque,
                                        onPanUpdate: (details) =>
                                            _dragFloating(details.delta, area),
                                        child: const SizedBox(
                                          height: 42,
                                          child: Icon(
                                            Icons.drag_handle_rounded,
                                            color: Colors.white70,
                                          ),
                                        ),
                                      ),
                                    ),
                                    TextButton(
                                      style: TextButton.styleFrom(
                                        foregroundColor:
                                            OsmiumColors.accentOnGlass,
                                      ),
                                      onPressed: _openPhoneIme,
                                      child: Text(labels.phoneIme),
                                    ),
                                    PopupMenuButton<KeyboardOverlayMode>(
                                      tooltip: labels.more,
                                      icon: const Icon(
                                        Icons.more_horiz_rounded,
                                        color: Colors.white,
                                      ),
                                      onSelected: (mode) {
                                        if (mode ==
                                            KeyboardOverlayMode.systemIme) {
                                          _openPhoneIme(draft: true);
                                        } else {
                                          widget.onModeChanged(mode);
                                        }
                                      },
                                      itemBuilder: (_) => [
                                        PopupMenuItem(
                                          value: KeyboardOverlayMode.systemIme,
                                          child: Text(labels.pending),
                                        ),
                                        PopupMenuItem(
                                          value: KeyboardOverlayMode.shortcuts,
                                          child: Text(labels.keyboardShortcuts),
                                        ),
                                        PopupMenuItem(
                                          value: KeyboardOverlayMode.pcFull,
                                          child: Text(labels.pcKeyboard),
                                        ),
                                      ],
                                    ),
                                    IconButton(
                                      color: Colors.white,
                                      tooltip: labels.collapseFloatingKeyboard,
                                      icon: const Icon(Icons.remove_rounded),
                                      onPressed: () => setState(() {
                                        _releaseAllModifiers();
                                        _floatingCollapsed = true;
                                      }),
                                    ),
                                    IconButton(
                                      color: Colors.white,
                                      tooltip: labels.closeKeyboard,
                                      icon: const Icon(Icons.close_rounded),
                                      onPressed: () => widget.onModeChanged(
                                        KeyboardOverlayMode.none,
                                      ),
                                    ),
                                  ],
                                ),
                              ),
                              Padding(
                                padding: const EdgeInsets.all(7),
                                child: _buildPcKeyboardBody(
                                  isZh,
                                  compact: true,
                                ),
                              ),
                            ],
                          ),
                        ),
                      ),
                    ),
            ),
          ),
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    WidgetsBinding.instance.addPostFrameCallback(_measureBar);
    if (_shownMode == KeyboardOverlayMode.none) return const SizedBox.shrink();

    final bottomInset = MediaQuery.viewInsetsOf(context).bottom;
    final bottomPad = MediaQuery.paddingOf(context).bottom;
    final isIme = _shownMode == KeyboardOverlayMode.systemIme;
    final isZh = Localizations.localeOf(context).languageCode == 'zh';

    if (widget.mode == KeyboardOverlayMode.floatingIme) {
      return _buildFloatingKeyboard(context, isZh);
    }
    if (_android && isIme && !_draftMode) return const SizedBox.shrink();
    if (_shownMode == KeyboardOverlayMode.floatingIme) {
      return const SizedBox.shrink();
    }

    return AnimatedBuilder(
      animation: _reveal,
      builder: (context, child) {
        return Positioned(
          left: 0,
          right: 0,
          bottom: isIme ? bottomInset : 0.0,
          child: RepaintBoundary(
            child: FractionalTranslation(
              translation: Offset(0, 1 - _shown),
              child: child,
            ),
          ),
        );
      },
      child: Material(
        key: _barKey,
        color: Colors.transparent,
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            // Top tab header bar matching Image 6
            Container(
              height: 46,
              color: OsmiumColors.keyboardHeaderBg,
              padding: const EdgeInsets.symmetric(horizontal: 12),
              child: Row(
                children: [
                  Expanded(
                    child: Row(
                      mainAxisAlignment: MainAxisAlignment.spaceEvenly,
                      children: [
                        _KeyboardHeaderTab(
                          label: context.l10n.ime,
                          selected: _shownMode == KeyboardOverlayMode.systemIme,
                          onTap: _openPhoneIme,
                        ),
                        _KeyboardHeaderTab(
                          label: context.l10n.keyboardShortcuts,
                          selected: _shownMode == KeyboardOverlayMode.shortcuts,
                          onTap: () => widget.onModeChanged(
                            KeyboardOverlayMode.shortcuts,
                          ),
                        ),
                        _KeyboardHeaderTab(
                          label: context.l10n.pcKeyboard,
                          selected: _shownMode == KeyboardOverlayMode.pcFull,
                          onTap: () =>
                              widget.onModeChanged(KeyboardOverlayMode.pcFull),
                        ),
                      ],
                    ),
                  ),
                  GestureDetector(
                    behavior: HitTestBehavior.opaque,
                    onTap: () {
                      OsmiumHaptics.selection();
                      widget.onModeChanged(KeyboardOverlayMode.none);
                    },
                    child: Container(
                      width: 24,
                      height: 24,
                      margin: const EdgeInsets.only(left: 8),
                      decoration: const BoxDecoration(
                        color: Color(0xFFD5D9E2),
                        shape: BoxShape.circle,
                      ),
                      alignment: Alignment.center,
                      child: const Icon(
                        Icons.close_rounded,
                        size: 16,
                        color: OsmiumColors.keyboardHeaderBg,
                      ),
                    ),
                  ),
                ],
              ),
            ),

            // Body surface
            Container(
              color: OsmiumColors.keyboardBodyBg,
              padding: EdgeInsets.fromLTRB(8, 8, 8, isIme ? 8 : bottomPad + 8),
              child: switch (_shownMode) {
                KeyboardOverlayMode.systemIme => _buildImeBody(isZh),
                KeyboardOverlayMode.shortcuts => _buildShortcutsBody(isZh),
                KeyboardOverlayMode.pcFull => _buildPcKeyboardBody(isZh),
                KeyboardOverlayMode.none ||
                KeyboardOverlayMode.floatingIme => const SizedBox.shrink(),
              },
            ),
          ],
        ),
      ),
    );
  }

  Widget _buildModifierRow(bool isZh, {bool compact = false}) {
    final height = compact ? 30.0 : 40.0;
    return SizedBox(
      height: height,
      child: Row(
        children: [
          if (!compact)
            GestureDetector(
              behavior: HitTestBehavior.opaque,
              onTap: () {
                OsmiumHaptics.selection();
                setState(() {
                  _comboMode = !_comboMode;
                  if (!_comboMode) _releaseAllModifiers();
                });
              },
              child: Padding(
                padding: const EdgeInsets.only(left: 4, right: 10),
                child: Row(
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    Container(
                      width: 18,
                      height: 18,
                      decoration: BoxDecoration(
                        color: _comboMode
                            ? OsmiumColors.brandLight
                            : Colors.transparent,
                        borderRadius: BorderRadius.circular(4),
                        border: Border.all(
                          color: _comboMode
                              ? OsmiumColors.brandLight
                              : Colors.white.withValues(alpha: 0.72),
                          width: 1.5,
                        ),
                      ),
                      alignment: Alignment.center,
                      child: _comboMode
                          ? const Icon(
                              Icons.check_rounded,
                              size: 13,
                              color: OsmiumColors.onBrand,
                            )
                          : null,
                    ),
                    const SizedBox(width: 7),
                    Text(
                      isZh ? '组合键模式' : 'Combo',
                      style: TextStyle(
                        fontFamily: OsmiumTheme.fontFamily,
                        fontSize: 13,
                        fontWeight: FontWeight.w500,
                        color: Colors.white.withValues(alpha: 0.88),
                      ),
                    ),
                  ],
                ),
              ),
            ),
          for (final (label, key) in const [
            ('Ctrl', WinKeys.lCtrl),
            ('LShift', WinKeys.lShift),
            ('RShift', WinKeys.rShift),
            ('Alt', WinKeys.lAlt),
          ]) ...[
            Expanded(
              child: _DarkKeyButton(
                label: label,
                active: _heldModifiers.contains(key),
                height: height,
                fontSize: 12,
                onTap: () => _toggleModifier(key),
              ),
            ),
            const SizedBox(width: 6),
          ],
          Expanded(
            child: _DarkKeyButton(
              active: _heldModifiers.contains(WinKeys.lWin),
              height: height,
              onTap: () => _toggleModifier(WinKeys.lWin),
              child: _WinLogoGlyph(
                color: _heldModifiers.contains(WinKeys.lWin)
                    ? Colors.white
                    : Colors.white.withValues(alpha: 0.88),
              ),
            ),
          ),
        ],
      ),
    );
  }

  Widget _buildImeBody(bool isZh) {
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        _buildModifierRow(isZh),
        const SizedBox(height: 6),
        Row(
          children: [
            _MiniActionChip(
              label: 'Esc',
              onTap: () => _tapPcKey(WinKeys.esc),
            ),
            const SizedBox(width: 6),
            _MiniActionChip(
              label: 'Tab',
              onTap: () => _tapPcKey(WinKeys.tab),
            ),
            const SizedBox(width: 6),
            _MiniActionChip(
              label: 'Del',
              onTap: () => _tapPcKey(WinKeys.delete),
            ),
            const Spacer(),
            _MiniActionChip(
              label: context.l10n.pending,
              active: _draftMode,
              onTap: _toggleDraftMode,
            ),
          ],
        ),
        if (_draftMode) ...[
          const SizedBox(height: 8),
          Row(
            children: [
              Expanded(
                child: Container(
                  height: 36,
                  padding: const EdgeInsets.symmetric(horizontal: 10),
                  decoration: BoxDecoration(
                    color: OsmiumColors.keyboardKeyBg,
                    borderRadius: BorderRadius.circular(8),
                  ),
                  child: TextField(
                    controller: _imeCtrl,
                    focusNode: _imeFocus,
                    style: const TextStyle(
                      fontFamily: OsmiumTheme.fontFamily,
                      fontSize: 14,
                      color: Colors.white,
                    ),
                    decoration: InputDecoration(
                      border: InputBorder.none,
                      isDense: true,
                      hintText: context.l10n.pendingText,
                      hintStyle: const TextStyle(
                        color: Colors.white38,
                        fontSize: 13.5,
                      ),
                    ),
                    textInputAction: TextInputAction.send,
                    onSubmitted: (_) => _submitImeText(),
                  ),
                ),
              ),
              const SizedBox(width: 6),
              _ActionPill(
                icon: Icons.backspace_outlined,
                onTap: () => _tapPcKey(WinKeys.backspace),
              ),
              const SizedBox(width: 6),
              _ActionPill(
                icon: Icons.keyboard_return_rounded,
                onTap: () => _tapPcKey(WinKeys.enter),
              ),
              const SizedBox(width: 6),
              _ActionPill(
                icon: Icons.send_rounded,
                primary: true,
                onTap: _submitImeText,
              ),
            ],
          ),
        ],
      ],
    );
  }

  Widget _buildShortcutsBody(bool isZh) {
    final shortcuts = <(String, VoidCallback)>[
      ('Esc', () => _tapPcKey(WinKeys.esc)),
      ('Tab', () => _tapPcKey(WinKeys.tab)),
      (
        'Ctrl+C',
        () => widget.controller.sendCombo([
          WinKeys.lCtrl,
          WinKeys.byLabel['C']!,
        ]),
      ),
      (
        'Ctrl+V',
        () => widget.controller.sendCombo([
          WinKeys.lCtrl,
          WinKeys.byLabel['V']!,
        ]),
      ),
      (
        'Ctrl+X',
        () => widget.controller.sendCombo([
          WinKeys.lCtrl,
          WinKeys.byLabel['X']!,
        ]),
      ),
      (
        'Ctrl+A',
        () => widget.controller.sendCombo([
          WinKeys.lCtrl,
          WinKeys.byLabel['A']!,
        ]),
      ),
      (
        'Ctrl+Z',
        () => widget.controller.sendCombo([
          WinKeys.lCtrl,
          WinKeys.byLabel['Z']!,
        ]),
      ),
      (
        'Alt+Tab',
        () => widget.controller.sendCombo([WinKeys.lAlt, WinKeys.tab]),
      ),
      (
        'Alt+F4',
        () => widget.controller.sendCombo([WinKeys.lAlt, WinKeys.f4]),
      ),
      (
        'Win+D',
        () => widget.controller.sendCombo([
          WinKeys.lWin,
          WinKeys.byLabel['D']!,
        ]),
      ),
      (
        'Win+E',
        () => widget.controller.sendCombo([
          WinKeys.lWin,
          WinKeys.byLabel['E']!,
        ]),
      ),
      ('Delete', () => _tapPcKey(WinKeys.delete)),
      ('PrtSc', () => _tapPcKey(WinKeys.printScreen)),
      ('Ctrl+Alt+Del', () => widget.controller.sendSystemAction(1)),
      (
        context.l10n.taskManager,
        () => widget.controller.sendSystemAction(2),
      ),
    ];

    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        _buildModifierRow(isZh),
        const SizedBox(height: 8),
        Wrap(
          spacing: 6,
          runSpacing: 6,
          children: [
            for (final (label, action) in shortcuts)
              SizedBox(
                width: 96,
                child: _DarkKeyButton(
                  label: label,
                  height: 40,
                  fontSize: 13,
                  onTap: () {
                    OsmiumHaptics.selection();
                    action();
                  },
                ),
              ),
          ],
        ),
      ],
    );
  }

  /// Exact Image 6 PC Keyboard layout (2 swipeable pages with bottom pill dots).
  Widget _buildPcKeyboardBody(bool isZh, {bool compact = false}) {
    final keyHeight = compact ? 27.0 : 40.0;
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        _buildModifierRow(isZh, compact: compact),
        const SizedBox(height: 7),
        SizedBox(
          height: compact ? 122 : 178,
          child: PageView(
            controller: _pcPageCtrl,
            onPageChanged: (p) => setState(() => _pcPage = p),
            children: [
              _buildPcPageMain(keyHeight),
              _buildPcPageSecondary(keyHeight),
            ],
          ),
        ),
        const SizedBox(height: 8),
        Row(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            for (var i = 0; i < 2; i++) ...[
              if (i > 0) const SizedBox(width: 8),
              GestureDetector(
                onTap: () {
                  _pcPageCtrl.animateToPage(
                    i,
                    duration: const Duration(milliseconds: 200),
                    curve: Curves.easeOutCubic,
                  );
                },
                child: AnimatedContainer(
                  duration: const Duration(milliseconds: 180),
                  width: 18,
                  height: 4,
                  decoration: BoxDecoration(
                    color: _pcPage == i
                        ? Colors.white.withValues(alpha: 0.90)
                        : Colors.white.withValues(alpha: 0.28),
                    borderRadius: BorderRadius.circular(2),
                  ),
                ),
              ),
            ],
          ],
        ),
      ],
    );
  }

  Widget _buildPcPageMain(double keyHeight) {
    const row1 = ['1', '2', '3', '4', '5', '6', '7', '8', '9', '0'];
    const row2 = ['Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P'];
    const row3 = ['A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L'];
    const row4 = ['Z', 'X', 'C', 'V', 'B', 'N', 'M'];

    Widget keyCell(String label, {int flex = 10, VoidCallback? onTap}) {
      return Expanded(
        flex: flex,
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 3),
          child: _DarkKeyButton(
            label: label,
            height: keyHeight,
            onTap:
                onTap ??
                () {
                  final spec = WinKeys.byLabel[label];
                  if (spec != null) _tapPcKey(spec);
                },
          ),
        ),
      );
    }

    return Column(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: [
        Row(children: [for (final k in row1) keyCell(k)]),
        Row(children: [for (final k in row2) keyCell(k)]),
        Row(
          children: [
            for (final k in row3) keyCell(k),
            Expanded(
              flex: 10,
              child: Padding(
                padding: const EdgeInsets.symmetric(horizontal: 3),
                child: _DarkKeyButton(
                  height: keyHeight,
                  onTap: () => _tapPcKey(WinKeys.backspace),
                  child: const Icon(
                    Icons.keyboard_backspace_rounded,
                    size: 19,
                    color: Colors.white,
                  ),
                ),
              ),
            ),
          ],
        ),
        Row(
          children: [
            for (final k in row4) keyCell(k),
            keyCell(
              'Space',
              flex: 15,
              onTap: () => _tapPcKey(WinKeys.space),
            ),
            keyCell(
              'Enter',
              flex: 15,
              onTap: () => _tapPcKey(WinKeys.enter),
            ),
          ],
        ),
      ],
    );
  }

  Widget _buildPcPageSecondary(double keyHeight) {
    final fnRow1 = <(String, WinKeySpec)>[
      ('F1', WinKeys.f1),
      ('F2', WinKeys.f2),
      ('F3', WinKeys.f3),
      ('F4', WinKeys.f4),
      ('F5', WinKeys.f5),
      ('F6', WinKeys.f6),
      ('F7', WinKeys.f7),
      ('F8', WinKeys.f8),
      ('F9', WinKeys.f9),
      ('F10', WinKeys.f10),
    ];
    final row2 = <(String, WinKeySpec)>[
      ('F11', WinKeys.f11),
      ('F12', WinKeys.f12),
      ('Esc', WinKeys.esc),
      ('Tab', WinKeys.tab),
      ('-', WinKeys.byLabel['-']!),
      ('=', WinKeys.byLabel['=']!),
      ('[', WinKeys.byLabel['[']!),
      (']', WinKeys.byLabel[']']!),
      (';', WinKeys.byLabel[';']!),
      ('\'', WinKeys.byLabel['\'']!),
    ];
    final row3 = <(String, WinKeySpec)>[
      ('`', WinKeys.byLabel['`']!),
      (',', WinKeys.byLabel[',']!),
      ('.', WinKeys.byLabel['.']!),
      ('/', WinKeys.byLabel['/']!),
      ('\\', WinKeys.byLabel['\\']!),
      ('Ins', WinKeys.insert),
      ('Del', WinKeys.delete),
      ('Home', WinKeys.home),
      ('End', WinKeys.end),
    ];
    final row4 = <(String, WinKeySpec)>[
      ('Caps', WinKeys.capsLock),
      ('PrtSc', WinKeys.printScreen),
      ('PgUp', WinKeys.pageUp),
      ('PgDn', WinKeys.pageDown),
      ('←', WinKeys.arrowLeft),
      ('↑', WinKeys.arrowUp),
      ('↓', WinKeys.arrowDown),
      ('→', WinKeys.arrowRight),
    ];

    Widget rowOf(List<(String, WinKeySpec)> keys) {
      return Row(
        children: [
          for (final (label, spec) in keys)
            Expanded(
              child: Padding(
                padding: const EdgeInsets.symmetric(horizontal: 3),
                child: _DarkKeyButton(
                  label: label,
                  height: keyHeight,
                  fontSize: label.length > 2 ? 11.5 : 14,
                  onTap: () => _tapPcKey(spec),
                ),
              ),
            ),
        ],
      );
    }

    return Column(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: [
        rowOf(fnRow1),
        rowOf(row2),
        rowOf(row3),
        rowOf(row4),
      ],
    );
  }
}

class _KeyboardHeaderTab extends StatelessWidget {
  const _KeyboardHeaderTab({
    required this.label,
    required this.selected,
    required this.onTap,
  });

  final String label;
  final bool selected;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: () {
        OsmiumHaptics.selection();
        onTap();
      },
      child: SizedBox(
        height: 46,
        child: Stack(
          alignment: Alignment.center,
          children: [
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 14),
              child: Text(
                label,
                style: TextStyle(
                  fontFamily: OsmiumTheme.fontFamily,
                  fontSize: 15.5,
                  fontWeight: selected ? FontWeight.w600 : FontWeight.w400,
                  color: selected
                      ? OsmiumColors.accentOnGlass
                      : Colors.white.withValues(alpha: 0.78),
                ),
              ),
            ),
            if (selected)
              Positioned(
                left: 6,
                right: 6,
                bottom: 0,
                child: Container(
                  height: 2.5,
                  decoration: BoxDecoration(
                    color: OsmiumColors.accentOnGlass,
                    borderRadius: BorderRadius.circular(2),
                  ),
                ),
              ),
          ],
        ),
      ),
    );
  }
}

class _DarkKeyButton extends StatefulWidget {
  const _DarkKeyButton({
    this.label,
    this.child,
    required this.onTap,
    this.active = false,
    this.height = 40,
    this.fontSize = 15,
  });

  final String? label;
  final Widget? child;
  final VoidCallback onTap;
  final bool active;
  final double height;
  final double fontSize;

  @override
  State<_DarkKeyButton> createState() => _DarkKeyButtonState();
}

class _DarkKeyButtonState extends State<_DarkKeyButton> {
  bool _down = false;

  @override
  Widget build(BuildContext context) {
    final bg = widget.active
        ? OsmiumColors.brandLight
        : (_down ? OsmiumColors.keyboardKeyPressed : OsmiumColors.keyboardKeyBg);

    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTapDown: (_) => setState(() => _down = true),
      onTapUp: (_) => setState(() => _down = false),
      onTapCancel: () => setState(() => _down = false),
      onTap: widget.onTap,
      child: Container(
        height: widget.height,
        alignment: Alignment.center,
        decoration: BoxDecoration(
          color: bg,
          borderRadius: BorderRadius.circular(5),
        ),
        child:
            widget.child ??
            Text(
              widget.label ?? '',
              maxLines: 1,
              overflow: TextOverflow.ellipsis,
              style: TextStyle(
                fontFamily: OsmiumTheme.fontFamily,
                fontSize: widget.fontSize,
                fontWeight: FontWeight.w400,
                color: widget.active
                    ? OsmiumColors.onBrand
                    : Colors.white.withValues(alpha: 0.94),
              ),
            ),
      ),
    );
  }
}

class _WinLogoGlyph extends StatelessWidget {
  const _WinLogoGlyph({required this.color});

  final Color color;

  @override
  Widget build(BuildContext context) {
    return CustomPaint(
      size: const Size(15, 15),
      painter: _WinLogoGlyphPainter(color: color),
    );
  }
}

class _WinLogoGlyphPainter extends CustomPainter {
  const _WinLogoGlyphPainter({required this.color});

  final Color color;

  @override
  void paint(Canvas canvas, Size size) {
    final paint = Paint()..color = color;
    const gap = 1.6;
    final w = (size.width - gap) / 2;
    final h = (size.height - gap) / 2;
    canvas.drawRect(Rect.fromLTWH(0, 0, w, h), paint);
    canvas.drawRect(Rect.fromLTWH(w + gap, 0, w, h), paint);
    canvas.drawRect(Rect.fromLTWH(0, h + gap, w, h), paint);
    canvas.drawRect(Rect.fromLTWH(w + gap, h + gap, w, h), paint);
  }

  @override
  bool shouldRepaint(covariant _WinLogoGlyphPainter oldDelegate) =>
      oldDelegate.color != color;
}

class _MiniActionChip extends StatelessWidget {
  const _MiniActionChip({
    required this.label,
    required this.onTap,
    this.active = false,
  });

  final String label;
  final VoidCallback onTap;
  final bool active;

  @override
  Widget build(BuildContext context) {
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: onTap,
      child: Container(
        height: 30,
        padding: const EdgeInsets.symmetric(horizontal: 11),
        alignment: Alignment.center,
        decoration: BoxDecoration(
          color: active ? OsmiumColors.brandLight : OsmiumColors.keyboardKeyBg,
          borderRadius: BorderRadius.circular(6),
        ),
        child: Text(
          label,
          style: TextStyle(
            fontFamily: OsmiumTheme.fontFamily,
            fontSize: 12.5,
            fontWeight: FontWeight.w500,
            color: active
                ? OsmiumColors.onBrand
                : Colors.white.withValues(alpha: 0.90),
          ),
        ),
      ),
    );
  }
}

class _ActionPill extends StatelessWidget {
  const _ActionPill({
    required this.icon,
    required this.onTap,
    this.primary = false,
  });

  final IconData icon;
  final VoidCallback onTap;
  final bool primary;

  @override
  Widget build(BuildContext context) {
    return GestureDetector(
      onTap: onTap,
      child: Container(
        width: 36,
        height: 36,
        decoration: BoxDecoration(
          color: primary ? OsmiumColors.brandLight : OsmiumColors.keyboardKeyBg,
          borderRadius: BorderRadius.circular(7),
        ),
        child: Icon(
          icon,
          size: 18,
          color: primary ? OsmiumColors.onBrand : Colors.white,
        ),
      ),
    );
  }
}

/// Bridges the platform soft keyboard directly to the remote host without a
/// visible local input box.
class _DirectImeClient with TextInputClient {
  _DirectImeClient({
    required this.onCommitText,
    required this.onBackspace,
    required this.onKey,
  });

  final ValueChanged<String> onCommitText;
  final ValueChanged<int> onBackspace;
  final ValueChanged<WinKeySpec> onKey;

  static const int _sentinelCodeUnit = 0x200B;
  static const String _sentinelChar = '\u200B';
  static const int _sentinelCount = 8;
  static const int _maxContextLength = 512;
  static final String _sentinel = _sentinelChar * _sentinelCount;
  static final TextEditingValue _idleValue = TextEditingValue(
    text: _sentinel,
    selection: const TextSelection.collapsed(offset: _sentinelCount),
  );

  static const TextInputConfiguration _config = TextInputConfiguration(
    inputType: TextInputType.multiline,
    inputAction: TextInputAction.newline,
    autocorrect: false,
    enableSuggestions: true,
    enableIMEPersonalizedLearning: false,
  );

  TextInputConnection? _connection;
  TextEditingValue _lastValue = _idleValue;
  int _anchorSentinels = _sentinelCount;
  String _committedText = '';

  void open() {
    if (_connection != null && _connection!.attached) {
      _connection!.show();
      return;
    }
    _connection = TextInput.attach(this, _config);
    _resetBuffer();
    _connection!.show();
  }

  void close() {
    final conn = _connection;
    connectionClosed();
    if (conn != null && conn.attached) {
      conn.close();
    }
  }

  void _resetBuffer() {
    _lastValue = _idleValue;
    _anchorSentinels = _sentinelCount;
    _committedText = '';
    final conn = _connection;
    if (conn != null && conn.attached) {
      conn.setEditingState(_idleValue);
    }
  }

  @override
  TextEditingValue? get currentTextEditingValue => _lastValue;

  bool _isComposing(TextEditingValue value) =>
      value.isComposingRangeValid && !value.composing.isCollapsed;

  static final _editingKeys = <LogicalKeyboardKey, WinKeySpec>{
    LogicalKeyboardKey.backspace: WinKeys.backspace,
    LogicalKeyboardKey.delete: WinKeys.delete,
    LogicalKeyboardKey.enter: WinKeys.enter,
    LogicalKeyboardKey.numpadEnter: WinKeys.enter,
    LogicalKeyboardKey.tab: WinKeys.tab,
    LogicalKeyboardKey.escape: WinKeys.esc,
    LogicalKeyboardKey.arrowLeft: WinKeys.arrowLeft,
    LogicalKeyboardKey.arrowRight: WinKeys.arrowRight,
    LogicalKeyboardKey.arrowUp: WinKeys.arrowUp,
    LogicalKeyboardKey.arrowDown: WinKeys.arrowDown,
    LogicalKeyboardKey.home: WinKeys.home,
    LogicalKeyboardKey.end: WinKeys.end,
    LogicalKeyboardKey.pageUp: WinKeys.pageUp,
    LogicalKeyboardKey.pageDown: WinKeys.pageDown,
  };

  bool handleKeyEvent(KeyEvent event) {
    if (_connection?.attached != true ||
        event.synthesized ||
        _isComposing(_lastValue)) {
      return false;
    }
    final key = _editingKeys[event.logicalKey];
    if (key == null) return false;
    if (event is KeyDownEvent || event is KeyRepeatEvent) {
      onKey(key);
      if (_lastValue != _idleValue) _resetBuffer();
    }
    return true;
  }

  @override
  AutofillScope? get currentAutofillScope => null;

  @override
  void updateEditingValue(TextEditingValue value) {
    final previous = _lastValue;
    if (value == previous) return;
    _lastValue = value;
    final text = value.text;
    final isComposing = _isComposing(value);
    final committedEnd = isComposing ? value.composing.start : text.length;
    var leadingSentinels = 0;
    while (leadingSentinels < math.min(committedEnd, _anchorSentinels) &&
        text.codeUnitAt(leadingSentinels) == _sentinelCodeUnit) {
      leadingSentinels++;
    }

    final committed = text.substring(leadingSentinels, committedEnd);
    if (isComposing &&
        (value.composing.end < text.length ||
            _committedText.startsWith(committed))) {
      return;
    }

    var deletedSentinels = 0;
    if (committed.isEmpty && !isComposing) {
      if (leadingSentinels > 0) {
        deletedSentinels = _anchorSentinels - leadingSentinels;
      } else if (_anchorSentinels > 0 &&
          _committedText.isEmpty &&
          !_isComposing(previous)) {
        deletedSentinels = 1;
      }
    }

    _sendCommittedChange(committed, deletedSentinels);

    _anchorSentinels = leadingSentinels;
    _committedText = committed;
    if (!isComposing &&
        value.selection.isCollapsed &&
        value.selection.extentOffset == text.length &&
        (committed.length >= _maxContextLength ||
            (committed.isEmpty && leadingSentinels <= 2))) {
      _resetBuffer();
    }
  }

  @override
  void performAction(TextInputAction action) {
    if (_isComposing(_lastValue) ||
        (action == TextInputAction.newline &&
            defaultTargetPlatform == TargetPlatform.iOS)) {
      return;
    }
    switch (action) {
      case TextInputAction.newline:
      case TextInputAction.done:
      case TextInputAction.send:
      case TextInputAction.go:
      case TextInputAction.search:
      case TextInputAction.unspecified:
        onKey(WinKeys.enter);
        if (_lastValue != _idleValue) _resetBuffer();
      default:
        break;
    }
  }

  void _sendCommittedChange(String committed, int deletedSentinels) {
    final previous = _committedText.characters.toList();
    final next = committed.characters.toList();
    var shared = 0;
    while (shared < math.min(previous.length, next.length) &&
        previous[shared] == next[shared]) {
      shared++;
    }
    final backspaces = previous.length - shared + deletedSentinels;
    if (backspaces > 0) onBackspace(backspaces);
    final added = next.skip(shared).join();
    if (added.isNotEmpty) onCommitText(added);
  }

  @override
  void updateFloatingCursor(RawFloatingCursorPoint point) {}

  @override
  void showAutocorrectionPromptRect(int start, int end) {}

  @override
  void performPrivateCommand(String action, Map<String, dynamic> data) {}

  @override
  void connectionClosed() {
    _connection = null;
    _lastValue = _idleValue;
    _anchorSentinels = _sentinelCount;
    _committedText = '';
  }
}
