import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:flutter/material.dart';

import '../../state/host_controller.dart';
import '../../core/i18n/osmium_strings.dart';
import '../assist/remote_assist_page.dart';
import '../devices/my_devices_page.dart';
import '../host/host_page.dart';
import '../settings/settings_page.dart';
import '../theme/osmium_linux_theme.dart';
import '../../services/ui/window_mode.dart';

/// Main window shell: compact left rail (This Device / Settings) with the Osmium title in
/// the header — the Linux twin of `mac/lib/ui/shell/mac_shell.dart`, reduced
/// to the host-window destinations of Stage 1.
class LinuxShell extends StatefulWidget {
  const LinuxShell({super.key, required this.controller});

  final HostController controller;

  @override
  State<LinuxShell> createState() => _LinuxShellState();
}

class _LinuxShellState extends State<LinuxShell> {
  Timer? _approvalTimer;
  String? _approvalShowing;

  static String get _configDir {
    final home = Platform.environment['HOME'] ?? '.';
    return '$home/.config/osmium-linux-host';
  }

  @override
  void initState() {
    super.initState();
    // Apply the persisted window mode once the GTK window exists.
    WidgetsBinding.instance.addPostFrameCallback((_) {
      WindowModeService.apply(widget.controller.settings.windowMode);
    });
    // Session approval watcher (Windows RequireApprovalDialog parity): poll the
    // daemon's approval-pending.json and answer with approval-decision.json.
    _approvalTimer = Timer.periodic(
      const Duration(seconds: 1),
      (_) => _pollApproval(),
    );
  }

  Future<void> _pollApproval() async {
    if (!mounted) return;
    final pending = File('$_configDir/approval-pending.json');
    if (!pending.existsSync()) return;
    final raw = await pending.readAsString();
    if (_approvalShowing == raw) return;
    _approvalShowing = raw;
    String sid = '';
    String client = '';
    try {
      final parsed = jsonDecode(raw) as Map<String, dynamic>;
      sid = '${parsed['sessionId'] ?? ''}';
      client = '${parsed['clientName'] ?? ''}';
    } catch (_) {}
    if (!mounted) return;
    final allowed = await showDialog<bool>(
      context: context,
      barrierDismissible: false,
      builder: (ctx) => AlertDialog(
        title: const Text('Incoming session'),
        content: Text('$client wants to control this device.'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('Deny'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('Allow'),
          ),
        ],
      ),
    );
    final decision = File('$_configDir/approval-decision.json');
    await decision.writeAsString(
      jsonEncode({'sessionId': sid, 'decision': (allowed ?? false) ? 'allow' : 'deny'}),
    );
    _approvalShowing = null;
  }

  @override
  void dispose() {
    _approvalTimer?.cancel();
    super.dispose();
  }

  int _index = 0;

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final strings = OsmiumStrings.of(context);
    final pages = [
      HostPage(controller: widget.controller),
      MyDevicesPage(controller: widget.controller),
      RemoteAssistPage(controller: widget.controller),
      SettingsPage(controller: widget.controller),
    ];
    return Scaffold(
      body: Stack(
        fit: StackFit.expand,
        children: [
          Row(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Container(
            width: 208,
            color: OsmiumLinuxTheme.isDark(context)
                ? const Color(0x16161616)
                : const Color(0x0A000000),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                Padding(
                  padding: const EdgeInsets.fromLTRB(20, 22, 20, 18),
                  child: Row(
                    children: [
                      Icon(
                        Icons.screenshot_monitor_rounded,
                        color: OsmiumLinuxTheme.brand(context),
                        size: 22,
                      ),
                      const SizedBox(width: 10),
                      const Text(
                        'Osmium',
                        style: TextStyle(
                          fontSize: 16,
                          fontWeight: FontWeight.w700,
                          letterSpacing: 0.2,
                        ),
                      ),
                    ],
                  ),
                ),
                _RailItem(
                  icon: Icons.computer_rounded,
                  label: strings.navThisDevice,
                  selected: _index == 0,
                  onTap: () => setState(() => _index = 0),
                ),
                _RailItem(
                  icon: Icons.devices_other_rounded,
                  label: strings.navMyDevices,
                  selected: _index == 1,
                  onTap: () => setState(() => _index = 1),
                ),
                _RailItem(
                  icon: Icons.support_agent_rounded,
                  label: strings.navRemoteAssist,
                  selected: _index == 2,
                  onTap: () => setState(() => _index = 2),
                ),
                _RailItem(
                  icon: Icons.settings_rounded,
                  label: strings.navSettings,
                  selected: _index == 3,
                  onTap: () => setState(() => _index = 3),
                ),
                const Spacer(),
                Padding(
                  padding: const EdgeInsets.all(16),
                  child: Text(
                    'Linux Host · Stage 2',
                    style: TextStyle(fontSize: 10, color: secondary),
                  ),
                ),
              ],
            ),
          ),
          VerticalDivider(
            width: 1,
            thickness: 1,
            color: OsmiumLinuxTheme.divider(context),
          ),
          Expanded(child: pages[_index]),
        ],
          ),
          if (widget.controller.settings.privacyScreen)
            Positioned.fill(
              child: _PrivacyScreenCover(),
            ),
          if (widget.controller.settings.showOsd && _index == 0)
            Positioned(
              right: 16,
              bottom: 16,
              child: _PerformanceOsd(controller: widget.controller),
            ),
        ],
      ),
    );
  }
}

/// Privacy cover (Windows privacy-screen wallpaper parity): a full-window
/// black cover so the local person cannot see the remote session. Drawn over
/// the app content only; it never intercepts input.
class _PrivacyScreenCover extends StatelessWidget {
  @override
  Widget build(BuildContext context) {
    return IgnorePointer(
      child: Container(
        color: const Color(0xFF000000),
        alignment: Alignment.center,
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(
              Icons.visibility_off_rounded,
              size: 40,
              color: OsmiumLinuxTheme.brand(context),
            ),
            const SizedBox(height: 12),
            const Text(
              'Privacy screen is active',
              style: TextStyle(color: Colors.white70, fontSize: 13),
            ),
            const SizedBox(height: 4),
            const Text(
              'The remote session is hidden from this display',
              style: TextStyle(color: Colors.white38, fontSize: 11),
            ),
          ],
        ),
      ),
    );
  }
}

/// Performance/status OSD (Windows `Set_PerfOverlay`): a compact always-on-top
/// readout of the host state. Drawn inside the app; it never intercepts input.
class _PerformanceOsd extends StatelessWidget {
  const _PerformanceOsd({required this.controller});

  final HostController controller;

  @override
  Widget build(BuildContext context) {
    final dark = OsmiumLinuxTheme.isDark(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final t = OsmiumStrings.of(context);
    final rows = <String>[
      '${t.desc('device')} ${controller.formattedDeviceId}',
      controller.daemonActive ? t.desc('daemon online') : t.desc('daemon offline'),
      controller.engineLoaded ? t.desc('engine loaded') : t.desc('engine unavailable'),
      controller.settings.daemonVideoArgs.isEmpty
          ? t.desc('caps default')
          : controller.settings.daemonVideoArgs.join(' '),
    ];
    return IgnorePointer(
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 9),
        decoration: BoxDecoration(
          color: dark ? const Color(0xCC1A1A1A) : const Color(0xCCFFFFFF),
          borderRadius: BorderRadius.circular(OsmiumLinuxTheme.cardRadius),
          border: Border.all(color: OsmiumLinuxTheme.cardStroke(context)),
        ),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          mainAxisSize: MainAxisSize.min,
          children: [
            Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                Icon(
                  Icons.speed_rounded,
                  size: 14,
                  color: OsmiumLinuxTheme.brand(context),
                ),
                const SizedBox(width: 6),
                Text(
                  t.desc('Status'),
                  style: TextStyle(fontSize: 11, fontWeight: FontWeight.w600),
                ),
              ],
            ),
            const SizedBox(height: 4),
            for (final row in rows)
              Text(
                row,
                style: TextStyle(
                  fontSize: 10,
                  height: 1.45,
                  color: secondary,
                  fontFeatures: OsmiumLinuxTheme.tabular,
                ),
              ),
          ],
        ),
      ),
    );
  }
}

class _RailItem extends StatelessWidget {
  const _RailItem({
    required this.icon,
    required this.label,
    required this.selected,
    required this.onTap,
  });

  final IconData icon;
  final String label;
  final bool selected;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final brand = OsmiumLinuxTheme.brand(context);
    return InkWell(
      onTap: onTap,
      child: Container(
        height: 40,
        margin: const EdgeInsets.symmetric(horizontal: 6, vertical: 2),
        decoration: BoxDecoration(
          borderRadius: BorderRadius.circular(4),
          color: selected
              ? brand.withValues(alpha: OsmiumLinuxTheme.isDark(context) ? 0.20 : 0.10)
              : Colors.transparent,
        ),
        child: Row(
          children: [
            // WinUI NavigationView selection indicator: 3px accent bar.
            Container(
              width: 3,
              height: 18,
              decoration: BoxDecoration(
                color: selected ? brand : Colors.transparent,
                borderRadius: BorderRadius.circular(2),
              ),
            ),
            Padding(
              padding: const EdgeInsets.only(left: 12),
              child: Icon(icon, size: 17, color: selected ? brand : null),
            ),
            const SizedBox(width: 10),
            Flexible(
              child: FittedBox(
                fit: BoxFit.scaleDown,
                child: Text(
                  label,
                  style: TextStyle(
                    fontSize: 13,
                    fontWeight: selected ? FontWeight.w600 : FontWeight.w400,
                    color: selected ? brand : null,
                  ),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
