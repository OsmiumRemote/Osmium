import 'package:flutter/material.dart';

import '../../state/host_controller.dart';
import '../host/host_page.dart';
import '../settings/settings_page.dart';
import '../theme/osmium_linux_theme.dart';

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
  int _index = 0;

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final pages = [
      HostPage(controller: widget.controller),
      SettingsPage(controller: widget.controller),
    ];
    return Scaffold(
      body: Row(
        children: [
          Container(
            width: 176,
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
                  label: 'This Device',
                  selected: _index == 0,
                  onTap: () => setState(() => _index = 0),
                ),
                _RailItem(
                  icon: Icons.settings_rounded,
                  label: 'Settings',
                  selected: _index == 1,
                  onTap: () => setState(() => _index = 1),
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
        margin: const EdgeInsets.symmetric(horizontal: 10, vertical: 2),
        padding: const EdgeInsets.symmetric(horizontal: 12),
        decoration: BoxDecoration(
          borderRadius: BorderRadius.circular(8),
          color: selected
              ? brand.withValues(alpha: OsmiumLinuxTheme.isDark(context) ? 0.22 : 0.12)
              : Colors.transparent,
        ),
        child: Row(
          children: [
            Icon(icon, size: 17, color: selected ? brand : null),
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
