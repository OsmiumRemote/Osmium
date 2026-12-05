import 'dart:io';

/// Tiny line logger shared by the host UI: mirrors every line to stdout (so
/// `flutter run` / a terminal shows the same evidence as the on-screen log)
/// and appends to `~/.config/osmium-linux-host/host_ui.log` when a sink is
/// attached. In-memory history feeds the UI's status surface.
class HostLog {
  HostLog._();

  static final List<String> lines = [];
  static final List<void Function(String)> _listeners = [];
  static File? _sink;
  static bool _initialized = false;

  /// Point the sink at a file (the store's `logPath`); existing content is
  /// kept and rotated away once it grows past 512 KiB.
  static void attachFile(String path) {
    try {
      final file = File(path);
      if (file.existsSync() && file.lengthSync() > 512 * 1024) {
        file.renameSync('$path.old');
      }
      _sink = file;
    } catch (_) {
      _sink = null;
    }
    if (!_initialized) {
      _initialized = true;
      info('osmium linux host ui starting');
    }
  }

  static void addListener(void Function(String) listener) =>
      _listeners.add(listener);

  static void removeListener(void Function(String) listener) =>
      _listeners.remove(listener);

  static void _emit(String level, String message) {
    final stamp = DateTime.now().toIso8601String().substring(11, 19);
    final line = '[$stamp][$level] $message';
    lines.add(line);
    if (lines.length > 500) lines.removeAt(0);
    // ignore: avoid_print
    print(line);
    try {
      _sink?.writeAsStringSync('$line\n', mode: FileMode.append);
    } catch (_) {
      // Logging must never take the app down.
    }
    for (final listener in List.of(_listeners)) {
      try {
        listener(line);
      } catch (_) {
        // A broken listener must not break logging.
      }
    }
  }

  static void info(String message) => _emit('info', message);
  static void warn(String message) => _emit('warn', message);
  static void error(String message) => _emit('error', message);
}
