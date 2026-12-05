import 'dart:async';
import 'dart:io';

import 'package:flutter/foundation.dart';

/// Minimal system-clipboard bridge for the aux clipboard channel: watches the
/// local clipboard (polling `wl-paste` / `xclip -o`) and writes received text
/// (`wl-copy` / `xclip -i`). Images and file transfer stay Stage 3; when no
/// clipboard tool exists the bridge is a silent no-op.
class LinuxClipboardBridge {
  LinuxClipboardBridge({this.pollInterval = const Duration(milliseconds: 800)});

  final Duration pollInterval;
  Timer? _timer;
  String _lastText = '';
  bool _missingToolLogged = false;

  static Future<String?> _readTool() async {
    if (Platform.environment['WAYLAND_DISPLAY'] != null) {
      final wl = await _run('wl-paste', ['--no-newline']);
      if (wl != null) return wl;
    }
    final display = Platform.environment['DISPLAY'];
    if (display != null && display.isNotEmpty) {
      return _run('xclip', ['-selection', 'clipboard', '-o']);
    }
    return null;
  }

  static Future<String?> _run(String cmd, List<String> args) async {
    try {
      final result = await Process.run(cmd, args).timeout(
        const Duration(seconds: 2),
      );
      if (result.exitCode != 0) return null;
      return result.stdout as String;
    } catch (_) {
      return null;
    }
  }

  /// Starts watching the local clipboard; [onLocalText] fires on changes.
  void watchLocal(void Function(String text) onLocalText) {
    _timer?.cancel();
    _timer = Timer.periodic(pollInterval, (_) async {
      final text = await _readTool();
      if (text == null) {
        if (!_missingToolLogged) {
          _missingToolLogged = true;
          debugPrint(
            '[Clipboard] no wl-paste/xclip available; local clipboard '
            'watch disabled',
          );
        }
        return;
      }
      if (text.isEmpty || text == _lastText) return;
      _lastText = text;
      onLocalText(text);
    });
  }

  /// Writes peer clipboard text into the local clipboard.
  Future<void> writeText(String text) async {
    _lastText = text;
    if (Platform.environment['WAYLAND_DISPLAY'] != null) {
      final ok = await _feed('wl-copy', const [], text);
      if (ok) return;
    }
    final display = Platform.environment['DISPLAY'];
    if (display != null && display.isNotEmpty) {
      await _feed('xclip', ['-selection', 'clipboard', '-i'], text);
    }
  }

  static Future<bool> _feed(String cmd, List<String> args, String text) async {
    try {
      final process = await Process.start(cmd, args);
      process.stdin.write(text);
      await process.stdin.close();
      await process.exitCode.timeout(const Duration(seconds: 2));
      return true;
    } catch (_) {
      return false;
    }
  }

  void dispose() {
    _timer?.cancel();
    _timer = null;
  }
}
