import 'dart:io';

import 'package:flutter/material.dart';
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
        child: RefreshIndicator(
          color: OsmiumColors.brand(isDark),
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
                physics: const AlwaysScrollableScrollPhysics(
                  parent: BouncingScrollPhysics(),
                ),
                padding: EdgeInsets.fromLTRB(
                  hPad,
                  topPad + 8,
                  hPad,
                  scrollBottom,
                ),
                children: [
                  // Top bold title + soft pill filter button (matching Image 4)
                  MobilePageHeader(
                    title: isZh ? '可控设备' : context.l10n.tabDevices,
                    padding: const EdgeInsets.fromLTRB(0, 10, 0, 16),
                    trailing: app.isLoggedIn
                        ? MobilePillButton(
                            icon: Icons.devices_outlined,
                            label: _onlineOnly
                                ? context.l10n.onlineDevices
                                : context.l10n.allDevices,
                            active: _onlineOnly,
                            onTap: _openFilterSheet,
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
                        padding: const EdgeInsets.only(bottom: 12),
                        child: _HorizontalDeviceSkeleton(index: i),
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
                    // Online devices group (Image 4: "在线设备 1 ^")
                    if (onlineDevices.isNotEmpty) ...[
                      _DeviceGroupHeader(
                        label: isZh
                            ? '在线设备 ${onlineDevices.length}'
                            : '${context.l10n.onlineDevices} ${onlineDevices.length}',
                        expanded: _onlineExpanded,
                        onTap: () {
                          OsmiumHaptics.selection();
                          setState(() => _onlineExpanded = !_onlineExpanded);
                        },
                      ),
                      if (_onlineExpanded)
                        for (final device in onlineDevices)
                          Padding(
                            padding: const EdgeInsets.only(bottom: 12),
                            child: _HorizontalDeviceCard(
                              key: ValueKey(device.deviceId),
                              device: device,
                              wallpaperPath: app.wallpaperPathFor(
                                device.deviceId,
                              ),
                              onTap: () => _openDeviceDetail(device),
                            ),
                          ),
                      const SizedBox(height: 10),
                    ],

                    // Offline devices group (Image 4: "离线设备 1 ^")
                    if (offlineDevices.isNotEmpty) ...[
                      _DeviceGroupHeader(
                        label: isZh
                            ? '离线设备 ${offlineDevices.length}'
                            : 'Offline ${offlineDevices.length}',
                        expanded: _offlineExpanded,
                        onTap: () {
                          OsmiumHaptics.selection();
                          setState(() => _offlineExpanded = !_offlineExpanded);
                        },
                      ),
                      if (_offlineExpanded)
                        for (final device in offlineDevices)
                          Padding(
                            padding: const EdgeInsets.only(bottom: 12),
                            child: _HorizontalDeviceCard(
                              key: ValueKey(device.deviceId),
                              device: device,
                              wallpaperPath: app.wallpaperPathFor(
                                device.deviceId,
                              ),
                              onTap: () => _openDeviceDetail(device),
                            ),
                          ),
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
}

class _DeviceGroupHeader extends StatelessWidget {
  const _DeviceGroupHeader({
    required this.label,
    required this.expanded,
    required this.onTap,
  });

  final String label;
  final bool expanded;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final fg = OsmiumColors.textSecondary(isDark);
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.fromLTRB(2, 4, 4, 12),
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Text(
              label,
              style: TextStyle(
                fontFamily: OsmiumTheme.fontFamily,
                fontSize: 14,
                fontWeight: FontWeight.w500,
                color: fg,
              ),
            ),
            const SizedBox(width: 4),
            AnimatedRotation(
              turns: expanded ? 0 : 0.5,
              duration: const Duration(milliseconds: 180),
              curve: Curves.easeOutCubic,
              child: Icon(
                Icons.keyboard_arrow_up_rounded,
                size: 18,
                color: fg,
              ),
            ),
          ],
        ),
      ),
    );
  }
}

/// Horizontal split white device card copied directly from Image 4:
/// left wallpaper thumbnail (with online badge), right white surface with
/// bold device name, OS square badge, and thin chevron.
class _HorizontalDeviceCard extends StatelessWidget {
  const _HorizontalDeviceCard({
    super.key,
    required this.device,
    this.wallpaperPath,
    required this.onTap,
  });

  final AccountDeviceDto device;
  final String? wallpaperPath;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final online = device.isOnline;
    final controlled = device.isBeingControlled;
    final hasWallpaper = wallpaperPath != null && wallpaperPath!.isNotEmpty;
    final defaultWallpaper = MobileWallpaperBackdrop(
      online: online,
      controlled: controlled,
      isDesktop: device.supportsRemoteHost,
    );

    Widget thumb = hasWallpaper
        ? Image.file(
            File(wallpaperPath!),
            fit: BoxFit.cover,
            gaplessPlayback: true,
            filterQuality: FilterQuality.medium,
            errorBuilder: (_, _, _) => defaultWallpaper,
          )
        : defaultWallpaper;

    if (!online && hasWallpaper) {
      thumb = Stack(
        fit: StackFit.expand,
        children: [
          ColorFiltered(colorFilter: OsmiumColors.grayscaleFilter, child: thumb),
          ColoredBox(color: Colors.black.withValues(alpha: 0.18)),
        ],
      );
    }

    return MobileCard(
      radius: 14,
      onTap: onTap,
      child: SizedBox(
        height: 88,
        child: Row(
          children: [
            SizedBox(
              width: 132,
              height: 88,
              child: Stack(
                fit: StackFit.expand,
                children: [
                  thumb,
                  if (online)
                    Positioned(
                      top: 7,
                      left: 7,
                      child: MobileOnlineBadge(
                        online: true,
                        controlled: controlled,
                        compact: true,
                      ),
                    ),
                ],
              ),
            ),
            Expanded(
              child: Padding(
                padding: const EdgeInsets.fromLTRB(16, 14, 12, 14),
                child: Row(
                  children: [
                    Expanded(
                      child: Column(
                        mainAxisAlignment: MainAxisAlignment.center,
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(
                            device.displayName,
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: TextStyle(
                              fontFamily: OsmiumTheme.fontFamily,
                              fontSize: 16,
                              fontWeight: FontWeight.w500,
                              color: online
                                  ? OsmiumColors.textPrimary(isDark)
                                  : OsmiumColors.textSecondary(isDark),
                            ),
                          ),
                          const SizedBox(height: 8),
                          MobileOsBadge(
                            osVersion: device.osVersion,
                            online: online,
                            size: 20,
                          ),
                        ],
                      ),
                    ),
                    Icon(
                      Icons.chevron_right_rounded,
                      size: 20,
                      color: OsmiumColors.chevron(isDark),
                    ),
                  ],
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _HorizontalDeviceSkeleton extends StatefulWidget {
  const _HorizontalDeviceSkeleton({required this.index});

  final int index;

  @override
  State<_HorizontalDeviceSkeleton> createState() =>
      _HorizontalDeviceSkeletonState();
}

class _HorizontalDeviceSkeletonState extends State<_HorizontalDeviceSkeleton>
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
    return FadeTransition(
      opacity: _breath,
      child: MobileCard(
        radius: 14,
        child: SizedBox(
          height: 88,
          child: Row(
            children: [
              Container(width: 132, height: 88, color: tint),
              Expanded(
                child: Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 16),
                  child: Column(
                    mainAxisAlignment: MainAxisAlignment.center,
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Container(
                        width: 132,
                        height: 15,
                        decoration: BoxDecoration(
                          color: tint,
                          borderRadius: BorderRadius.circular(6),
                        ),
                      ),
                      const SizedBox(height: 10),
                      Container(
                        width: 20,
                        height: 20,
                        decoration: BoxDecoration(
                          color: tint,
                          borderRadius: BorderRadius.circular(5),
                        ),
                      ),
                    ],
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
