import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../../services/session/host_session_controller.dart';
import '../../services/signaling/signaling_client.dart';
import '../../core/i18n/osmium_strings.dart';
import '../../state/host_controller.dart';
import '../theme/osmium_linux_theme.dart';
import '../widgets/osmium_card.dart';

/// Host window home: signaling status light on top, then the "This Device" card
/// (device code + temporary access code) — the same content order as the mac
/// `LocalAccessCard` so both hosts read identically to the user.
class HostPage extends StatefulWidget {
  const HostPage({super.key, required this.controller});

  final HostController controller;

  @override
  State<HostPage> createState() => _HostPageState();
}

class _HostPageState extends State<HostPage> {
  bool _codeVisible = false;
  bool _copied = false;
  int _copyVersion = 0;

  HostController get controller => widget.controller;

  Future<void> _copyShareText() async {
    await Clipboard.setData(
      ClipboardData(
        text:
            'Osmium Device ID: ${controller.formattedDeviceId} | '
            'Access code: ${controller.accessCode}',
      ),
    );
    final version = ++_copyVersion;
    if (!mounted) return;
    setState(() => _copied = true);
    await Future<void>.delayed(const Duration(milliseconds: 1800));
    if (mounted && version == _copyVersion) setState(() => _copied = false);
  }

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return ListenableBuilder(
      listenable: Listenable.merge([controller, controller.session]),
      builder: (context, _) {
        return SingleChildScrollView(
          padding: OsmiumLinuxTheme.pagePadding,
          child: Align(
            alignment: Alignment.topCenter,
            child: ConstrainedBox(
              constraints: const BoxConstraints(
                maxWidth: OsmiumLinuxTheme.pageMaxWidth,
              ),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  if (controller.daemonActive) ...[
                    _DaemonBanner(controller: controller),
                    const SizedBox(height: 16),
                  ],
                  _StatusCard(controller: controller),
                  const SizedBox(height: 16),
                  _SessionCard(controller: controller),
                  const SizedBox(height: 16),
                  _AccessCard(
                    controller: controller,
                    codeVisible: _codeVisible,
                    copied: _copied,
                    onToggleCode: () =>
                        setState(() => _codeVisible = !_codeVisible),
                    onCopy: _copyShareText,
                  ),
                  const SizedBox(height: 16),
                  OsmiumCard(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Text(
                    strings.activityLog,
                          style: TextStyle(
                            fontSize: 13,
                            fontWeight: FontWeight.w600,
                          ),
                        ),
                        const SizedBox(height: 8),
                        Text(
                          controller.store.logPath,
                          style: TextStyle(fontSize: 11, color: secondary),
                        ),
                      ],
                    ),
                  ),
                ],
              ),
            ),
          ),
        );
      },
    );
  }
}

/// Signaling connection state light + a short factual summary.
class _StatusCard extends StatelessWidget {
  const _StatusCard({required this.controller});

  final HostController controller;

  ({Color color, String label}) _stateVisual(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    if (controller.registerError != null &&
        controller.signalingState != SignalingConnectionState.connected) {
      return (color: OsmiumLinuxTheme.danger, label: strings.desc('Signaling registration blocked'));
    }
    switch (controller.signalingState) {
      case SignalingConnectionState.connected:
        return (color: OsmiumLinuxTheme.success, label: strings.statusConnected);
      case SignalingConnectionState.connecting:
        return (color: OsmiumLinuxTheme.warning, label: strings.desc('Signaling connecting…'));
      case SignalingConnectionState.disconnected:
        return (color: OsmiumLinuxTheme.danger, label: strings.desc('Signaling disconnected (auto-reconnecting)'));
    }
  }

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final visual = _stateVisual(context);
    final registeredAt = controller.registeredAt;
    return OsmiumCard(
      child: Row(
        children: [
          _StatusLight(color: visual.color),
          const SizedBox(width: 12),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  visual.label,
                  style: const TextStyle(
                    fontSize: 15,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const SizedBox(height: 4),
                Text(
                  controller.registerErrorText ??
                      (strings.desc('Signaling server ') +
                          controller.signaling.serverUrl +
                          '${registeredAt == null ? '' : ' · registered at ${_hhmm(registeredAt)}'}'),
                  style: TextStyle(
                    fontSize: 11,
                    color: controller.registerErrorText != null
                        ? OsmiumLinuxTheme.danger
                        : secondary,
                    fontFeatures: OsmiumLinuxTheme.tabular,
                  ),
                ),
              ],
            ),
          ),
          Flexible(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.end,
              children: [
                Text(
                  controller.identity.deviceName,
                  overflow: TextOverflow.ellipsis,
                  style: const TextStyle(
                    fontSize: 13,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const SizedBox(height: 4),
                Text(
                  controller.engineStatus,
                  overflow: TextOverflow.ellipsis,
                  style: TextStyle(
                    fontSize: 11,
                    color: secondary,
                    fontFeatures: OsmiumLinuxTheme.tabular,
                  ),
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }

  static String _hhmm(DateTime t) =>
      '${t.hour.toString().padLeft(2, '0')}:${t.minute.toString().padLeft(2, '0')}';
}

/// Pulsing dot, macOS-traffic-light style.
class _StatusLight extends StatelessWidget {
  const _StatusLight({required this.color});

  final Color color;

  @override
  Widget build(BuildContext context) {
    return TweenAnimationBuilder<double>(
      tween: Tween(begin: 0.55, end: 1),
      duration: const Duration(milliseconds: 1100),
      curve: Curves.easeInOut,
      builder: (context, value, _) => Opacity(
        opacity: value,
        child: Container(
          width: 12,
          height: 12,
          decoration: BoxDecoration(
            color: color,
            shape: BoxShape.circle,
            boxShadow: [
              BoxShadow(color: color.withValues(alpha: 0.45), blurRadius: 8),
            ],
          ),
        ),
      ),
    );
  }
}

/// UI/daemon mutual exclusion banner: the daemon holds the shared device
/// code, so the UI cannot accept sessions. One-click stop/start below.
class _DaemonBanner extends StatelessWidget {
  const _DaemonBanner({required this.controller});

  final HostController controller;

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return OsmiumCard(
      child: Row(
        children: [
          const _StatusLight(color: OsmiumLinuxTheme.warning),
          const SizedBox(width: 12),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  strings.desc('osmium-linux-daemon is running'),
                  style: TextStyle(fontSize: 13, fontWeight: FontWeight.w600),
                ),
                const SizedBox(height: 4),
                Text(
                  'It is occupying this device code (the same identity.txt). Stop the '
                  'osmium-linux-host service first so the UI can accept sessions.'
                  '${controller.daemonStatus == null ? '' : '\n${controller.daemonStatus}'}',
                  style: TextStyle(fontSize: 11, color: secondary, height: 1.5),
                ),
              ],
            ),
          ),
          const SizedBox(width: 12),
          FilledButton.tonal(
            onPressed: controller.stopDaemon,
            child: Text(strings.desc('Stop service')),
          ),
          const SizedBox(width: 8),
          OutlinedButton(
            onPressed: controller.startDaemon,
            child: Text(strings.desc('Start service')),
          ),
        ],
      ),
    );
  }
}

/// Session bridge state: phase light, current controller name, elapsed time
/// and the disconnect button (CancelHostTransport + StopHost + session_end).
class _SessionCard extends StatelessWidget {
  const _SessionCard({required this.controller});

  final HostController controller;

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final session = controller.session;
    final phase = session.phase;
    final (color, label) = switch (phase) {
      HostSessionPhase.streaming => (
        OsmiumLinuxTheme.success,
        strings.sessionActive,
      ),
      HostSessionPhase.connecting => (
        OsmiumLinuxTheme.warning,
        strings.statusConnecting,
      ),
      HostSessionPhase.idle => (const Color(0xFF8A8A8E), strings.sessionNone),
    };
    final since = session.streamingSince;
    return OsmiumCard(
      child: Row(
        children: [
          _StatusLight(color: color),
          const SizedBox(width: 12),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  session.controllerName == null
                      ? label
                      : '$label · ${session.controllerName}',
                  style: const TextStyle(
                    fontSize: 13,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const SizedBox(height: 4),
                Text(
                  phase == HostSessionPhase.idle
                      ? (session.lastError ??
                            (strings.desc('Session status will appear here once a peer connects; ') +
                                strings.desc('this machine runs as the host (the controlled side).')))
                      : (strings.desc('Session ') +
                          _formatSessionId(session.sessionId) +
                          '${since == null ? '' : ' · connected ${_elapsed(since)}'}'),
                  style: TextStyle(
                    fontSize: 11,
                    color: phase == HostSessionPhase.idle &&
                            session.lastError != null
                        ? OsmiumLinuxTheme.danger
                        : secondary,
                    fontFeatures: OsmiumLinuxTheme.tabular,
                  ),
                ),
              ],
            ),
          ),
          const SizedBox(width: 12),
          OutlinedButton(
            onPressed:
                phase == HostSessionPhase.idle ? null : session.disconnect,
            style: OutlinedButton.styleFrom(
              foregroundColor: OsmiumLinuxTheme.danger,
            ),
            child: Text(strings.desc('Disconnect')),
          ),
        ],
      ),
    );
  }

  static String _formatSessionId(String? sid) =>
      sid == null || sid.length < 8 ? '—' : sid.substring(0, 8).toLowerCase();

  static String _elapsed(DateTime since) {
    final d = DateTime.now().difference(since);
    final mm = d.inMinutes.toString().padLeft(2, '0');
    final ss = (d.inSeconds % 60).toString().padLeft(2, '0');
    return '$mm:$ss';
  }
}

/// "This Device" card: device code on the left, access-code pill plus share button
/// on the right — direct port of the mac LocalAccessCard composition.
class _AccessCard extends StatelessWidget {
  const _AccessCard({
    required this.controller,
    required this.codeVisible,
    required this.copied,
    required this.onToggleCode,
    required this.onCopy,
  });

  final HostController controller;
  final bool codeVisible;
  final bool copied;
  final VoidCallback onToggleCode;
  final VoidCallback onCopy;

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final idColumn = Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      mainAxisSize: MainAxisSize.min,
      children: [
        Text(strings.deviceId, style: TextStyle(fontSize: 12, color: secondary)),
        const SizedBox(height: 6),
        Text(
          controller.initialized ? controller.formattedDeviceId : '—',
          style: const TextStyle(
            fontSize: 26,
            fontWeight: FontWeight.w600,
            height: 1.15,
            fontFeatures: OsmiumLinuxTheme.tabular,
          ),
        ),
      ],
    );
    final codePill = _Pill(
      children: [
        Text(strings.accessCode + ':', style: TextStyle(fontSize: 13, color: secondary)),
        Expanded(
          child: Text(
            codeVisible ? controller.accessCode : '••••••',
            style: const TextStyle(
              fontSize: 15,
              fontWeight: FontWeight.w600,
              fontFeatures: OsmiumLinuxTheme.tabular,
            ),
          ),
        ),
        _PillIcon(
          icon: codeVisible ? Icons.visibility_off : Icons.visibility,
          tooltip: codeVisible ? strings.hideCode : strings.showCode,
          onPressed: onToggleCode,
        ),
        _PillIcon(
          icon: Icons.refresh,
          tooltip: strings.desc('Refresh code'),
          onPressed: controller.resetAccessCode,
        ),
      ],
    );
    final share = FilledButton.tonal(
      onPressed: onCopy,
      style: FilledButton.styleFrom(minimumSize: const Size(0, 40)),
      child: Text(copied ? strings.copied : strings.copyShare),
    );

    return OsmiumCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Text(
                    strings.navThisDevice,
            style: TextStyle(fontSize: 15, fontWeight: FontWeight.w600),
          ),
          const SizedBox(height: 18),
          LayoutBuilder(
            builder: (context, constraints) {
              if (constraints.maxWidth < 560) {
                return Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    idColumn,
                    const SizedBox(height: 14),
                    Row(
                      crossAxisAlignment: CrossAxisAlignment.end,
                      children: [
                        Expanded(child: codePill),
                        const SizedBox(width: 12),
                        share,
                      ],
                    ),
                  ],
                );
              }
              return Row(
                crossAxisAlignment: CrossAxisAlignment.end,
                children: [
                  Expanded(child: idColumn),
                  SizedBox(width: 320, child: codePill),
                  const SizedBox(width: 20),
                  share,
                ],
              );
            },
          ),
        ],
      ),
    );
  }
}

/// Windows `OsmiumSubtlePillBrush` strip, one control height tall.
class _Pill extends StatelessWidget {
  const _Pill({required this.children});

  final List<Widget> children;

  @override
  Widget build(BuildContext context) {
    return Container(
      height: 40,
      padding: const EdgeInsets.only(left: 12, right: 6),
      decoration: BoxDecoration(
        color: OsmiumLinuxTheme.isDark(context)
            ? const Color(0x16FFFFFF)
            : const Color(0x0B000000),
        borderRadius: BorderRadius.circular(6),
      ),
      child: Row(children: children),
    );
  }
}

class _PillIcon extends StatelessWidget {
  const _PillIcon({
    required this.icon,
    required this.tooltip,
    required this.onPressed,
  });

  final IconData icon;
  final String tooltip;
  final VoidCallback onPressed;

  @override
  Widget build(BuildContext context) {
    return Tooltip(
      message: tooltip,
      child: IconButton(
        icon: Icon(icon, size: 16),
        padding: EdgeInsets.zero,
        constraints: const BoxConstraints.tightFor(width: 28, height: 28),
        onPressed: onPressed,
      ),
    );
  }
}
