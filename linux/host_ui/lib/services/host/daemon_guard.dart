import 'dart:async';
import 'dart:io';

import 'package:flutter/foundation.dart';

/// Daemon/UI mutual exclusion: the daemon and the UI share one device code
/// (`~/.config/osmium-linux-host/identity.txt`) and the signaling server only
/// allows one live registration per code (error 4024 deviceIdConflict). Before
/// accepting sessions the UI checks whether `osmium-linux-daemon` is online and
/// offers one-click stop/start.
///
/// Commands follow the task spec ("a systemctl command is enough"): the systemd unit
/// `osmium-linux-host` is preferred when it exists, with a direct process
/// fallback for manually-launched daemons (like this repo's dev setup).
class DaemonGuard {
  DaemonGuard({this.unitName = 'osmium-linux-host'});

  final String unitName;

  static const daemonProcessName = 'osmium-linux-daemon';

  // pgrep/pkill -x only match comm names up to 15 chars and
  // 'osmium-linux-daemon' is 18 — always match the full command line.
  static const _processPattern = 'osmium-linux-daemon';

  /// True when a daemon holds the shared device code.
  Future<bool> isDaemonActive() async {
    final viaSystemd = await _run('systemctl', [
      'is-active',
      '--quiet',
      unitName,
    ]);
    if (viaSystemd == true) return true;
    final viaProcess = await _run('pgrep', ['-f', _processPattern]);
    return viaProcess == true;
  }

  /// Stops the daemon (systemd unit first, process fallback). Returns a
  /// user-facing status line.
  Future<String> stopDaemon() async {
    if (await _hasUnit()) {
      final ok = await _run('systemctl', ['stop', unitName]);
      if (ok == true) return 'Stopped the $unitName service';
    }
    final killed = await _run('pkill', ['-f', _processPattern]);
    if (killed == true) return 'Stopped the $daemonProcessName process';
    if (!await isDaemonActive()) return 'daemon was not running';
    return 'Stop failed: stop $daemonProcessName manually';
  }

  /// Starts the daemon again when a systemd unit exists; manual launches stay
  /// manual (the UI will not guess CLI flags like --name).
  Future<String> startDaemon() async {
    if (!await _hasUnit()) {
      return 'No $unitName systemd unit found; start $daemonProcessName manually';
    }
    final ok = await _run('systemctl', ['start', unitName]);
    return ok == true
        ? 'Started the $unitName service'
        : 'Start failed: check systemctl status $unitName';
  }

  Future<bool> _hasUnit() async {
    final ok = await _run('systemctl', ['cat', unitName]);
    return ok == true;
  }

  /// Runs a command without a shell. Returns exit-status-as-bool, or null
  /// when the command could not run at all.
  static Future<bool?> _run(String cmd, List<String> args) async {
    try {
      final result = await Process.run(cmd, args).timeout(
        const Duration(seconds: 5),
      );
      return result.exitCode == 0;
    } catch (e) {
      debugPrint('[DaemonGuard] $cmd failed: $e');
      return null;
    }
  }
}
