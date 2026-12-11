import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';

import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/models/osmium_settings.dart';
import 'package:osmium_mobile/core/models/stream_display_options.dart';
import 'package:osmium_mobile/core/theme/osmium_motion.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';

class MobilePullToRefresh extends StatefulWidget {
  const MobilePullToRefresh({
    super.key,
    required this.onRefresh,
    required this.child,
    this.topInset = 0,
  });

  static const physics = AlwaysScrollableScrollPhysics(
    parent: ClampingScrollPhysics(),
  );

  final Future<void> Function() onRefresh;
  final Widget child;
  final double topInset;

  @override
  State<MobilePullToRefresh> createState() => _MobilePullToRefreshState();
}

class _MobilePullToRefreshState extends State<MobilePullToRefresh> {
  bool _refreshing = false;
  bool _failed = false;

  Future<void> _refresh() async {
    if (_refreshing) return;
    setState(() {
      _refreshing = true;
      _failed = false;
    });
    try {
      await widget.onRefresh();
    } catch (error, stack) {
      _failed = true;
      FlutterError.reportError(
        FlutterErrorDetails(exception: error, stack: stack),
      );
    } finally {
      if (mounted) setState(() => _refreshing = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final l10n = context.l10n;
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return MiuixPullToRefresh(
      isRefreshing: _refreshing,
      onRefresh: _refresh,
      contentPadding: EdgeInsets.only(top: widget.topInset),
      color: OsmiumColors.brand(isDark),
      refreshTexts: [
        l10n.pullToRefresh,
        l10n.releaseToRefresh,
        l10n.refreshing,
        _failed ? '' : l10n.refreshed,
      ],
      child: ScrollConfiguration(
        behavior: ScrollConfiguration.of(context).copyWith(overscroll: false),
        child: widget.child,
      ),
    );
  }
}

/// Clean rounded card (#FFFFFF in light mode, 14dp corner radius, subtle airy
/// elevation, zero heavy borders).
class MobileCard extends StatelessWidget {
  const MobileCard({
    super.key,
    required this.child,
    this.radius = 14,
    this.padding = EdgeInsets.zero,
    this.color,
    this.onTap,
    this.onLongPress,
    this.clipBehavior = Clip.antiAlias,
    this.showShadow = true,
  });

  final Widget child;
  final double radius;
  final EdgeInsetsGeometry padding;
  final Color? color;
  final VoidCallback? onTap;
  final VoidCallback? onLongPress;
  final Clip clipBehavior;
  final bool showShadow;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final bg = color ?? OsmiumColors.cardBg(isDark);
    final br = BorderRadius.circular(radius);

    Widget body = Padding(padding: padding, child: child);
    if (onTap != null || onLongPress != null) {
      body = Material(
        color: Colors.transparent,
        child: InkWell(
          onTap: onTap,
          onLongPress: onLongPress,
          borderRadius: br,
          splashColor: (isDark ? Colors.white : Colors.black).withValues(
            alpha: 0.04,
          ),
          highlightColor: (isDark ? Colors.white : Colors.black).withValues(
            alpha: 0.03,
          ),
          child: body,
        ),
      );
    }

    return Container(
      decoration: BoxDecoration(
        color: bg,
        borderRadius: br,
        boxShadow: showShadow
            ? [
                BoxShadow(
                  color: OsmiumColors.cardShadow(isDark),
                  blurRadius: 12,
                  offset: const Offset(0, 2),
                ),
              ]
            : null,
      ),
      child: ClipRRect(
        borderRadius: br,
        clipBehavior: clipBehavior,
        child: body,
      ),
    );
  }
}

/// Hairline horizontal divider inside [MobileCard].
class MobileDivider extends StatelessWidget {
  const MobileDivider({super.key, this.indent = 16, this.endIndent = 16});

  final double indent;
  final double endIndent;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return Padding(
      padding: EdgeInsets.only(left: indent, right: endIndent),
      child: Container(height: 0.65, color: OsmiumColors.divider(isDark)),
    );
  }
}

/// Top-level tab header with bold 24sp left-aligned title and optional right
/// soft pill action.
class MobilePageHeader extends StatelessWidget {
  const MobilePageHeader({
    super.key,
    required this.title,
    this.trailing,
    this.padding = const EdgeInsets.fromLTRB(16, 12, 16, 12),
  });

  final String title;
  final Widget? trailing;
  final EdgeInsetsGeometry padding;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return Padding(
      padding: padding,
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.center,
        children: [
          Expanded(
            child: Text(
              title,
              maxLines: 1,
              overflow: TextOverflow.ellipsis,
              style: TextStyle(
                fontFamily: OsmiumTheme.fontFamily,
                fontSize: 24,
                fontWeight: FontWeight.w700,
                height: 1.2,
                color: OsmiumColors.textPrimary(isDark),
              ),
            ),
          ),
          if (trailing != null) ...[const SizedBox(width: 12), trailing!],
        ],
      ),
    );
  }
}

/// Flat sub-page app bar with thin back chevron, centered or left-aligned title,
/// optional inline status pill and right actions.
class MobileTopBar extends StatelessWidget {
  const MobileTopBar({
    super.key,
    required this.title,
    this.onBack,
    this.leadingBadge,
    this.centerTitle = true,
    this.trailing,
    this.backgroundColor,
  });

  final String title;
  final VoidCallback? onBack;
  final Widget? leadingBadge;
  final bool centerTitle;
  final Widget? trailing;
  final Color? backgroundColor;

  static const double barHeight = 52;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final topPad = MediaQuery.paddingOf(context).top;
    final fg = OsmiumColors.textPrimary(isDark);

    return Container(
      color: backgroundColor ?? OsmiumColors.pageBg(isDark),
      padding: EdgeInsets.only(top: topPad),
      child: SizedBox(
        height: barHeight,
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 6),
          child: Stack(
            alignment: Alignment.center,
            children: [
              Row(
                children: [
                  _ThinBackButton(
                    color: fg,
                    onTap: onBack ?? () => Navigator.of(context).maybePop(),
                  ),
                  if (!centerTitle) ...[
                    if (leadingBadge != null) ...[
                      leadingBadge!,
                      const SizedBox(width: 10),
                    ],
                    Expanded(
                      child: Text(
                        title,
                        maxLines: 1,
                        overflow: TextOverflow.ellipsis,
                        style: TextStyle(
                          fontFamily: OsmiumTheme.fontFamily,
                          fontSize: 19,
                          fontWeight: FontWeight.w700,
                          color: fg,
                        ),
                      ),
                    ),
                  ] else
                    const Spacer(),
                  ?trailing,
                ],
              ),
              if (centerTitle)
                IgnorePointer(
                  child: Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 64),
                    child: Text(
                      title,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      textAlign: TextAlign.center,
                      style: TextStyle(
                        fontFamily: OsmiumTheme.fontFamily,
                        fontSize: 18,
                        fontWeight: FontWeight.w600,
                        color: fg,
                      ),
                    ),
                  ),
                ),
            ],
          ),
        ),
      ),
    );
  }
}

class _ThinBackButton extends StatelessWidget {
  const _ThinBackButton({required this.color, required this.onTap});

  final Color color;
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
        width: 44,
        height: 44,
        child: Center(
          child: Icon(Icons.arrow_back_ios_new_rounded, size: 19, color: color),
        ),
      ),
    );
  }
}

/// Soft rounded pill button (e.g. device filter pill on Devices tab).
class MobilePillButton extends StatelessWidget {
  const MobilePillButton({
    super.key,
    required this.label,
    required this.onTap,
    this.icon,
    this.active = false,
  });

  final String label;
  final VoidCallback onTap;
  final IconData? icon;
  final bool active;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final bg = active
        ? OsmiumColors.brand(isDark).withValues(alpha: isDark ? 0.22 : 0.12)
        : OsmiumColors.pillBg(isDark);
    final fg = active
        ? OsmiumColors.brand(isDark)
        : OsmiumColors.textPrimary(isDark);

    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: () {
        OsmiumHaptics.selection();
        onTap();
      },
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 13, vertical: 7),
        decoration: BoxDecoration(
          color: bg,
          borderRadius: BorderRadius.circular(999),
        ),
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            if (icon != null) ...[
              Icon(icon, size: 16, color: fg),
              const SizedBox(width: 5),
            ],
            Text(
              label,
              style: TextStyle(
                fontFamily: OsmiumTheme.fontFamily,
                fontSize: 13.5,
                fontWeight: FontWeight.w500,
                color: fg,
              ),
            ),
          ],
        ),
      ),
    );
  }
}

/// Crisp capsule toggle switch used across settings and in-session panels.
class MobileSwitch extends StatelessWidget {
  const MobileSwitch({
    super.key,
    required this.value,
    required this.onChanged,
    this.darkSurface = false,
  });

  final bool value;
  final ValueChanged<bool>? onChanged;
  final bool darkSurface;

  @override
  Widget build(BuildContext context) {
    final isDark = darkSurface || Theme.of(context).brightness == Brightness.dark;
    final activeTrack = isDark
        ? OsmiumColors.brandDark
        : OsmiumColors.brandLight;
    final activeThumb = OsmiumColors.onBrandFor(isDark);
    final inactiveTrack = darkSurface
        ? const Color(0xFF363A44)
        : (isDark ? const Color(0xFF343844) : const Color(0xFFE3E6EC));
    final enabled = onChanged != null;

    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: enabled
          ? () {
              OsmiumHaptics.selection();
              onChanged!(!value);
            }
          : null,
      child: Opacity(
        opacity: enabled ? 1.0 : 0.45,
        child: AnimatedContainer(
          duration: const Duration(milliseconds: 190),
          curve: Curves.easeOutCubic,
          width: 48,
          height: 28,
          padding: const EdgeInsets.all(2.5),
          decoration: BoxDecoration(
            color: value ? activeTrack : inactiveTrack,
            borderRadius: BorderRadius.circular(14),
          ),
          child: AnimatedAlign(
            duration: const Duration(milliseconds: 190),
            curve: Curves.easeOutCubic,
            alignment: value ? Alignment.centerRight : Alignment.centerLeft,
            child: Container(
              width: 23,
              height: 23,
              decoration: BoxDecoration(
                color: value ? activeThumb : Colors.white,
                shape: BoxShape.circle,
                boxShadow: const [
                  BoxShadow(
                    color: Color(0x22000000),
                    blurRadius: 4,
                    offset: Offset(0, 1.5),
                  ),
                ],
              ),
            ),
          ),
        ),
      ),
    );
  }
}

/// Clean menu/settings list row with icon, title, trailing info and chevron.
class MobileListTile extends StatelessWidget {
  const MobileListTile({
    super.key,
    required this.title,
    this.subtitle,
    this.icon,
    this.leading,
    this.trailingText,
    this.trailing,
    this.badgeCount = 0,
    this.showBadgeDot = false,
    this.showChevron = true,
    this.enabled = true,
    this.danger = false,
    this.onTap,
    this.padding = const EdgeInsets.symmetric(horizontal: 16, vertical: 15),
  });

  final String title;
  final String? subtitle;
  final IconData? icon;
  final Widget? leading;
  final String? trailingText;
  final Widget? trailing;
  final int badgeCount;
  final bool showBadgeDot;
  final bool showChevron;
  final bool enabled;
  final bool danger;
  final VoidCallback? onTap;
  final EdgeInsetsGeometry padding;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final primaryFg = !enabled
        ? OsmiumColors.textMuted(isDark)
        : danger
        ? OsmiumColors.dangerFg(isDark)
        : OsmiumColors.textPrimary(isDark);
    final iconFg = !enabled
        ? OsmiumColors.textMuted(isDark)
        : danger
        ? OsmiumColors.dangerFg(isDark)
        : OsmiumColors.textPrimary(isDark).withValues(alpha: 0.84);

    return Material(
      color: Colors.transparent,
      child: InkWell(
        onTap: enabled && onTap != null
            ? () {
                OsmiumHaptics.selection();
                onTap!();
              }
            : null,
        splashColor: (isDark ? Colors.white : Colors.black).withValues(
          alpha: 0.04,
        ),
        highlightColor: (isDark ? Colors.white : Colors.black).withValues(
          alpha: 0.03,
        ),
        child: Padding(
          padding: padding,
          child: Row(
            children: [
              if (leading != null) ...[
                leading!,
                const SizedBox(width: 14),
              ] else if (icon != null) ...[
                Icon(icon, size: 22, color: iconFg),
                const SizedBox(width: 14),
              ],
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    Text(
                      title,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: TextStyle(
                        fontFamily: OsmiumTheme.fontFamily,
                        fontSize: 15.5,
                        fontWeight: FontWeight.w500,
                        color: primaryFg,
                      ),
                    ),
                    if (subtitle != null && subtitle!.isNotEmpty) ...[
                      const SizedBox(height: 3),
                      Text(
                        subtitle!,
                        maxLines: 2,
                        overflow: TextOverflow.ellipsis,
                        style: TextStyle(
                          fontFamily: OsmiumTheme.fontFamily,
                          fontSize: 12.5,
                          height: 1.35,
                          color: OsmiumColors.textSecondary(isDark),
                        ),
                      ),
                    ],
                  ],
                ),
              ),
              if (badgeCount > 0) ...[
                const SizedBox(width: 8),
                Container(
                  constraints: const BoxConstraints(minWidth: 20, minHeight: 20),
                  padding: const EdgeInsets.symmetric(horizontal: 6),
                  alignment: Alignment.center,
                  decoration: const BoxDecoration(
                    color: Color(0xFFE53935),
                    shape: BoxShape.circle,
                  ),
                  child: Text(
                    badgeCount > 99 ? '99+' : '$badgeCount',
                    style: const TextStyle(
                      fontFamily: OsmiumTheme.fontFamily,
                      fontSize: 11,
                      fontWeight: FontWeight.w600,
                      color: Colors.white,
                    ),
                  ),
                ),
              ] else if (showBadgeDot) ...[
                const SizedBox(width: 8),
                Container(
                  width: 8,
                  height: 8,
                  decoration: const BoxDecoration(
                    color: Color(0xFFE53935),
                    shape: BoxShape.circle,
                  ),
                ),
              ],
              if (trailingText != null && trailingText!.isNotEmpty) ...[
                const SizedBox(width: 8),
                ConstrainedBox(
                  constraints: const BoxConstraints(maxWidth: 140),
                  child: Text(
                    trailingText!,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    textAlign: TextAlign.end,
                    style: TextStyle(
                      fontFamily: OsmiumTheme.fontFamily,
                      fontSize: 13.5,
                      color: OsmiumColors.textSecondary(isDark),
                    ),
                  ),
                ),
              ],
              if (trailing != null) ...[
                const SizedBox(width: 8),
                trailing!,
              ],
              if (showChevron) ...[
                const SizedBox(width: 6),
                Icon(
                  Icons.chevron_right_rounded,
                  size: 19,
                  color: OsmiumColors.chevron(isDark),
                ),
              ],
            ],
          ),
        ),
      ),
    );
  }
}

/// Full-width white card button with centered danger/accent text (e.g. sign out).
class MobileBottomActionButton extends StatelessWidget {
  const MobileBottomActionButton({
    super.key,
    required this.label,
    required this.onTap,
    this.danger = true,
  });

  final String label;
  final VoidCallback onTap;
  final bool danger;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return MobileCard(
      radius: 12,
      onTap: () {
        OsmiumHaptics.selection();
        onTap();
      },
      child: SizedBox(
        height: 52,
        width: double.infinity,
        child: Center(
          child: Text(
            label,
            style: TextStyle(
              fontFamily: OsmiumTheme.fontFamily,
              fontSize: 16,
              fontWeight: FontWeight.w500,
              color: danger
                  ? OsmiumColors.dangerFg(isDark)
                  : OsmiumColors.brand(isDark),
            ),
          ),
        ),
      ),
    );
  }
}

/// Clean plain-text online/busy/offline status indicator (no capsule box).
class MobileOnlineBadge extends StatelessWidget {
  const MobileOnlineBadge({
    super.key,
    required this.online,
    this.controlled = false,
    this.compact = false,
    this.onlineLabel,
    this.controlledLabel,
    this.offlineLabel,
  });

  final bool online;
  final bool controlled;
  final bool compact;
  final String? onlineLabel;
  final String? controlledLabel;
  final String? offlineLabel;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final isZh = Localizations.localeOf(context).languageCode == 'zh';
    final Color dotColor;
    final Color textColor;
    final String label;
    if (!online) {
      dotColor = OsmiumColors.offlineDot;
      textColor = compact ? Colors.white : OsmiumColors.textSecondary(isDark);
      label = offlineLabel ?? (isZh ? '离线' : 'Offline');
    } else if (controlled) {
      dotColor = OsmiumColors.busyDot;
      textColor = compact ? Colors.white : OsmiumColors.warnFg(isDark);
      label = controlledLabel ?? (isZh ? '受控中' : 'In use');
    } else {
      dotColor = OsmiumColors.onlineDot;
      textColor = compact ? Colors.white : OsmiumColors.onlineFg(isDark);
      label = onlineLabel ?? (isZh ? '在线' : 'Online');
    }

    return Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        Container(
          width: compact ? 6 : 7,
          height: compact ? 6 : 7,
          decoration: BoxDecoration(
            color: dotColor,
            shape: BoxShape.circle,
            boxShadow: compact
                ? const [
                    BoxShadow(
                      color: Color(0x88000000),
                      blurRadius: 4,
                      offset: Offset(0, 1),
                    ),
                  ]
                : null,
          ),
        ),
        SizedBox(width: compact ? 4 : 5),
        Text(
          label,
          style: TextStyle(
            fontFamily: OsmiumTheme.fontFamily,
            fontSize: compact ? 11.5 : 13,
            fontWeight: FontWeight.w600,
            height: 1.15,
            color: textColor,
            shadows: compact
                ? const [
                    Shadow(
                      color: Color(0xB8000000),
                      blurRadius: 6,
                      offset: Offset(0, 1),
                    ),
                  ]
                : null,
          ),
        ),
      ],
    );
  }
}

/// Crisp OS platform rounded-square badge (Windows 4-pane, macOS, Linux, Mobile).
class MobileOsBadge extends StatelessWidget {
  const MobileOsBadge({
    super.key,
    required this.osVersion,
    required this.online,
    this.size = 20,
  });

  final String osVersion;
  final bool online;
  final double size;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final lower = osVersion.toLowerCase();
    final bg = online
        ? OsmiumColors.brandLight
        : (isDark ? const Color(0xFF474D5B) : const Color(0xFFB5BAC5));
    final fg = online ? OsmiumColors.onBrand : Colors.white;

    if (lower.contains('mac') ||
        lower.contains('darwin') ||
        lower.contains('ios')) {
      return Container(
        width: size,
        height: size,
        decoration: BoxDecoration(
          color: bg,
          borderRadius: BorderRadius.circular(size * 0.24),
        ),
        alignment: Alignment.center,
        child: Icon(
          Icons.laptop_mac_rounded,
          size: size * 0.68,
          color: fg,
        ),
      );
    }
    if (lower.contains('linux') || lower.contains('ubuntu')) {
      return Container(
        width: size,
        height: size,
        decoration: BoxDecoration(
          color: bg,
          borderRadius: BorderRadius.circular(size * 0.24),
        ),
        alignment: Alignment.center,
        child: Icon(
          Icons.terminal_rounded,
          size: size * 0.68,
          color: fg,
        ),
      );
    }
    if (lower.contains('android') || lower.contains('harmony')) {
      return Container(
        width: size,
        height: size,
        decoration: BoxDecoration(
          color: bg,
          borderRadius: BorderRadius.circular(size * 0.24),
        ),
        alignment: Alignment.center,
        child: Icon(
          Icons.smartphone_rounded,
          size: size * 0.68,
          color: fg,
        ),
      );
    }

    return CustomPaint(
      size: Size.square(size),
      painter: _WindowsBadgePainter(color: bg, glyph: fg),
    );
  }
}

class _WindowsBadgePainter extends CustomPainter {
  const _WindowsBadgePainter({required this.color, required this.glyph});

  final Color color;
  final Color glyph;

  @override
  void paint(Canvas canvas, Size size) {
    final r = size.width * 0.22;
    final bgRect = RRect.fromRectAndRadius(
      Offset.zero & size,
      Radius.circular(r),
    );
    canvas.drawRRect(bgRect, Paint()..color = color);

    final inset = size.width * 0.22;
    final gap = size.width * 0.08;
    final cell = (size.width - inset * 2 - gap) / 2;
    final cellRadius = Radius.circular(size.width * 0.05);
    final glyphPaint = Paint()..color = glyph;

    for (var row = 0; row < 2; row++) {
      for (var col = 0; col < 2; col++) {
        final left = inset + col * (cell + gap);
        final top = inset + row * (cell + gap);
        canvas.drawRRect(
          RRect.fromRectAndRadius(
            Rect.fromLTWH(left, top, cell, cell),
            cellRadius,
          ),
          glyphPaint,
        );
      }
    }
  }

  @override
  bool shouldRepaint(covariant _WindowsBadgePainter oldDelegate) =>
      oldDelegate.color != color || oldDelegate.glyph != glyph;
}

class MobileWallpaperBackdrop extends StatelessWidget {
  const MobileWallpaperBackdrop({
    super.key,
    required this.online,
    required this.isDesktop,
    this.controlled = false,
  });

  final bool online;
  final bool isDesktop;
  final bool controlled;

  @override
  Widget build(BuildContext context) {
    final fallback = RepaintBoundary(
      child: CustomPaint(
        painter: _BloomWallpaperPainter(
          online: online,
          controlled: controlled,
        ),
        child: const SizedBox.expand(),
      ),
    );
    if (!Platform.isAndroid || !isDesktop) return fallback;

    final wallpaper = Image.asset(
      'assets/images/windows_default_wallpaper.jpg',
      fit: BoxFit.cover,
      cacheWidth: 1280,
      excludeFromSemantics: true,
      errorBuilder: (_, _, _) => fallback,
    );
    if (online) return wallpaper;
    return ColorFiltered(
      colorFilter: OsmiumColors.grayscaleFilter,
      child: wallpaper,
    );
  }
}

class _BloomWallpaperPainter extends CustomPainter {
  const _BloomWallpaperPainter({
    required this.online,
    required this.controlled,
  });

  final bool online;
  final bool controlled;

  @override
  void paint(Canvas canvas, Size size) {
    final rect = Offset.zero & size;
    final baseColors = !online
        ? const [Color(0xFF4B515E), Color(0xFF3E4450)]
        : controlled
        ? const [Color(0xFF2B2118), Color(0xFF47301C)]
        : const [Color(0xFF102548), Color(0xFF1A3A6E)];

    canvas.drawRect(
      rect,
      Paint()
        ..shader = LinearGradient(
          begin: Alignment.topLeft,
          end: Alignment.bottomRight,
          colors: baseColors,
        ).createShader(rect),
    );

    final cx = size.width * 0.50;
    final cy = size.height * 0.56;
    final r = math.min(size.width, size.height) * 0.58;

    final petalColors = !online
        ? const [Color(0xFF5D7CF6), Color(0xFF3F5EDB), Color(0xFF283E9E)]
        : controlled
        ? const [Color(0xFFFBBF24), Color(0xFFF59E0B), Color(0xFFB45309)]
        : const [Color(0xFF7CC4FF), Color(0xFF3A86FF), Color(0xFF1E4FD6)];

    for (var i = 0; i < 3; i++) {
      final scale = 1.0 - i * 0.18;
      final angle = -0.35 + i * 0.36;
      canvas.save();
      canvas.translate(cx + (i - 1) * r * 0.12, cy - i * r * 0.04);
      canvas.rotate(angle);
      final oval = Rect.fromCenter(
        center: Offset.zero,
        width: r * 1.45 * scale,
        height: r * 0.92 * scale,
      );
      canvas.drawOval(
        oval,
        Paint()
          ..shader = RadialGradient(
            center: const Alignment(-0.25, -0.35),
            radius: 0.95,
            colors: [
              petalColors[i].withValues(alpha: online ? 0.92 : 0.72),
              petalColors[math.min(2, i + 1)].withValues(
                alpha: online ? 0.68 : 0.50,
              ),
              petalColors[2].withValues(alpha: 0.08),
            ],
          ).createShader(oval),
      );
      canvas.restore();
    }
  }

  @override
  bool shouldRepaint(covariant _BloomWallpaperPainter oldDelegate) =>
      oldDelegate.online != online || oldDelegate.controlled != controlled;
}

/// Dashed rounded-rect empty box used for empty Quick Launch containers.
class MobileDashedEmptyBox extends StatelessWidget {
  const MobileDashedEmptyBox({
    super.key,
    required this.label,
    required this.onTap,
    this.minHeight = 260,
    this.icon = Icons.add_rounded,
  });

  final String label;
  final VoidCallback onTap;
  final double minHeight;
  final IconData icon;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final dashColor = isDark
        ? const Color(0xFF343946)
        : const Color(0xFFD2D7E2);
    final circleBg = isDark
        ? const Color(0xFF252935)
        : const Color(0xFFE8ECF2);

    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: () {
        OsmiumHaptics.selection();
        onTap();
      },
      child: CustomPaint(
        painter: _DashedRRectPainter(color: dashColor, radius: 14),
        child: Container(
          constraints: BoxConstraints(minHeight: minHeight),
          width: double.infinity,
          alignment: Alignment.center,
          padding: const EdgeInsets.symmetric(horizontal: 24, vertical: 32),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              Container(
                width: 48,
                height: 48,
                decoration: BoxDecoration(
                  color: circleBg,
                  shape: BoxShape.circle,
                ),
                alignment: Alignment.center,
                child: Icon(
                  icon,
                  size: 24,
                  color: OsmiumColors.textSecondary(isDark),
                ),
              ),
              const SizedBox(height: 12),
              Text(
                label,
                style: TextStyle(
                  fontFamily: OsmiumTheme.fontFamily,
                  fontSize: 14,
                  fontWeight: FontWeight.w500,
                  color: OsmiumColors.textPrimary(isDark),
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _DashedRRectPainter extends CustomPainter {
  const _DashedRRectPainter({required this.color, required this.radius});

  final Color color;
  final double radius;

  @override
  void paint(Canvas canvas, Size size) {
    final paint = Paint()
      ..color = color
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1.25;
    final rrect = RRect.fromRectAndRadius(
      Offset.zero & size,
      Radius.circular(radius),
    );
    final path = Path()..addRRect(rrect);
    const dashLen = 6.0;
    const gapLen = 5.0;

    for (final metric in path.computeMetrics()) {
      double dist = 0;
      while (dist < metric.length) {
        final next = math.min(dist + dashLen, metric.length);
        canvas.drawPath(metric.extractPath(dist, next), paint);
        dist += dashLen + gapLen;
      }
    }
  }

  @override
  bool shouldRepaint(covariant _DashedRRectPainter oldDelegate) =>
      oldDelegate.color != color || oldDelegate.radius != radius;
}

/// Custom 4-quadrant vector icon for the bottom bar's Remote Assist tab.
class MobileAssistIcon extends StatelessWidget {
  const MobileAssistIcon({
    super.key,
    required this.selected,
    required this.color,
    this.size = 24,
  });

  final bool selected;
  final Color color;
  final double size;

  @override
  Widget build(BuildContext context) {
    return CustomPaint(
      size: Size.square(size),
      painter: _AssistIconPainter(selected: selected, color: color),
    );
  }
}

class _AssistIconPainter extends CustomPainter {
  const _AssistIconPainter({required this.selected, required this.color});

  final bool selected;
  final Color color;

  @override
  void paint(Canvas canvas, Size size) {
    final w = size.width;
    final h = size.height;
    final stroke = Paint()
      ..color = color
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1.7
      ..strokeCap = StrokeCap.round
      ..strokeJoin = StrokeJoin.round;
    final fill = Paint()
      ..color = color
      ..style = PaintingStyle.fill;

    final tl = Path()
      ..moveTo(w * 0.16, h * 0.44)
      ..lineTo(w * 0.16, h * 0.30)
      ..quadraticBezierTo(w * 0.16, h * 0.16, w * 0.30, h * 0.16)
      ..lineTo(w * 0.44, h * 0.16);
    canvas.drawPath(tl, stroke);

    final br = Path()
      ..moveTo(w * 0.84, h * 0.56)
      ..lineTo(w * 0.84, h * 0.70)
      ..quadraticBezierTo(w * 0.84, h * 0.84, w * 0.70, h * 0.84)
      ..lineTo(w * 0.56, h * 0.84);
    canvas.drawPath(br, stroke);

    final tr = RRect.fromRectAndRadius(
      Rect.fromLTRB(w * 0.54, h * 0.16, w * 0.84, h * 0.44),
      Radius.circular(w * 0.08),
    );
    final bl = RRect.fromRectAndRadius(
      Rect.fromLTRB(w * 0.16, h * 0.56, w * 0.46, h * 0.84),
      Radius.circular(w * 0.08),
    );

    if (selected) {
      canvas.drawRRect(tr, fill);
      canvas.drawRRect(bl, fill);
    } else {
      canvas.drawRRect(tr, stroke);
      canvas.drawRRect(bl, stroke);
    }
  }

  @override
  bool shouldRepaint(covariant _AssistIconPainter oldDelegate) =>
      oldDelegate.selected != selected || oldDelegate.color != color;
}

String streamDisplayOptionLabel<T extends Object>(
  BuildContext context,
  StreamDisplayOption<T> option,
  String Function(T) fixedLabel,
) => switch (option.source) {
  StreamDisplaySource.host => context.l10n.followHostDisplay,
  StreamDisplaySource.controller => context.l10n.followControllerDisplay,
  StreamDisplaySource.fixed => fixedLabel(option.fixedValue!),
};

String streamResolutionLabel(StreamResolution value) =>
    '${value.width}×${value.height}';

String streamFrameRateLabel(int value) => '$value FPS';

class MobileOptionDropdown<T extends Object> extends StatelessWidget {
  const MobileOptionDropdown({
    super.key,
    required this.options,
    required this.value,
    required this.labelFor,
    required this.onSelected,
    required this.anchorBuilder,
    this.darkPopup = false,
  });

  final List<T> options;
  final T value;
  final String Function(T) labelFor;
  final ValueChanged<T> onSelected;
  final Widget Function(VoidCallback?) anchorBuilder;
  final bool darkPopup;

  Future<void> _open(BuildContext context) async {
    if (ModalRoute.of(context)?.isCurrent == false) return;
    final box = context.findRenderObject();
    if (box is! RenderBox || !box.hasSize) return;
    final anchor = Rect.fromPoints(
      box.localToGlobal(Offset.zero),
      box.localToGlobal(box.size.bottomRight(Offset.zero)),
    );
    final theme = MiuixTheme.of(context);
    final popupTheme = darkPopup
        ? theme.copyWith(
            colors: OsmiumTheme.darkColors(),
            brightness: Brightness.dark,
          )
        : theme;
    final entries = [
      MiuixDropdownEntry(
        items: [
          for (final option in options)
            MiuixDropdownItem(text: labelFor(option), selected: option == value),
        ],
      ),
    ];

    final selected = await showGeneralDialog<T>(
      context: context,
      barrierDismissible: true,
      barrierLabel: MaterialLocalizations.of(context).modalBarrierDismissLabel,
      barrierColor: Colors.transparent,
      transitionDuration: OsmiumMotion.durationOr(context, OsmiumMotion.small),
      pageBuilder: (popupContext, _, _) {
        void close([T? result]) {
          if (ModalRoute.of(popupContext)?.isCurrent == true) {
            Navigator.of(popupContext).pop<T>(result);
          }
        }

        return MiuixTheme(
          data: popupTheme,
          child: MiuixPopupScope(
            child: MiuixPopupHost(
              child: MiuixOverlayListPopup(
                show: true,
                anchorBounds: anchor,
                alignment: MiuixPopupAlign.end,
                renderInRootScaffold: false,
                onDismissRequest: close,
                content: Builder(
                  builder: (context) => MiuixListPopupColumn(
                    children: [
                      MiuixDropdownEntriesPopupContent(
                        entries: entries,
                        dropdownColors: MiuixDropdownDefaults.dropdownColors(
                          context,
                        ),
                        onItemClick: (_, index) {
                          OsmiumHaptics.selection();
                          close(options[index]);
                        },
                      ),
                    ],
                  ),
                ),
              ),
            ),
          ),
        );
      },
    );
    if (context.mounted && selected != null) {
      onSelected(selected);
    }
  }

  @override
  Widget build(BuildContext context) =>
      anchorBuilder(options.isEmpty ? null : () => _open(context));
}

class MobileOptionTile<T extends Object> extends StatelessWidget {
  const MobileOptionTile({
    super.key,
    required this.title,
    this.subtitle,
    required this.options,
    required this.value,
    required this.labelFor,
    required this.onSelected,
  });

  final String title;
  final String? subtitle;
  final List<T> options;
  final T value;
  final String Function(T) labelFor;
  final ValueChanged<T> onSelected;

  @override
  Widget build(BuildContext context) => MobileOptionDropdown<T>(
    options: options,
    value: value,
    labelFor: labelFor,
    onSelected: onSelected,
    anchorBuilder: (open) => MobileListTile(
      title: title,
      subtitle: subtitle,
      trailingText: labelFor(value),
      trailing: Icon(
        Icons.expand_more_rounded,
        size: 19,
        color: OsmiumColors.chevron(
          Theme.of(context).brightness == Brightness.dark,
        ),
      ),
      enabled: open != null,
      showChevron: false,
      onTap: open,
    ),
  );
}
