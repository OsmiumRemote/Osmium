import 'dart:async';
import 'dart:convert';
import 'dart:math' as math;
import 'dart:ui' as ui;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'package:osmium_mobile/core/theme/osmium_motion.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';

class AndroidLaunchScreen extends StatefulWidget {
  const AndroidLaunchScreen({
    super.key,
    required this.app,
    required this.homeReady,
  });

  final Future<Widget> app;
  final Future<void> homeReady;

  @override
  State<AndroidLaunchScreen> createState() => _AndroidLaunchScreenState();
}

class _AndroidLaunchScreenState extends State<AndroidLaunchScreen>
    with SingleTickerProviderStateMixin {
  late final AnimationController _progress;
  Widget? _app;
  _LaunchAtlas? _atlas;
  bool _started = false;
  bool _dismissing = false;
  bool _splashVisible = true;

  @override
  void initState() {
    super.initState();
    _progress = AnimationController(
      vsync: this,
      duration: const Duration(seconds: 2),
    );
  }

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (_started) return;
    _started = true;
    unawaited(
      _launch(DefaultAssetBundle.of(context), !OsmiumMotion.reduced(context)),
    );
  }

  Future<void> _launch(AssetBundle bundle, bool animate) async {
    await Future.wait<void>([_mountApp(), if (animate) _playAtlas(bundle)]);
    if (!mounted) return;
    if (animate && !OsmiumMotion.reduced(context)) {
      setState(() => _dismissing = true);
    } else {
      _removeSplash();
    }
  }

  Future<void> _mountApp() async {
    final app = await widget.app;
    if (!mounted) return;
    setState(() => _app = app);
    await widget.homeReady.timeout(
      const Duration(milliseconds: 800),
      onTimeout: () {},
    );
    if (mounted) await WidgetsBinding.instance.endOfFrame;
  }

  Future<void> _playAtlas(AssetBundle bundle) async {
    final _LaunchAtlas atlas;
    try {
      atlas = await _LaunchAtlas.load(bundle);
    } catch (error, stack) {
      FlutterError.reportError(
        FlutterErrorDetails(exception: error, stack: stack),
      );
      return;
    }
    if (!mounted) {
      atlas.image.dispose();
      return;
    }
    setState(() => _atlas = atlas);
    await WidgetsBinding.instance.endOfFrame;
    if (!mounted) return;
    try {
      await _progress.forward().orCancel;
    } on TickerCanceled {
      return;
    }
  }

  void _removeSplash() {
    final atlas = _atlas;
    setState(() {
      _splashVisible = false;
      _atlas = null;
    });
    if (atlas != null) {
      WidgetsBinding.instance.addPostFrameCallback(
        (_) => atlas.image.dispose(),
      );
    }
  }

  @override
  void dispose() {
    _progress.dispose();
    _atlas?.image.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final isDark = MediaQuery.platformBrightnessOf(context) == Brightness.dark;
    final icons = isDark ? Brightness.light : Brightness.dark;
    return Stack(
      alignment: Alignment.center,
      fit: StackFit.expand,
      children: [
        if (_app case final app?)
          ExcludeSemantics(excluding: _splashVisible, child: app),
        if (_splashVisible)
          AnimatedOpacity(
            opacity: _dismissing ? 0 : 1,
            duration: OsmiumMotion.durationOr(context, OsmiumMotion.tabSwitch),
            curve: Curves.easeInOutCubic,
            onEnd: _removeSplash,
            child: AnnotatedRegion<SystemUiOverlayStyle>(
              value: SystemUiOverlayStyle(
                statusBarColor: Colors.transparent,
                statusBarIconBrightness: icons,
                systemNavigationBarColor: Colors.transparent,
                systemNavigationBarIconBrightness: icons,
                systemNavigationBarContrastEnforced: false,
              ),
              child: AbsorbPointer(
                child: ColoredBox(
                  color: OsmiumColors.pageBg(isDark),
                  child: Center(
                    child: switch (_atlas) {
                      final atlas? => RepaintBoundary(
                        child: CustomPaint(
                          size: const Size.square(144),
                          painter: _LaunchAtlasPainter(atlas, _progress),
                          willChange: true,
                        ),
                      ),
                      null => null,
                    },
                  ),
                ),
              ),
            ),
          ),
      ],
    );
  }
}

typedef _LaunchFrame = ({Rect source, Rect normalizedBounds});

class _LaunchAtlas {
  const _LaunchAtlas(this.image, this.frames);

  final ui.Image image;
  final List<_LaunchFrame> frames;

  static Future<_LaunchAtlas> load(AssetBundle bundle) async {
    final layout = jsonDecode(
      await bundle.loadString(
        'assets/images/osmium_launch_frames.json',
        cache: false,
      ),
    ) as Map<String, dynamic>;
    final frameSize = (layout['frameSize'] as num).toDouble();
    final entries = (layout['frames'] as List<dynamic>).cast<List<dynamic>>();
    if (frameSize <= 0 || entries.isEmpty) {
      throw const FormatException('Invalid launch animation layout');
    }

    final frames = <_LaunchFrame>[];
    for (final entry in entries) {
      final [x, y, width, height, offsetX, offsetY] = entry
          .cast<num>()
          .map((value) => value.toDouble())
          .toList(growable: false);
      frames.add((
        source: Rect.fromLTWH(x, y, width, height),
        normalizedBounds: Rect.fromLTWH(
          offsetX / frameSize,
          offsetY / frameSize,
          width / frameSize,
          height / frameSize,
        ),
      ));
    }

    final data = await bundle.load('assets/images/osmium_launch_atlas.webp');
    final image = await decodeImageFromList(
      data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes),
    );
    return _LaunchAtlas(image, frames);
  }
}

class _LaunchAtlasPainter extends CustomPainter {
  _LaunchAtlasPainter(this.atlas, this.progress) : super(repaint: progress);

  static final _paint = Paint()..filterQuality = FilterQuality.high;

  final _LaunchAtlas atlas;
  final Animation<double> progress;

  @override
  void paint(Canvas canvas, Size size) {
    final frameCount = atlas.frames.length;
    final frameIndex = math.min(
      (progress.value * frameCount).floor(),
      frameCount - 1,
    );
    final frame = atlas.frames[frameIndex];
    final bounds = frame.normalizedBounds;
    final side = size.shortestSide;
    final origin = size.center(Offset.zero) - Offset(side / 2, side / 2);
    final destination = Rect.fromLTWH(
      origin.dx + bounds.left * side,
      origin.dy + bounds.top * side,
      bounds.width * side,
      bounds.height * side,
    );
    canvas.drawImageRect(atlas.image, frame.source, destination, _paint);
  }

  @override
  bool shouldRepaint(_LaunchAtlasPainter oldDelegate) =>
      oldDelegate.atlas != atlas || oldDelegate.progress != progress;
}
