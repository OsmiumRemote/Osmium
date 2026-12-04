import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../../services/session/host_session_controller.dart';
import '../../services/signaling/signaling_client.dart';
import '../../state/host_controller.dart';
import '../theme/osmium_linux_theme.dart';
import '../widgets/osmium_card.dart';

/// Host window home: signaling status light on top, then the "本设备" card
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
            'Osmium设备ID: ${controller.formattedDeviceId} | '
            '远控代码: ${controller.accessCode}',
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
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return ListenableBuilder(
      listenable: Listenable.merge([controller, controller.session]),
      builder: (context, _) {
        return SingleChildScrollView(
          padding: OsmiumLinuxTheme.pagePadding,
          child: Center(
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
                        const Text(
                          '运行日志',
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
    if (controller.registerError != null &&
        controller.signalingState != SignalingConnectionState.connected) {
      return (color: OsmiumLinuxTheme.danger, label: '信令注册受阻');
    }
    switch (controller.signalingState) {
      case SignalingConnectionState.connected:
        return (color: OsmiumLinuxTheme.success, label: '信令已连接');
      case SignalingConnectionState.connecting:
        return (color: OsmiumLinuxTheme.warning, label: '信令连接中…');
      case SignalingConnectionState.disconnected:
        return (color: OsmiumLinuxTheme.danger, label: '信令未连接（自动重连中）');
    }
  }

  @override
  Widget build(BuildContext context) {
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
                      '信令服务器 ${controller.signaling.serverUrl}'
                          '${registeredAt == null ? '' : ' · 注册于 ${_hhmm(registeredAt)}'}',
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
                const Text(
                  'osmium-linux-daemon 正在运行',
                  style: TextStyle(fontSize: 13, fontWeight: FontWeight.w600),
                ),
                const SizedBox(height: 4),
                Text(
                  '它正占用本设备码（同一 identity.txt）。请先停止 osmium-linux-host '
                  '服务，UI 才能接收会话。'
                  '${controller.daemonStatus == null ? '' : '\n${controller.daemonStatus}'}',
                  style: TextStyle(fontSize: 11, color: secondary, height: 1.5),
                ),
              ],
            ),
          ),
          const SizedBox(width: 12),
          FilledButton.tonal(
            onPressed: controller.stopDaemon,
            child: const Text('停止服务'),
          ),
          const SizedBox(width: 8),
          OutlinedButton(
            onPressed: controller.startDaemon,
            child: const Text('启动服务'),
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
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final session = controller.session;
    final phase = session.phase;
    final (color, label) = switch (phase) {
      HostSessionPhase.streaming => (
        OsmiumLinuxTheme.success,
        '远控会话进行中',
      ),
      HostSessionPhase.connecting => (
        OsmiumLinuxTheme.warning,
        '正在建立会话…',
      ),
      HostSessionPhase.idle => (const Color(0xFF8A8A8E), '无远控会话'),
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
                            '对端连接后此处显示会话状态；本机作为被控端运行。')
                      : '会话 ${_formatSessionId(session.sessionId)}'
                            '${since == null ? '' : ' · 已连接 ${_elapsed(since)}'}',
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
            child: const Text('断开'),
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

/// "本设备" card: device code on the left, access-code pill plus share button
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
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final idColumn = Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      mainAxisSize: MainAxisSize.min,
      children: [
        Text('本设备ID', style: TextStyle(fontSize: 12, color: secondary)),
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
        Text('验证码：', style: TextStyle(fontSize: 13, color: secondary)),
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
          tooltip: codeVisible ? '隐藏验证码' : '显示验证码',
          onPressed: onToggleCode,
        ),
        _PillIcon(
          icon: Icons.refresh,
          tooltip: '刷新验证码',
          onPressed: controller.resetAccessCode,
        ),
      ],
    );
    final share = FilledButton.tonal(
      onPressed: onCopy,
      style: FilledButton.styleFrom(minimumSize: const Size(0, 40)),
      child: Text(copied ? '已复制 ✓' : '复制并分享'),
    );

    return OsmiumCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          const Text(
            '本设备',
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
