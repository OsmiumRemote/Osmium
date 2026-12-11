import 'dart:async';
import 'dart:math' as math;
import 'dart:ui' as ui;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/theme/osmium_motion.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';

/// Opens a full-screen interactive avatar cropper (works identically on iOS
/// and Android) and returns cropped 256x256 PNG bytes, or `null` if cancelled.
Future<Uint8List?> showAvatarCropPage({
  required BuildContext context,
  required Uint8List imageBytes,
}) {
  return Navigator.of(context, rootNavigator: true).push<Uint8List>(
    PageRouteBuilder<Uint8List>(
      opaque: true,
      transitionDuration: const Duration(milliseconds: 260),
      reverseTransitionDuration: const Duration(milliseconds: 220),
      pageBuilder: (_, _, _) => AvatarCropPage(imageBytes: imageBytes),
      transitionsBuilder: (_, animation, _, child) {
        final curved = CurvedAnimation(
          parent: animation,
          curve: Curves.easeOutCubic,
          reverseCurve: Curves.easeInCubic,
        );
        return FadeTransition(
          opacity: curved,
          child: SlideTransition(
            position: Tween<Offset>(
              begin: const Offset(0, 0.04),
              end: Offset.zero,
            ).animate(curved),
            child: child,
          ),
        );
      },
    ),
  );
}

class AvatarCropPage extends StatefulWidget {
  const AvatarCropPage({
    super.key,
    required this.imageBytes,
  });

  final Uint8List imageBytes;

  @override
  State<AvatarCropPage> createState() => _AvatarCropPageState();
}

class _AvatarCropPageState extends State<AvatarCropPage>
    with SingleTickerProviderStateMixin {
  static const double _minZoom = 1.0;
  static const double _maxZoom = 5.0;
  static const int _maxDecodeDimension = 2048;
  static const int _exportSize = 256;

  ui.Image? _image;
  bool _loading = true;
  bool _decodeFailed = false;
  bool _exporting = false;
  bool _interacting = false;

  int _quarterTurns = 0;
  double _zoom = 1.0;
  Offset _offset = Offset.zero;

  Size _viewportSize = Size.zero;
  double _cropSide = 280.0;

  double _gestureStartZoom = 1.0;
  Offset _gestureStartOffset = Offset.zero;
  Offset _gestureStartFocal = Offset.zero;
  Offset _lastDoubleTapLocal = Offset.zero;

  late final AnimationController _snapController;
  Animation<double>? _zoomAnim;
  Animation<Offset>? _offsetAnim;

  @override
  void initState() {
    super.initState();
    _snapController = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 220),
    )..addListener(_onSnapTick);
    unawaited(_decodeSourceImage());
  }

  @override
  void dispose() {
    _snapController
      ..removeListener(_onSnapTick)
      ..dispose();
    _image?.dispose();
    super.dispose();
  }

  void _onSnapTick() {
    if (!mounted) return;
    setState(() {
      if (_zoomAnim != null) _zoom = _zoomAnim!.value;
      if (_offsetAnim != null) _offset = _offsetAnim!.value;
    });
  }

  Future<void> _decodeSourceImage() async {
    ui.ImmutableBuffer? buffer;
    ui.ImageDescriptor? descriptor;
    ui.Codec? codec;
    try {
      buffer = await ui.ImmutableBuffer.fromUint8List(widget.imageBytes);
      descriptor = await ui.ImageDescriptor.encoded(buffer);
      final int srcW = descriptor.width;
      final int srcH = descriptor.height;
      if (srcW <= 0 || srcH <= 0) {
        if (mounted) {
          setState(() {
            _loading = false;
            _decodeFailed = true;
          });
        }
        return;
      }

      int? targetWidth;
      int? targetHeight;
      final int maxSide = math.max(srcW, srcH);
      if (maxSide > _maxDecodeDimension) {
        if (srcW >= srcH) {
          targetWidth = _maxDecodeDimension;
        } else {
          targetHeight = _maxDecodeDimension;
        }
      }

      codec = await descriptor.instantiateCodec(
        targetWidth: targetWidth,
        targetHeight: targetHeight,
      );
      final frame = await codec.getNextFrame();
      if (!mounted) {
        frame.image.dispose();
        return;
      }
      setState(() {
        _image = frame.image;
        _loading = false;
        _decodeFailed = false;
      });
    } catch (_) {
      if (mounted) {
        setState(() {
          _loading = false;
          _decodeFailed = true;
        });
      }
    } finally {
      codec?.dispose();
      descriptor?.dispose();
      buffer?.dispose();
    }
  }

  double get _rotatedWidth {
    final img = _image;
    if (img == null) return 1.0;
    return (_quarterTurns % 2 == 0 ? img.width : img.height).toDouble();
  }

  double get _rotatedHeight {
    final img = _image;
    if (img == null) return 1.0;
    return (_quarterTurns % 2 == 0 ? img.height : img.width).toDouble();
  }

  double _baseScaleFor(double cropSide) {
    final rw = _rotatedWidth;
    final rh = _rotatedHeight;
    if (rw <= 0 || rh <= 0 || cropSide <= 0) return 1.0;
    return math.max(cropSide / rw, cropSide / rh);
  }

  Offset _clampOffset(Offset candidate, double zoom, double cropSide) {
    final baseScale = _baseScaleFor(cropSide);
    final dispW = _rotatedWidth * baseScale * zoom;
    final dispH = _rotatedHeight * baseScale * zoom;
    final maxDx = math.max(0.0, (dispW - cropSide) / 2.0);
    final maxDy = math.max(0.0, (dispH - cropSide) / 2.0);
    return Offset(
      candidate.dx.clamp(-maxDx, maxDx),
      candidate.dy.clamp(-maxDy, maxDy),
    );
  }

  void _animateTo(double targetZoom, Offset targetOffset) {
    final clampedZoom = targetZoom.clamp(_minZoom, _maxZoom);
    final clampedOffset = _clampOffset(targetOffset, clampedZoom, _cropSide);
    final curved = CurvedAnimation(
      parent: _snapController,
      curve: Curves.easeOutCubic,
    );
    _zoomAnim = Tween<double>(begin: _zoom, end: clampedZoom).animate(curved);
    _offsetAnim = Tween<Offset>(
      begin: _offset,
      end: clampedOffset,
    ).animate(curved);
    _snapController.forward(from: 0.0);
  }

  void _handleScaleStart(ScaleStartDetails details) {
    if (_image == null || _exporting) return;
    _snapController.stop();
    _gestureStartZoom = _zoom;
    _gestureStartOffset = _offset;
    _gestureStartFocal = details.localFocalPoint;
    if (!_interacting) {
      setState(() => _interacting = true);
    }
  }

  void _handleScaleUpdate(ScaleUpdateDetails details) {
    if (_image == null || _exporting || _viewportSize.isEmpty) return;
    final cropCenter = Offset(
      _viewportSize.width / 2.0,
      _viewportSize.height / 2.0,
    );
    final newZoom = (_gestureStartZoom * details.scale).clamp(
      _minZoom,
      _maxZoom,
    );
    final ratio = newZoom / _gestureStartZoom;
    final f0 = _gestureStartFocal - cropCenter;
    final f1 = details.localFocalPoint - cropCenter;
    final rawOffset = f1 - (f0 - _gestureStartOffset) * ratio;
    final clamped = _clampOffset(rawOffset, newZoom, _cropSide);
    setState(() {
      _zoom = newZoom;
      _offset = clamped;
    });
  }

  void _handleScaleEnd(ScaleEndDetails details) {
    if (_interacting) {
      setState(() => _interacting = false);
    }
  }

  void _handleDoubleTap() {
    if (_image == null || _exporting || _viewportSize.isEmpty) return;
    OsmiumHaptics.selection();
    if (_zoom > 1.05) {
      _animateTo(1.0, Offset.zero);
    } else {
      final cropCenter = Offset(
        _viewportSize.width / 2.0,
        _viewportSize.height / 2.0,
      );
      const targetZoom = 2.2;
      final tapFromCenter = _lastDoubleTapLocal - cropCenter;
      final ratio = targetZoom / _zoom;
      final targetOffset = -(tapFromCenter - _offset) * ratio;
      _animateTo(targetZoom, targetOffset);
    }
  }

  void _handleSliderZoom(double nextZoom) {
    if (_image == null || _exporting) return;
    _snapController.stop();
    final clampedZoom = nextZoom.clamp(_minZoom, _maxZoom);
    final ratio = clampedZoom / _zoom;
    final scaledOffset = _clampOffset(_offset * ratio, clampedZoom, _cropSide);
    setState(() {
      _zoom = clampedZoom;
      _offset = scaledOffset;
    });
  }

  void _rotateClockwise() {
    if (_image == null || _exporting) return;
    OsmiumHaptics.selection();
    _snapController.stop();
    setState(() {
      _quarterTurns = (_quarterTurns + 1) % 4;
      final rotatedOffset = Offset(-_offset.dy, _offset.dx);
      _offset = _clampOffset(rotatedOffset, _zoom, _cropSide);
    });
  }

  void _resetTransform() {
    if (_image == null || _exporting) return;
    OsmiumHaptics.selection();
    if (_quarterTurns != 0) {
      setState(() => _quarterTurns = 0);
    }
    _animateTo(1.0, Offset.zero);
  }

  Future<void> _confirmAndExport() async {
    final img = _image;
    if (img == null || _exporting || _cropSide <= 0) return;
    OsmiumHaptics.confirm();
    setState(() => _exporting = true);
    ui.Image? cropped;
    try {
      final double outSize = _exportSize.toDouble();
      final double baseScale = _baseScaleFor(_cropSide);
      final double exportFactor = outSize / _cropSide;
      final double totalScale = baseScale * _zoom * exportFactor;

      final recorder = ui.PictureRecorder();
      final canvas = Canvas(
        recorder,
        Rect.fromLTWH(0, 0, outSize, outSize),
      );
      // Composite transparent PNGs onto a crisp white background before JPEG
      // compression on the native side.
      canvas.drawRect(
        Rect.fromLTWH(0, 0, outSize, outSize),
        Paint()..color = Colors.white,
      );
      canvas.translate(
        outSize / 2.0 + _offset.dx * exportFactor,
        outSize / 2.0 + _offset.dy * exportFactor,
      );
      canvas.rotate(_quarterTurns * math.pi / 2.0);
      canvas.scale(totalScale);
      canvas.drawImage(
        img,
        Offset(-img.width / 2.0, -img.height / 2.0),
        Paint()
          ..filterQuality = FilterQuality.high
          ..isAntiAlias = true,
      );

      final picture = recorder.endRecording();
      cropped = await picture.toImage(_exportSize, _exportSize);
      picture.dispose();
      final byteData = await cropped.toByteData(
        format: ui.ImageByteFormat.png,
      );
      if (!mounted) return;
      final bytes = byteData?.buffer.asUint8List();
      if (bytes == null || bytes.isEmpty) {
        setState(() => _exporting = false);
        return;
      }
      Navigator.of(context).pop<Uint8List>(bytes);
    } catch (_) {
      if (mounted) {
        setState(() => _exporting = false);
      }
    } finally {
      cropped?.dispose();
    }
  }

  @override
  Widget build(BuildContext context) {
    final l10n = context.l10n;
    final accent = OsmiumColors.brand(true);
    final onAccent = OsmiumColors.accent.onBrandDark;
    final bool canInteract = !_loading && !_decodeFailed && _image != null;

    return AnnotatedRegion<SystemUiOverlayStyle>(
      value: SystemUiOverlayStyle.light,
      child: Scaffold(
        backgroundColor: const Color(0xFF0A0C10),
        body: SafeArea(
          child: Column(
            children: [
              // Top bar
              Padding(
                padding: const EdgeInsets.fromLTRB(8, 6, 8, 4),
                child: Row(
                  children: [
                    IconButton(
                      onPressed: _exporting
                          ? null
                          : () => Navigator.of(context).pop(),
                      icon: const Icon(
                        Icons.close_rounded,
                        color: Colors.white,
                        size: 24,
                      ),
                      tooltip: l10n.cropAvatarCancel,
                    ),
                    Expanded(
                      child: Text(
                        l10n.cropAvatarTitle,
                        textAlign: TextAlign.center,
                        style: const TextStyle(
                          fontFamily: OsmiumTheme.fontFamily,
                          fontSize: 17,
                          fontWeight: FontWeight.w600,
                          color: Colors.white,
                        ),
                      ),
                    ),
                    TextButton(
                      onPressed: canInteract && !_exporting
                          ? _resetTransform
                          : null,
                      child: Text(
                        l10n.cropAvatarReset,
                        style: TextStyle(
                          fontFamily: OsmiumTheme.fontFamily,
                          fontSize: 14,
                          fontWeight: FontWeight.w500,
                          color: canInteract
                              ? Colors.white.withValues(alpha: 0.78)
                              : Colors.white.withValues(alpha: 0.28),
                        ),
                      ),
                    ),
                  ],
                ),
              ),

              // Main interactive crop viewport
              Expanded(
                child: LayoutBuilder(
                  builder: (context, constraints) {
                    final viewSize = Size(
                      constraints.maxWidth,
                      constraints.maxHeight,
                    );
                    final nextCropSide = (math.min(
                              viewSize.width,
                              viewSize.height,
                            ) -
                            44.0)
                        .clamp(180.0, 360.0);
                    if (_viewportSize != viewSize ||
                        _cropSide != nextCropSide) {
                      _viewportSize = viewSize;
                      _cropSide = nextCropSide;
                      if (_image != null) {
                        _offset = _clampOffset(_offset, _zoom, _cropSide);
                      }
                    }

                    if (_loading) {
                      return const Center(
                        child: CircularProgressIndicator(
                          strokeWidth: 2.4,
                          color: Colors.white,
                        ),
                      );
                    }
                    if (_decodeFailed || _image == null) {
                      return Center(
                        child: Padding(
                          padding: const EdgeInsets.symmetric(horizontal: 28),
                          child: Column(
                            mainAxisSize: MainAxisSize.min,
                            children: [
                              Icon(
                                Icons.broken_image_outlined,
                                size: 42,
                                color: Colors.white.withValues(alpha: 0.55),
                              ),
                              const SizedBox(height: 12),
                              Text(
                                l10n.couldnTReadTheSelectedImage,
                                textAlign: TextAlign.center,
                                style: TextStyle(
                                  fontFamily: OsmiumTheme.fontFamily,
                                  fontSize: 14.5,
                                  color: Colors.white.withValues(alpha: 0.8),
                                ),
                              ),
                            ],
                          ),
                        ),
                      );
                    }

                    return GestureDetector(
                      behavior: HitTestBehavior.opaque,
                      onDoubleTapDown: (d) =>
                          _lastDoubleTapLocal = d.localPosition,
                      onDoubleTap: _handleDoubleTap,
                      onScaleStart: _handleScaleStart,
                      onScaleUpdate: _handleScaleUpdate,
                      onScaleEnd: _handleScaleEnd,
                      child: ClipRect(
                        child: CustomPaint(
                          size: viewSize,
                          painter: _AvatarCropPainter(
                            image: _image!,
                            cropSide: _cropSide,
                            baseScale: _baseScaleFor(_cropSide),
                            zoom: _zoom,
                            offset: _offset,
                            quarterTurns: _quarterTurns,
                            showGrid: _interacting,
                            accentColor: accent,
                          ),
                        ),
                      ),
                    );
                  },
                ),
              ),

              // Hint + Controls + Action Buttons
              Container(
                padding: const EdgeInsets.fromLTRB(20, 10, 20, 16),
                decoration: BoxDecoration(
                  color: const Color(0xFF11141B),
                  border: Border(
                    top: BorderSide(
                      color: Colors.white.withValues(alpha: 0.08),
                      width: 0.8,
                    ),
                  ),
                ),
                child: Column(
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    Text(
                      l10n.cropAvatarHint,
                      style: TextStyle(
                        fontFamily: OsmiumTheme.fontFamily,
                        fontSize: 12.5,
                        color: Colors.white.withValues(alpha: 0.56),
                      ),
                    ),
                    const SizedBox(height: 8),
                    Row(
                      children: [
                        Icon(
                          Icons.zoom_out_rounded,
                          size: 18,
                          color: Colors.white.withValues(alpha: 0.62),
                        ),
                        Expanded(
                          child: SliderTheme(
                            data: SliderTheme.of(context).copyWith(
                              activeTrackColor: accent,
                              inactiveTrackColor: Colors.white.withValues(
                                alpha: 0.16,
                              ),
                              thumbColor: Colors.white,
                              overlayColor: accent.withValues(alpha: 0.22),
                              trackHeight: 3.0,
                              thumbShape: const RoundSliderThumbShape(
                                enabledThumbRadius: 7.5,
                              ),
                            ),
                            child: Slider(
                              value: _zoom.clamp(_minZoom, _maxZoom),
                              min: _minZoom,
                              max: _maxZoom,
                              onChanged: canInteract && !_exporting
                                  ? _handleSliderZoom
                                  : null,
                            ),
                          ),
                        ),
                        Icon(
                          Icons.zoom_in_rounded,
                          size: 18,
                          color: Colors.white.withValues(alpha: 0.62),
                        ),
                        const SizedBox(width: 8),
                        _CropIconChip(
                          icon: Icons.rotate_90_degrees_cw_rounded,
                          label: l10n.cropAvatarRotate,
                          onTap: canInteract && !_exporting
                              ? _rotateClockwise
                              : null,
                        ),
                      ],
                    ),
                    const SizedBox(height: 12),
                    Row(
                      children: [
                        Expanded(
                          child: SizedBox(
                            height: 46,
                            child: OutlinedButton(
                              onPressed: _exporting
                                  ? null
                                  : () => Navigator.of(context).pop(),
                              style: OutlinedButton.styleFrom(
                                foregroundColor: Colors.white,
                                side: BorderSide(
                                  color: Colors.white.withValues(alpha: 0.18),
                                ),
                                shape: RoundedRectangleBorder(
                                  borderRadius: BorderRadius.circular(14),
                                ),
                              ),
                              child: Text(
                                l10n.cropAvatarCancel,
                                style: const TextStyle(
                                  fontFamily: OsmiumTheme.fontFamily,
                                  fontSize: 15,
                                  fontWeight: FontWeight.w500,
                                ),
                              ),
                            ),
                          ),
                        ),
                        const SizedBox(width: 12),
                        Expanded(
                          flex: 2,
                          child: SizedBox(
                            height: 46,
                            child: FilledButton(
                              onPressed: canInteract && !_exporting
                                  ? _confirmAndExport
                                  : null,
                              style: FilledButton.styleFrom(
                                backgroundColor: accent,
                                foregroundColor: onAccent,
                                disabledBackgroundColor: accent.withValues(
                                  alpha: 0.35,
                                ),
                                shape: RoundedRectangleBorder(
                                  borderRadius: BorderRadius.circular(14),
                                ),
                              ),
                              child: _exporting
                                  ? SizedBox(
                                      width: 18,
                                      height: 18,
                                      child: CircularProgressIndicator(
                                        strokeWidth: 2.2,
                                        color: onAccent,
                                      ),
                                    )
                                  : Text(
                                      l10n.cropAvatarConfirm,
                                      style: const TextStyle(
                                        fontFamily: OsmiumTheme.fontFamily,
                                        fontSize: 15,
                                        fontWeight: FontWeight.w600,
                                      ),
                                    ),
                            ),
                          ),
                        ),
                      ],
                    ),
                  ],
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _CropIconChip extends StatelessWidget {
  const _CropIconChip({
    required this.icon,
    required this.label,
    required this.onTap,
  });

  final IconData icon;
  final String label;
  final VoidCallback? onTap;

  @override
  Widget build(BuildContext context) {
    final bool enabled = onTap != null;
    return Material(
      color: Colors.white.withValues(alpha: enabled ? 0.10 : 0.04),
      borderRadius: BorderRadius.circular(12),
      child: InkWell(
        onTap: onTap,
        borderRadius: BorderRadius.circular(12),
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 11, vertical: 8),
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: [
              Icon(
                icon,
                size: 16,
                color: Colors.white.withValues(alpha: enabled ? 0.92 : 0.35),
              ),
              const SizedBox(width: 5),
              Text(
                label,
                style: TextStyle(
                  fontFamily: OsmiumTheme.fontFamily,
                  fontSize: 12.5,
                  fontWeight: FontWeight.w500,
                  color: Colors.white.withValues(alpha: enabled ? 0.92 : 0.35),
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _AvatarCropPainter extends CustomPainter {
  const _AvatarCropPainter({
    required this.image,
    required this.cropSide,
    required this.baseScale,
    required this.zoom,
    required this.offset,
    required this.quarterTurns,
    required this.showGrid,
    required this.accentColor,
  });

  final ui.Image image;
  final double cropSide;
  final double baseScale;
  final double zoom;
  final Offset offset;
  final int quarterTurns;
  final bool showGrid;
  final Color accentColor;

  @override
  void paint(Canvas canvas, Size size) {
    final center = Offset(size.width / 2.0, size.height / 2.0);
    final cropRect = Rect.fromCenter(
      center: center,
      width: cropSide,
      height: cropSide,
    );

    // 1. Draw the transformed source image.
    canvas.save();
    canvas.translate(center.dx + offset.dx, center.dy + offset.dy);
    canvas.rotate(quarterTurns * math.pi / 2.0);
    canvas.scale(baseScale * zoom);
    canvas.drawImage(
      image,
      Offset(-image.width / 2.0, -image.height / 2.0),
      Paint()
        ..filterQuality = showGrid ? FilterQuality.medium : FilterQuality.high
        ..isAntiAlias = true,
    );
    canvas.restore();

    // 2. Dark scrim outside the 1:1 square crop box.
    final outerPath = Path()
      ..fillType = PathFillType.evenOdd
      ..addRect(Offset.zero & size)
      ..addRect(cropRect);
    canvas.drawPath(
      outerPath,
      Paint()..color = Colors.black.withValues(alpha: 0.66),
    );

    // 3. Subtle secondary scrim in the four corners between square & circle
    // so users see the exact final circular avatar silhouette while still
    // seeing the 1:1 square framing.
    final cornerPath = Path()
      ..fillType = PathFillType.evenOdd
      ..addRect(cropRect)
      ..addOval(cropRect);
    canvas.drawPath(
      cornerPath,
      Paint()..color = Colors.black.withValues(alpha: 0.36),
    );

    // 4. Rule-of-thirds grid inside the crop square while interacting.
    if (showGrid) {
      final gridPaint = Paint()
        ..color = Colors.white.withValues(alpha: 0.30)
        ..strokeWidth = 0.8;
      final third = cropSide / 3.0;
      for (int i = 1; i <= 2; i++) {
        final x = cropRect.left + third * i;
        final y = cropRect.top + third * i;
        canvas.drawLine(
          Offset(x, cropRect.top),
          Offset(x, cropRect.bottom),
          gridPaint,
        );
        canvas.drawLine(
          Offset(cropRect.left, y),
          Offset(cropRect.right, y),
          gridPaint,
        );
      }
    }

    // 5. Crisp 1:1 square outline + corner brackets + circular avatar guide.
    canvas.drawRect(
      cropRect,
      Paint()
        ..color = Colors.white.withValues(alpha: 0.36)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );

    canvas.drawOval(
      cropRect,
      Paint()
        ..color = Colors.white.withValues(alpha: 0.90)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.4,
    );

    const double cornerLen = 18.0;
    final bracketPaint = Paint()
      ..color = showGrid ? accentColor : Colors.white
      ..style = PaintingStyle.stroke
      ..strokeWidth = 2.6
      ..strokeCap = StrokeCap.square;

    // Top-left
    canvas.drawPath(
      Path()
        ..moveTo(cropRect.left, cropRect.top + cornerLen)
        ..lineTo(cropRect.left, cropRect.top)
        ..lineTo(cropRect.left + cornerLen, cropRect.top),
      bracketPaint,
    );
    // Top-right
    canvas.drawPath(
      Path()
        ..moveTo(cropRect.right - cornerLen, cropRect.top)
        ..lineTo(cropRect.right, cropRect.top)
        ..lineTo(cropRect.right, cropRect.top + cornerLen),
      bracketPaint,
    );
    // Bottom-left
    canvas.drawPath(
      Path()
        ..moveTo(cropRect.left, cropRect.bottom - cornerLen)
        ..lineTo(cropRect.left, cropRect.bottom)
        ..lineTo(cropRect.left + cornerLen, cropRect.bottom),
      bracketPaint,
    );
    // Bottom-right
    canvas.drawPath(
      Path()
        ..moveTo(cropRect.right - cornerLen, cropRect.bottom)
        ..lineTo(cropRect.right, cropRect.bottom)
        ..lineTo(cropRect.right, cropRect.bottom - cornerLen),
      bracketPaint,
    );
  }

  @override
  bool shouldRepaint(_AvatarCropPainter oldDelegate) {
    return oldDelegate.image != image ||
        oldDelegate.cropSide != cropSide ||
        oldDelegate.baseScale != baseScale ||
        oldDelegate.zoom != zoom ||
        oldDelegate.offset != offset ||
        oldDelegate.quarterTurns != quarterTurns ||
        oldDelegate.showGrid != showGrid ||
        oldDelegate.accentColor != accentColor;
  }
}
