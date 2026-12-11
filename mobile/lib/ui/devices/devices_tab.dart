import 'dart:io';
import 'dart:ui' as ui;

import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/models/account_models.dart';
import 'package:osmium_mobile/core/models/device_identity.dart';
import 'package:osmium_mobile/core/theme/osmium_motion.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';
import 'package:osmium_mobile/state/app_controller.dart';
import 'package:osmium_mobile/ui/auth/login_page.dart';
import 'package:osmium_mobile/ui/auth/qr_scanner_page.dart';
import 'package:osmium_mobile/ui/devices/device_detail_page.dart';
import 'package:osmium_mobile/ui/shared/home_widgets.dart';
import 'package:osmium_mobile/ui/shared/miuix_dialogs.dart';
import 'package:osmium_mobile/ui/shared/osmium_ui_kit.dart';
import 'package:osmium_mobile/ui/shared/session_launcher.dart';

enum _DeviceSortMode {
  onlineFirst,
  nameAsc,
  nameDesc;

  String get label => switch (this) {
    _DeviceSortMode.onlineFirst => OsmiumI18n.current.onlineFirst,
    _DeviceSortMode.nameAsc => 'A-Z',
    _DeviceSortMode.nameDesc => 'Z-A',
  };
}

class DevicesTab extends ConsumerStatefulWidget {
  const DevicesTab({
    super.key,
    required this.onConnect,
    required this.onOpenConnect,
    this.onOpenMe,
    required this.bottomInset,
  });

  final SessionLauncher onConnect;
  final VoidCallback onOpenConnect;
  final VoidCallback? onOpenMe;
  final double bottomInset;

  @override
  ConsumerState<DevicesTab> createState() => _DevicesTabState();
}

class _DevicesTabState extends ConsumerState<DevicesTab> {
  final TextEditingController _searchCtrl = TextEditingController();
  final FocusNode _searchFocus = FocusNode();

  bool _gridMode = false;
  bool _onlineOnly = false;
  bool _onlineExpanded = true;
  bool _offlineExpanded = true;
  bool _searchVisible = false;
  _DeviceSortMode _sortMode = _DeviceSortMode.onlineFirst;

  @override
  void dispose() {
    _searchCtrl.dispose();
    _searchFocus.dispose();
    super.dispose();
  }

  Future<void> _openLogin() async {
    await Navigator.of(
      context,
    ).push<bool>(MaterialPageRoute(builder: (_) => const LoginPage()));
  }

  void _openDeviceDetail(AccountDeviceDto device) {
    OsmiumHaptics.selection();
    Navigator.of(context).push<void>(
      MaterialPageRoute(
        builder: (_) => DeviceDetailPage(
          deviceId: device.deviceId,
          onConnect: widget.onConnect,
        ),
      ),
    );
  }

  void _toggleSearch() {
    OsmiumHaptics.selection();
    setState(() {
      _searchVisible = !_searchVisible;
      if (!_searchVisible) {
        _searchCtrl.clear();
        _searchFocus.unfocus();
      }
    });
    if (_searchVisible) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) _searchFocus.requestFocus();
      });
    }
  }

  Future<void> _openFilterSheet() async {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final app = ref.read(appControllerProvider);
    await showMiuixModalSheet<void>(
      context: context,
      title: context.l10n.allDevices,
      builder: (ctx) {
        return SingleChildScrollView(
          padding: const EdgeInsets.only(bottom: 12),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              MobileListTile(
                icon: Icons.devices_outlined,
                title: context.l10n.allDevices,
                showChevron: false,
                trailing: !_onlineOnly
                    ? Icon(
                        Icons.check_rounded,
                        size: 20,
                        color: OsmiumColors.brand(isDark),
                      )
                    : null,
                onTap: () {
                  Navigator.of(ctx).pop();
                  setState(() => _onlineOnly = false);
                },
              ),
              const MobileDivider(indent: 52),
              MobileListTile(
                icon: Icons.check_circle_outline_rounded,
                title: context.l10n.onlineDevices,
                showChevron: false,
                trailing: _onlineOnly
                    ? Icon(
                        Icons.check_rounded,
                        size: 20,
                        color: OsmiumColors.brand(isDark),
                      )
                    : null,
                onTap: () {
                  Navigator.of(ctx).pop();
                  setState(() => _onlineOnly = true);
                },
              ),
              const MobileDivider(indent: 0, endIndent: 0),
              for (final mode in _DeviceSortMode.values) ...[
                MobileListTile(
                  icon: Icons.sort_rounded,
                  title: mode.label,
                  showChevron: false,
                  trailing: _sortMode == mode
                      ? Icon(
                          Icons.check_rounded,
                          size: 20,
                          color: OsmiumColors.brand(isDark),
                        )
                      : null,
                  onTap: () {
                    Navigator.of(ctx).pop();
                    setState(() => _sortMode = mode);
                  },
                ),
                if (mode != _DeviceSortMode.values.last)
                  const MobileDivider(indent: 52),
              ],
              const MobileDivider(indent: 0, endIndent: 0),
              if (app.isLoggedIn) ...[
                MobileListTile(
                  icon: Icons.search_rounded,
                  title: context.l10n.searchDevices,
                  onTap: () {
                    Navigator.of(ctx).pop();
                    _toggleSearch();
                  },
                ),
                const MobileDivider(indent: 52),
                MobileListTile(
                  icon: Icons.qr_code_scanner_rounded,
                  title: context.l10n.qrSignIn,
                  onTap: () {
                    Navigator.of(ctx).pop();
                    Navigator.of(context).push<bool>(
                      MaterialPageRoute(builder: (_) => const QrScannerPage()),
                    );
                  },
                ),
              ],
            ],
          ),
        );
      },
    );
  }

  List<AccountDeviceDto> _filteredAndSorted(List<AccountDeviceDto> source) {
    final query = _searchCtrl.text.trim().toLowerCase();
    final digitsQuery = DeviceIdentity.normalizeDeviceId(query);

    final list = source.where((d) {
      if (_onlineOnly && (!d.isOnline || !d.supportsRemoteHost)) return false;
      if (query.isEmpty) return true;
      if (d.displayName.toLowerCase().contains(query)) return true;
      if (digitsQuery.isNotEmpty && d.deviceId.contains(digitsQuery)) {
        return true;
      }
      return false;
    }).toList();

    list.sort((a, b) {
      switch (_sortMode) {
        case _DeviceSortMode.onlineFirst:
          if (a.isOnline != b.isOnline) return a.isOnline ? -1 : 1;
          return b.lastActiveAt.compareTo(a.lastActiveAt);
        case _DeviceSortMode.nameAsc:
          return a.displayName.toLowerCase().compareTo(
            b.displayName.toLowerCase(),
          );
        case _DeviceSortMode.nameDesc:
          return b.displayName.toLowerCase().compareTo(
            a.displayName.toLowerCase(),
          );
      }
    });
    return list;
  }

  @override
  Widget build(BuildContext context) {
    final app = ref.watch(appControllerProvider);
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final isZh = Localizations.localeOf(context).languageCode == 'zh';
    final topPad = MediaQuery.paddingOf(context).top;
    final keyboardInset = MediaQuery.viewInsetsOf(context).bottom;
    final scrollBottom = keyboardInset > 0 ? 20.0 : widget.bottomInset + 24;

    final hasAnyDevices = app.accountDevices.isNotEmpty;
    final visibleDevices = _filteredAndSorted(app.accountDevices);
    final onlineDevices = visibleDevices.where((d) => d.isOnline).toList();
    final offlineDevices = visibleDevices.where((d) => !d.isOnline).toList();

    return Container(
      color: OsmiumColors.pageBg(isDark),
      child: Padding(
        padding: EdgeInsets.only(bottom: keyboardInset),
        child: MobilePullToRefresh(
          topInset: topPad,
          onRefresh: () async {
            if (app.isLoggedIn) {
              await Future.wait([
                app.refreshAccountProfile(),
                app.refreshAccountDevices(),
              ]);
            }
          },
          child: LayoutBuilder(
            builder: (context, constraints) {
              final hPad = responsiveHorizontalPadding(constraints.maxWidth);
              return ListView(
                keyboardDismissBehavior:
                    ScrollViewKeyboardDismissBehavior.onDrag,
                physics: MobilePullToRefresh.physics,
                padding: EdgeInsets.fromLTRB(
                  hPad,
                  topPad + 8,
                  hPad,
                  scrollBottom,
                ),
                children: [
                  // Top bold title + view toggle & soft pill filter button
                  MobilePageHeader(
                    title: isZh ? '可控设备' : context.l10n.tabDevices,
                    padding: const EdgeInsets.fromLTRB(0, 10, 0, 16),
                    trailing: app.isLoggedIn
                        ? Row(
                            mainAxisSize: MainAxisSize.min,
                            children: [
                              _ViewModeToggleButton(
                                gridMode: _gridMode,
                                onTap: () {
                                  OsmiumHaptics.selection();
                                  setState(() => _gridMode = !_gridMode);
                                },
                              ),
                              const SizedBox(width: 8),
                              MobilePillButton(
                                icon: Icons.devices_outlined,
                                label: _onlineOnly
                                    ? context.l10n.onlineDevices
                                    : context.l10n.allDevices,
                                active: _onlineOnly,
                                onTap: _openFilterSheet,
                              ),
                            ],
                          )
                        : null,
                  ),

                  if (_searchVisible && app.isLoggedIn) ...[
                    Container(
                      height: 42,
                      margin: const EdgeInsets.only(bottom: 14),
                      padding: const EdgeInsets.only(left: 14, right: 6),
                      decoration: BoxDecoration(
                        color: OsmiumColors.cardBg(isDark),
                        borderRadius: BorderRadius.circular(12),
                      ),
                      child: Row(
                        children: [
                          Icon(
                            Icons.search_rounded,
                            size: 19,
                            color: OsmiumColors.textMuted(isDark),
                          ),
                          const SizedBox(width: 8),
                          Expanded(
                            child: TextField(
                              controller: _searchCtrl,
                              focusNode: _searchFocus,
                              onChanged: (_) => setState(() {}),
                              style: TextStyle(
                                fontFamily: OsmiumTheme.fontFamily,
                                fontSize: 14.5,
                                color: OsmiumColors.textPrimary(isDark),
                              ),
                              decoration: InputDecoration(
                                border: InputBorder.none,
                                isDense: true,
                                hintText: context.l10n.searchDevices,
                                hintStyle: TextStyle(
                                  fontFamily: OsmiumTheme.fontFamily,
                                  fontSize: 14.5,
                                  color: OsmiumColors.textMuted(isDark),
                                ),
                              ),
                            ),
                          ),
                          IconButton(
                            onPressed: _toggleSearch,
                            visualDensity: VisualDensity.compact,
                            icon: Icon(
                              Icons.close_rounded,
                              size: 18,
                              color: OsmiumColors.textMuted(isDark),
                            ),
                          ),
                        ],
                      ),
                    ),
                  ],

                  if (!app.isLoggedIn)
                    _UnloggedDevicesCard(
                      onLogin: _openLogin,
                      onOpenConnect: widget.onOpenConnect,
                    )
                  else if (!hasAnyDevices && app.refreshingDevices) ...[
                    for (var i = 0; i < 2; i++)
                      Padding(
                        padding: const EdgeInsets.only(bottom: 14),
                        child: _DeviceCardSkeleton(index: i),
                      ),
                  ] else if (!hasAnyDevices)
                    _EmptyDevicesCard(onOpenConnect: widget.onOpenConnect)
                  else if (visibleDevices.isEmpty)
                    MobileCard(
                      padding: const EdgeInsets.symmetric(
                        horizontal: 20,
                        vertical: 28,
                      ),
                      child: Column(
                        children: [
                          Text(
                            context.l10n.noMatchingDevices,
                            style: TextStyle(
                              fontFamily: OsmiumTheme.fontFamily,
                              fontSize: 15.5,
                              fontWeight: FontWeight.w600,
                              color: OsmiumColors.textPrimary(isDark),
                            ),
                          ),
                          const SizedBox(height: 14),
                          MobilePillButton(
                            label: context.l10n.resetFilters,
                            active: true,
                            onTap: () {
                              setState(() {
                                _onlineOnly = false;
                                _searchCtrl.clear();
                              });
                            },
                          ),
                        ],
                      ),
                    )
                  else ...[
                    // Online devices group
                    if (onlineDevices.isNotEmpty) ...[
                      _DeviceGroupHeader(
                        label: isZh ? '在线设备' : context.l10n.onlineDevices,
                        count: onlineDevices.length,
                        expanded: _onlineExpanded,
                        onTap: () {
                          OsmiumHaptics.selection();
                          setState(() => _onlineExpanded = !_onlineExpanded);
                        },
                      ),
                      if (_onlineExpanded) ..._buildDeviceItems(app, onlineDevices),
                      const SizedBox(height: 8),
                    ],

                    // Offline devices group
                    if (offlineDevices.isNotEmpty) ...[
                      _DeviceGroupHeader(
                        label: isZh ? '离线设备' : 'Offline',
                        count: offlineDevices.length,
                        expanded: _offlineExpanded,
                        onTap: () {
                          OsmiumHaptics.selection();
                          setState(() => _offlineExpanded = !_offlineExpanded);
                        },
                      ),
                      if (_offlineExpanded) ..._buildDeviceItems(app, offlineDevices),
                    ],
                  ],
                ],
              );
            },
          ),
        ),
      ),
    );
  }

  List<Widget> _buildDeviceItems(
    AppController app,
    List<AccountDeviceDto> devices,
  ) {
    Widget cardFor(AccountDeviceDto device) => _DeviceWallpaperCard(
      key: ValueKey(device.deviceId),
      device: device,
      wallpaperPath: app.wallpaperPathFor(device.deviceId),
      compact: _gridMode,
      onTap: () => _openDeviceDetail(device),
    );

    if (!_gridMode) {
      return [
        for (final device in devices)
          Padding(
            padding: const EdgeInsets.only(bottom: 14),
            child: cardFor(device),
          ),
      ];
    }

    final rows = <Widget>[];
    for (var i = 0; i < devices.length; i += 2) {
      final first = devices[i];
      final second = i + 1 < devices.length ? devices[i + 1] : null;
      rows.add(
        Padding(
          padding: const EdgeInsets.only(bottom: 12),
          child: Row(
            children: [
              Expanded(child: cardFor(first)),
              const SizedBox(width: 12),
              Expanded(
                child: second != null
                    ? cardFor(second)
                    : const SizedBox.shrink(),
              ),
            ],
          ),
        ),
      );
    }
    return rows;
  }
}

class _ViewModeToggleButton extends StatelessWidget {
  const _ViewModeToggleButton({
    required this.gridMode,
    required this.onTap,
  });

  final bool gridMode;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: onTap,
      child: Tooltip(
        message: gridMode ? context.l10n.list : context.l10n.grid,
        child: Container(
          width: 34,
          height: 34,
          decoration: BoxDecoration(
            color: OsmiumColors.pillBg(isDark),
            shape: BoxShape.circle,
          ),
          alignment: Alignment.center,
          child: Icon(
            gridMode ? Icons.view_agenda_outlined : Icons.grid_view_rounded,
            size: 17.5,
            color: OsmiumColors.textPrimary(isDark),
          ),
        ),
      ),
    );
  }
}

class _DeviceGroupHeader extends StatelessWidget {
  const _DeviceGroupHeader({
    required this.label,
    required this.count,
    required this.expanded,
    required this.onTap,
  });

  final String label;
  final int count;
  final bool expanded;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.fromLTRB(2, 6, 2, 12),
        child: Row(
          children: [
            Expanded(
              child: Row(
                children: [
                  Flexible(
                    child: Text(
                      label,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: TextStyle(
                        fontFamily: OsmiumTheme.fontFamily,
                        fontSize: 16.5,
                        fontWeight: FontWeight.w600,
                        color: OsmiumColors.textPrimary(isDark),
                      ),
                    ),
                  ),
                  const SizedBox(width: 6),
                  Text(
                    '$count',
                    style: OsmiumTheme.monoStyle(
                      fontSize: 13.5,
                      fontWeight: FontWeight.w500,
                      color: OsmiumColors.textSecondary(isDark),
                    ),
                  ),
                ],
              ),
            ),
            AnimatedRotation(
              turns: expanded ? 0 : -0.25,
              duration: const Duration(milliseconds: 180),
              curve: Curves.easeOutCubic,
              child: Icon(
                Icons.keyboard_arrow_down_rounded,
                size: 22,
                color: OsmiumColors.textSecondary(isDark),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

/// Caches whether the bottom text band of a custom wallpaper file is uniformly
/// bright so pure colorless blur cards can switch to dark ink on all-white
/// wallpapers without tinting the blur surface.
class _WallpaperLuminanceCache {
  _WallpaperLuminanceCache._();

  static const int _maxEntries = 64;
  static final Map<String, bool> _cache = <String, bool>{};
  static final Map<String, Future<bool>> _inFlight = <String, Future<bool>>{};

  static bool? peek(String path) => _cache[path];

  static Future<bool> resolve(String path) {
    final cached = _cache[path];
    if (cached != null) return Future<bool>.value(cached);
    return _inFlight.putIfAbsent(path, () async {
      try {
        final bright = await _sampleBottomBright(path);
        if (_cache.length >= _maxEntries) {
          _cache.remove(_cache.keys.first);
        }
        _cache[path] = bright;
        return bright;
      } catch (_) {
        return false;
      } finally {
        _inFlight.remove(path);
      }
    });
  }

  static Future<bool> _sampleBottomBright(String path) async {
    final file = File(path);
    if (!await file.exists()) return false;
    final bytes = await file.readAsBytes();
    if (bytes.isEmpty) return false;

    ui.Codec? codec;
    ui.Image? image;
    try {
      codec = await ui.instantiateImageCodec(bytes, targetWidth: 32);
      final frame = await codec.getNextFrame();
      image = frame.image;
      final byteData = await image.toByteData(
        format: ui.ImageByteFormat.rawRgba,
      );
      if (byteData == null) return false;

      final data = byteData.buffer.asUint8List(
        byteData.offsetInBytes,
        byteData.lengthInBytes,
      );
      final w = image.width;
      final h = image.height;
      if (w <= 0 || h <= 0) return false;

      final startY = (h * 0.65).floor().clamp(0, h - 1);
      final endX = (w * 0.78).ceil().clamp(1, w);
      double sumLum = 0;
      int darkPixels = 0;
      int count = 0;

      for (var y = startY; y < h; y++) {
        final rowOffset = y * w * 4;
        for (var x = 0; x < endX; x++) {
          final idx = rowOffset + x * 4;
          if (idx + 3 >= data.length) continue;
          final r = data[idx];
          final g = data[idx + 1];
          final b = data[idx + 2];
          final lum = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
          sumLum += lum;
          if (lum < 0.50) darkPixels++;
          count++;
        }
      }
      if (count == 0) return false;
      final avgLum = sumLum / count;
      final darkFraction = darkPixels / count;
      return avgLum > 0.68 && darkFraction < 0.15;
    } finally {
      image?.dispose();
      codec?.dispose();
    }
  }
}

/// Full-bleed wallpaper device card with smooth online/offline color-to-B&W
/// transition and a pure, colorless Gaussian blur footer bar.
class _DeviceWallpaperCard extends StatefulWidget {
  const _DeviceWallpaperCard({
    super.key,
    required this.device,
    this.wallpaperPath,
    required this.compact,
    required this.onTap,
  });

  final AccountDeviceDto device;
  final String? wallpaperPath;
  final bool compact;
  final VoidCallback onTap;

  @override
  State<_DeviceWallpaperCard> createState() => _DeviceWallpaperCardState();
}

class _DeviceWallpaperCardState extends State<_DeviceWallpaperCard> {
  bool _useDarkText = false;

  @override
  void initState() {
    super.initState();
    _syncLuminance();
  }

  @override
  void didUpdateWidget(covariant _DeviceWallpaperCard oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.wallpaperPath != widget.wallpaperPath) {
      _syncLuminance();
    }
  }

  void _syncLuminance() {
    final path = widget.wallpaperPath;
    if (path == null || path.isEmpty) {
      if (_useDarkText) _useDarkText = false;
      return;
    }
    final cached = _WallpaperLuminanceCache.peek(path);
    if (cached != null) {
      _useDarkText = cached;
      return;
    }
    _useDarkText = false;
    _WallpaperLuminanceCache.resolve(path).then((bright) {
      if (!mounted || widget.wallpaperPath != path) return;
      if (_useDarkText != bright) {
        setState(() => _useDarkText = bright);
      }
    });
  }

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final device = widget.device;
    final compact = widget.compact;
    final online = device.isOnline;
    final controlled = device.isBeingControlled;
    final hasWallpaper =
        widget.wallpaperPath != null && widget.wallpaperPath!.isNotEmpty;

    final String idFormatted = DeviceIdentity.formatDeviceId(device.deviceId);
    final String subtitle = !online
        ? context.l10n.deviceIdOffline(idFormatted)
        : (controlled
              ? context.l10n.deviceIdControlled(idFormatted)
              : (device.osVersion.isNotEmpty && !compact
                    ? '$idFormatted · ${device.osVersion}'
                    : idFormatted));

    final bool shortViewport = MediaQuery.sizeOf(context).height < 500;
    final double radius = compact ? 14 : 16;
    final br = BorderRadius.circular(radius);

    // Keep base wallpaper in full color so the outer saturation transition
    // smoothly morphs both the crisp wallpaper and the pure-blur footer
    // between color (online) and black & white (offline).
    final defaultWallpaper = MobileWallpaperBackdrop(
      online: true,
      controlled: online && controlled,
      isDesktop: device.supportsRemoteHost,
    );
    final Widget rawWallpaper = hasWallpaper
        ? Image.file(
            File(widget.wallpaperPath!),
            fit: BoxFit.cover,
            gaplessPlayback: true,
            filterQuality: FilterQuality.medium,
            errorBuilder: (_, _, _) => defaultWallpaper,
          )
        : defaultWallpaper;

    final bool darkInk = _useDarkText;
    final Color titleColor = darkInk
        ? const Color(0xFF141821).withValues(alpha: online ? 0.96 : 0.84)
        : Colors.white.withValues(alpha: online ? 1.0 : 0.90);
    final Color subtitleColor = darkInk
        ? const Color(0xFF1E2430).withValues(alpha: online ? 0.78 : 0.66)
        : Colors.white.withValues(alpha: online ? 0.86 : 0.74);
    final Color chevronColor = darkInk
        ? const Color(0xFF1E2430).withValues(alpha: online ? 0.64 : 0.50)
        : Colors.white.withValues(alpha: online ? 0.82 : 0.66);
    final List<Shadow> textShadows = darkInk
        ? const [
            Shadow(
              color: Color(0x66FFFFFF),
              blurRadius: 8,
              offset: Offset(0, 0.5),
            ),
          ]
        : const [
            Shadow(
              color: Color(0x99000000),
              blurRadius: 10,
              offset: Offset(0, 1),
            ),
            Shadow(
              color: Color(0x4D000000),
              blurRadius: 2.5,
              offset: Offset(0, 0.5),
            ),
          ];

    return LayoutBuilder(
      builder: (context, constraints) {
        final double cardWidth = constraints.maxWidth;
        final double cardHeight = compact
            ? (shortViewport ? 136 : (cardWidth * 0.92).clamp(156.0, 184.0))
            : (shortViewport ? 152 : (cardWidth / 1.62).clamp(192.0, 232.0));

        return MiuixPressable(
          onPressed: widget.onTap,
          borderRadius: br,
          feedbackType: MiuixPressFeedbackType.sink,
          sinkAmount: 0.985,
          child: DecoratedBox(
            decoration: BoxDecoration(
              color: OsmiumColors.cardBg(isDark),
              borderRadius: br,
              boxShadow: isDark
                  ? const [
                      BoxShadow(
                        color: Color(0x4A000000),
                        blurRadius: 18,
                        offset: Offset(0, 6),
                      ),
                    ]
                  : const [
                      BoxShadow(
                        color: Color(0x160C1829),
                        blurRadius: 16,
                        offset: Offset(0, 5),
                      ),
                      BoxShadow(
                        color: Color(0x0A000000),
                        blurRadius: 4,
                        offset: Offset(0, 1),
                      ),
                    ],
            ),
            child: ClipRRect(
              borderRadius: br,
              child: SizedBox(
                width: cardWidth,
                height: cardHeight,
                child: TweenAnimationBuilder<double>(
                  tween: Tween<double>(end: online ? 1.0 : 0.0),
                  duration: OsmiumMotion.durationOr(
                    context,
                    OsmiumMotion.small,
                  ),
                  curve: MiuixMotion.standardDecelerate,
                  builder: (context, saturation, _) {
                    final Widget backdrop = saturation >= 0.999
                        ? rawWallpaper
                        : ColorFiltered(
                            colorFilter: OsmiumColors.saturationFilter(
                              saturation,
                            ),
                            child: rawWallpaper,
                          );

                    return Stack(
                      fit: StackFit.expand,
                      children: [
                        Positioned.fill(child: backdrop),
                        if (online)
                          Positioned(
                            top: compact ? 8 : 11,
                            left: compact ? 10 : 13,
                            child: MobileOnlineBadge(
                              online: true,
                              controlled: controlled,
                              compact: true,
                            ),
                          ),
                        Positioned(
                          left: 0,
                          right: 0,
                          bottom: 0,
                          child: Stack(
                            children: [
                              // Pure colorless Gaussian blur sampled strictly
                              // from the card's own wallpaper with zero white
                              // or black color tint.
                              Positioned.fill(
                                child: RepaintBoundary(
                                  child: ClipRect(
                                    child: OverflowBox(
                                      alignment: Alignment.bottomCenter,
                                      minWidth: cardWidth,
                                      maxWidth: cardWidth,
                                      minHeight: cardHeight,
                                      maxHeight: cardHeight,
                                      child: ImageFiltered(
                                        imageFilter: OsmiumGlass.pureBlur(
                                          compact ? 18 : 22,
                                        ),
                                        child: backdrop,
                                      ),
                                    ),
                                  ),
                                ),
                              ),
                              // Subtle refractive glass edge hairline without
                              // tinting the blur surface.
                              Positioned(
                                top: 0,
                                left: 0,
                                right: 0,
                                height: 0.75,
                                child: DecoratedBox(
                                  decoration: BoxDecoration(
                                    gradient: LinearGradient(
                                      colors: darkInk
                                          ? [
                                              Colors.black.withValues(
                                                alpha: 0.04,
                                              ),
                                              Colors.black.withValues(
                                                alpha: 0.14,
                                              ),
                                              Colors.black.withValues(
                                                alpha: 0.04,
                                              ),
                                            ]
                                          : [
                                              Colors.white.withValues(
                                                alpha: 0.14,
                                              ),
                                              Colors.white.withValues(
                                                alpha: 0.34,
                                              ),
                                              Colors.white.withValues(
                                                alpha: 0.14,
                                              ),
                                            ],
                                    ),
                                  ),
                                ),
                              ),
                              Padding(
                                padding: compact
                                    ? const EdgeInsets.fromLTRB(12, 10, 10, 11)
                                    : const EdgeInsets.fromLTRB(16, 13, 12, 14),
                                child: Row(
                                  children: [
                                    Expanded(
                                      child: Column(
                                        mainAxisSize: MainAxisSize.min,
                                        crossAxisAlignment:
                                            CrossAxisAlignment.start,
                                        children: [
                                          Text(
                                            device.displayName,
                                            maxLines: 1,
                                            overflow: TextOverflow.ellipsis,
                                            style: TextStyle(
                                              fontFamily:
                                                  OsmiumTheme.fontFamily,
                                              fontSize: compact ? 14.5 : 17,
                                              fontWeight: FontWeight.w600,
                                              height: 1.22,
                                              color: titleColor,
                                              shadows: textShadows,
                                            ),
                                          ),
                                          SizedBox(height: compact ? 4 : 5),
                                          Row(
                                            children: [
                                              DecoratedBox(
                                                decoration: BoxDecoration(
                                                  borderRadius:
                                                      BorderRadius.circular(4),
                                                  boxShadow: const [
                                                    BoxShadow(
                                                      color: Color(0x36000000),
                                                      blurRadius: 4,
                                                      offset: Offset(0, 1),
                                                    ),
                                                  ],
                                                ),
                                                child: MobileOsBadge(
                                                  osVersion: device.osVersion,
                                                  online: online,
                                                  size: compact ? 15 : 17,
                                                ),
                                              ),
                                              const SizedBox(width: 6),
                                              Expanded(
                                                child: Text(
                                                  subtitle,
                                                  maxLines: 1,
                                                  overflow:
                                                      TextOverflow.ellipsis,
                                                  style: OsmiumTheme.monoStyle(
                                                    fontSize: compact
                                                        ? 11.5
                                                        : 13,
                                                    fontWeight: FontWeight.w500,
                                                    color: subtitleColor,
                                                  ).copyWith(
                                                    shadows: textShadows,
                                                  ),
                                                ),
                                              ),
                                            ],
                                          ),
                                        ],
                                      ),
                                    ),
                                    if (!compact) ...[
                                      const SizedBox(width: 6),
                                      Icon(
                                        Icons.chevron_right_rounded,
                                        size: 20,
                                        color: chevronColor,
                                        shadows: textShadows,
                                      ),
                                    ],
                                  ],
                                ),
                              ),
                            ],
                          ),
                        ),
                        Positioned.fill(
                          child: IgnorePointer(
                            child: DecoratedBox(
                              decoration: BoxDecoration(
                                borderRadius: br,
                                border: Border.all(
                                  color: isDark
                                      ? Colors.white.withValues(alpha: 0.14)
                                      : Colors.black.withValues(alpha: 0.07),
                                  width: 0.75,
                                ),
                              ),
                            ),
                          ),
                        ),
                      ],
                    );
                  },
                ),
              ),
            ),
          ),
        );
      },
    );
  }
}

class _DeviceCardSkeleton extends StatefulWidget {
  const _DeviceCardSkeleton({required this.index});

  final int index;

  @override
  State<_DeviceCardSkeleton> createState() => _DeviceCardSkeletonState();
}

class _DeviceCardSkeletonState extends State<_DeviceCardSkeleton>
    with SingleTickerProviderStateMixin {
  late final AnimationController _breath = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 1400),
    value: 0.45 + widget.index * 0.16,
  );

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (OsmiumMotion.reduced(context)) {
      _breath.value = 0.6;
    } else if (!_breath.isAnimating) {
      _breath.repeat(reverse: true, min: 0.35, max: 0.72);
    }
  }

  @override
  void dispose() {
    _breath.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final tint = OsmiumColors.inputFill(isDark);
    final strong = isDark
        ? Colors.white.withValues(alpha: 0.10)
        : Colors.black.withValues(alpha: 0.08);
    return FadeTransition(
      opacity: _breath,
      child: MobileCard(
        radius: 16,
        child: SizedBox(
          height: 204,
          child: Column(
            children: [
              Expanded(child: Container(color: tint)),
              Container(
                padding: const EdgeInsets.fromLTRB(16, 13, 16, 14),
                decoration: BoxDecoration(
                  color: OsmiumColors.cardBg(isDark),
                  border: Border(
                    top: BorderSide(
                      color: OsmiumColors.divider(isDark),
                      width: 0.75,
                    ),
                  ),
                ),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Container(
                      width: 144,
                      height: 16,
                      decoration: BoxDecoration(
                        color: strong,
                        borderRadius: BorderRadius.circular(6),
                      ),
                    ),
                    const SizedBox(height: 8),
                    Container(
                      width: 108,
                      height: 12,
                      decoration: BoxDecoration(
                        color: tint,
                        borderRadius: BorderRadius.circular(5),
                      ),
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

class _UnloggedDevicesCard extends StatelessWidget {
  const _UnloggedDevicesCard({
    required this.onLogin,
    required this.onOpenConnect,
  });

  final VoidCallback onLogin;
  final VoidCallback onOpenConnect;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final isZh = Localizations.localeOf(context).languageCode == 'zh';

    return MobileCard(
      radius: 16,
      padding: const EdgeInsets.fromLTRB(22, 28, 22, 22),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Center(
            child: ClipRRect(
              borderRadius: BorderRadius.circular(16),
              child: Image.asset(
                'assets/images/osmium_logo.png',
                width: 56,
                height: 56,
                fit: BoxFit.cover,
              ),
            ),
          ),
          const SizedBox(height: 14),
          Text(
            context.l10n.appTitle,
            textAlign: TextAlign.center,
            style: TextStyle(
              fontFamily: OsmiumTheme.fontFamily,
              fontSize: 20,
              fontWeight: FontWeight.w700,
              color: OsmiumColors.textPrimary(isDark),
            ),
          ),
          const SizedBox(height: 6),
          Text(
            isZh
                ? '登录 Osmium 账号即可同步您的电脑设备列表，随时一键进入桌面。'
                : 'Sign in to Osmium to sync your devices and connect with one tap.',
            textAlign: TextAlign.center,
            style: TextStyle(
              fontFamily: OsmiumTheme.fontFamily,
              fontSize: 13.5,
              height: 1.5,
              color: OsmiumColors.textSecondary(isDark),
            ),
          ),
          const SizedBox(height: 22),
          SizedBox(
            height: 48,
            child: GestureDetector(
              onTap: onLogin,
              child: Container(
                decoration: BoxDecoration(
                  color: OsmiumColors.brand(isDark),
                  borderRadius: BorderRadius.circular(10),
                ),
                alignment: Alignment.center,
                child: Text(
                  context.l10n.signIn2,
                  style: const TextStyle(
                    fontFamily: OsmiumTheme.fontFamily,
                    fontSize: 15.5,
                    fontWeight: FontWeight.w600,
                    color: Colors.white,
                  ),
                ),
              ),
            ),
          ),
          const SizedBox(height: 10),
          GestureDetector(
            onTap: onOpenConnect,
            child: Container(
              height: 44,
              alignment: Alignment.center,
              child: Text(
                context.l10n.connectWithDeviceCode,
                style: TextStyle(
                  fontFamily: OsmiumTheme.fontFamily,
                  fontSize: 14,
                  fontWeight: FontWeight.w500,
                  color: OsmiumColors.brand(isDark),
                ),
              ),
            ),
          ),
        ],
      ),
    );
  }
}

class _EmptyDevicesCard extends StatelessWidget {
  const _EmptyDevicesCard({required this.onOpenConnect});

  final VoidCallback onOpenConnect;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return MobileCard(
      radius: 16,
      padding: const EdgeInsets.fromLTRB(22, 32, 22, 24),
      child: Column(
        children: [
          Container(
            width: 56,
            height: 56,
            decoration: BoxDecoration(
              color: OsmiumColors.directBg(isDark),
              shape: BoxShape.circle,
            ),
            alignment: Alignment.center,
            child: Icon(
              Icons.devices_outlined,
              size: 28,
              color: OsmiumColors.brand(isDark),
            ),
          ),
          const SizedBox(height: 14),
          Text(
            context.l10n.noDevicesYet,
            style: TextStyle(
              fontFamily: OsmiumTheme.fontFamily,
              fontSize: 16.5,
              fontWeight: FontWeight.w600,
              color: OsmiumColors.textPrimary(isDark),
            ),
          ),
          const SizedBox(height: 20),
          SizedBox(
            width: double.infinity,
            height: 46,
            child: GestureDetector(
              onTap: onOpenConnect,
              child: Container(
                decoration: BoxDecoration(
                  color: OsmiumColors.brand(isDark),
                  borderRadius: BorderRadius.circular(10),
                ),
                alignment: Alignment.center,
                child: Text(
                  context.l10n.connectWithDeviceCode,
                  style: const TextStyle(
                    fontFamily: OsmiumTheme.fontFamily,
                    fontSize: 15,
                    fontWeight: FontWeight.w600,
                    color: Colors.white,
                  ),
                ),
              ),
            ),
          ),
        ],
      ),
    );
  }
}
