import 'package:flutter/material.dart';

import 'package:osmium_mobile/core/theme/osmium_motion.dart';

/// Keeps every tab mounted (state preserved) and performs a seamless
/// WeChat-style direct full-width horizontal slide between the outgoing and
/// incoming tabs — zero fade-in/fade-out, zero gap.
class OsmiumTabSwitcher extends StatefulWidget {
  const OsmiumTabSwitcher({
    super.key,
    required this.index,
    required this.children,
    this.duration = const Duration(milliseconds: 260),
  });

  final int index;
  final List<Widget> children;
  final Duration duration;

  @override
  State<OsmiumTabSwitcher> createState() => _OsmiumTabSwitcherState();
}

class _OsmiumTabSwitcherState extends State<OsmiumTabSwitcher>
    with SingleTickerProviderStateMixin {
  late final AnimationController _controller = AnimationController(
    vsync: this,
    duration: widget.duration,
    value: 1,
  )..addStatusListener(_onStatus);

  late final CurvedAnimation _slideCurve = CurvedAnimation(
    parent: _controller,
    curve: Curves.easeOutCubic,
  );

  late int _current = widget.index;
  int? _previous;

  /// +1 when moving to a tab on the right, -1 when moving left.
  double _direction = 1;
  bool _reduced = false;

  void _onStatus(AnimationStatus status) {
    if (status != AnimationStatus.completed || _previous == null) return;
    _previous = null;
    if (mounted) setState(() {});
  }

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    _reduced = OsmiumMotion.reduced(context);
  }

  @override
  void didUpdateWidget(OsmiumTabSwitcher oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.index == _current) return;
    final int outgoing = _current;
    _current = widget.index;
    _direction = _current > outgoing ? 1 : -1;
    if (_reduced) {
      _previous = null;
      _controller.value = 1;
    } else {
      _previous = outgoing;
      _controller.forward(from: 0);
    }
  }

  @override
  void dispose() {
    _slideCurve.dispose();
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final bool animating = _previous != null;
    final int? previous = _previous;

    return ClipRect(
      child: Stack(
        fit: StackFit.expand,
        children: [
          for (int i = 0; i < widget.children.length; i++)
            _tab(i, animating, previous),
        ],
      ),
    );
  }

  Widget _tab(int index, bool animating, int? previous) {
    final bool active = index == _current;
    final bool leaving = animating && index == previous;
    final bool visible = active || leaving;

    // Preserve identical wrapper structure across states so every tab retains
    // its scroll offset and internal State without reparenting.
    return Positioned.fill(
      child: Offstage(
        offstage: !visible,
        child: TickerMode(
          enabled: active,
          child: RepaintBoundary(
            child: AnimatedBuilder(
              animation: _slideCurve,
              child: widget.children[index],
              builder: (context, child) {
                double dxFraction = 0.0;
                if (animating) {
                  final t = _slideCurve.value;
                  if (active) {
                    // Incoming page slides straight in from full off-screen edge
                    dxFraction = (1.0 - t) * _direction;
                  } else if (leaving) {
                    // Outgoing page slides straight out edge-to-edge alongside it
                    dxFraction = -t * _direction;
                  }
                }
                return FractionalTranslation(
                  translation: Offset(dxFraction, 0),
                  child: child,
                );
              },
            ),
          ),
        ),
      ),
    );
  }
}
