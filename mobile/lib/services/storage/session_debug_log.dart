import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:flutter/foundation.dart' show visibleForTesting;
import 'package:path_provider/path_provider.dart';

typedef SavedSessionDebugLog = ({
  String name,
  DateTime startedAt,
  DateTime updatedAt,
  int sizeBytes,
  int attemptCount,
  bool isActive,
});

class SessionDebugLog {
  SessionDebugLog() : this._(DateTime.now());

  @visibleForTesting
  SessionDebugLog.at(DateTime start) : this._(start);

  SessionDebugLog._(DateTime start) : attemptId = _nextId(start) {
    _active.add(this);
    unawaited(
      _queue(() async {
        try {
          _file = await _dailyFile(start);
        } catch (_) {
          _writeFailed = true;
        }
      }),
    );
  }

  static final _saved = RegExp(r'^osmium-(session|daily)-(\d{1,18})\.log$');
  static final _export = RegExp(r'^osmium-export-\d{1,18}\.log$');
  static const _rotateBytes = 8 * 1024 * 1024;
  static const _flushInterval = Duration(seconds: 3);
  static const _sampleIntervalMs = 1000;
  static int _lastId = 0;
  static final _active = <SessionDebugLog>{};
  static File? _lastDaily;
  static Future<void> _operations = Future.value();

  @visibleForTesting
  static Directory? directoryOverride;

  static int _nextId(DateTime time) {
    final id = time.microsecondsSinceEpoch;
    return _lastId = id > _lastId ? id : _lastId + 1;
  }

  // All writers run on the UI isolate. Serialize file selection, appends,
  // snapshots and deletion, including during overlapping reconnects.
  static Future<T> _queue<T>(Future<T> Function() action) {
    final next = _operations.then((_) => action());
    _operations = next.then<void>((_) {}, onError: (Object _) {});
    return next;
  }

  static Future<Directory> _directory() async {
    var directory = directoryOverride;
    if (directory == null) {
      final root = Platform.isIOS
          ? await getApplicationDocumentsDirectory()
          : await getApplicationSupportDirectory();
      directory = Directory('${root.path}/session-logs');
    }
    if (await FileSystemEntity.isLink(directory.path)) {
      throw const FileSystemException('Invalid session log directory');
    }
    return directory;
  }

  static bool _isActive(File file) =>
      _active.any((log) => log._file?.uri == file.uri);

  static Future<void> _cleanExports(
    Directory directory, {
    bool all = false,
  }) async {
    final cutoff = DateTime.now().subtract(const Duration(days: 1));
    await for (final entry in directory.list(followLinks: false)) {
      if (entry is! File) continue;
      final name = entry.uri.pathSegments.last;
      if (_export.firstMatch(name)?.end != name.length) continue;
      try {
        if (all || (await entry.lastModified()).isBefore(cutoff)) {
          await entry.delete();
        }
      } on FileSystemException {
        // The receiving app may still be reading this disposable copy.
      }
    }
  }

  static Future<File> _newFile(
    Directory directory,
    String prefix,
    int id,
  ) async {
    while (true) {
      final file = File('${directory.path}/osmium-$prefix-$id.log');
      try {
        return await file.create(exclusive: true);
      } on PathExistsException {
        id++;
      }
    }
  }

  static bool _sameDay(int stamp, DateTime start) {
    final day = DateTime.fromMicrosecondsSinceEpoch(stamp);
    return day.year == start.year &&
        day.month == start.month &&
        day.day == start.day;
  }

  // A long session stays intact. Only rotate at the next attempt boundary.
  static Future<File> _dailyFile(DateTime start) async {
    final directory = await _directory();
    await directory.create(recursive: true);
    // Do not enumerate a large legacy log directory on every reconnect.
    final previous = _lastDaily;
    if (previous != null &&
        previous.parent.uri == directory.uri &&
        _sameDay(
          int.parse(_saved.firstMatch(previous.uri.pathSegments.last)![2]!),
          start,
        ) &&
        await FileSystemEntity.type(previous.path, followLinks: false) ==
            FileSystemEntityType.file &&
        await previous.length() < _rotateBytes) {
      return previous;
    }
    File? latest;
    var latestId = 0;
    await for (final entry in directory.list(followLinks: false)) {
      if (entry is! File) continue;
      final match = _saved.firstMatch(entry.uri.pathSegments.last);
      if (match == null || match[1] != 'daily') continue;
      final stamp = int.parse(match[2]!);
      if (stamp > latestId && _sameDay(stamp, start)) {
        latest = entry;
        latestId = stamp;
      }
    }
    if (latest != null && await latest.length() < _rotateBytes) {
      // A process kill can leave a partial JSON line. Never join it to a new start.
      if (!await _endsInNewline(latest)) {
        await latest.writeAsString('\n', mode: FileMode.append);
      }
      return _lastDaily = latest;
    }
    final id = start.microsecondsSinceEpoch;
    return _lastDaily = await _newFile(
      directory,
      'daily',
      id > latestId ? id : latestId + 1,
    );
  }

  static Future<bool> _endsInNewline(File file) async {
    final handle = await file.open();
    try {
      final length = await handle.length();
      if (length == 0) return true;
      await handle.setPosition(length - 1);
      return await handle.readByte() == 10;
    } finally {
      await handle.close();
    }
  }

  static void _flushActive() {
    for (final log in _active) {
      log._flush();
    }
  }

  static Future<List<SavedSessionDebugLog>> listSaved() {
    _flushActive();
    return _queue(() async {
      final directory = await _directory();
      if (!await directory.exists()) return <SavedSessionDebugLog>[];
      await _cleanExports(directory);
      final logs = <SavedSessionDebugLog>[];
      await for (final entry in directory.list(followLinks: false)) {
        if (entry is! File) continue;
        final name = entry.uri.pathSegments.last;
        final match = _saved.firstMatch(name);
        if (match == null) continue;
        final stat = await entry.stat();
        if (stat.type != FileSystemEntityType.file || stat.size == 0) continue;
        final count = match[1] == 'session' ? 1 : await _attempts(entry, stat);
        logs.add((
          name: name,
          startedAt: DateTime.fromMicrosecondsSinceEpoch(int.parse(match[2]!)),
          updatedAt: stat.modified,
          sizeBytes: stat.size,
          attemptCount: count,
          isActive: _isActive(entry),
        ));
      }
      logs.sort((a, b) => b.startedAt.compareTo(a.startedAt));
      return logs;
    });
  }

  // Reconstruct from the stream after a restart. Never load a whole day into RAM.
  static final _counts = <Uri, ({int size, DateTime modified, int count})>{};
  static Future<int> _attempts(File file, FileStat stat) async {
    final saved = _counts[file.uri];
    if (saved != null &&
        saved.size == stat.size &&
        saved.modified == stat.modified) {
      return saved.count;
    }
    final count = await file
        .openRead()
        .transform(const Utf8Decoder(allowMalformed: true))
        .transform(const LineSplitter())
        .where((line) => line.contains('"event":"session_started"'))
        .length;
    _counts[file.uri] = (
      size: stat.size,
      modified: stat.modified,
      count: count,
    );
    return count;
  }

  static bool _valid(String name) =>
      _saved.firstMatch(name)?.end == name.length;

  static Future<bool> deleteSaved(String name) async =>
      (await deleteMany([name])).isEmpty;

  static Future<Set<String>> deleteMany(Iterable<String> names) {
    final selected = names.toSet();
    return _queue(() async {
      final directory = await _directory();
      final failed = <String>{};
      for (final name in selected) {
        if (!_valid(name)) {
          failed.add(name);
          continue;
        }
        final file = File('${directory.path}/$name');
        if (_isActive(file)) {
          failed.add(name);
          continue;
        }
        try {
          final type = await FileSystemEntity.type(
            file.path,
            followLinks: false,
          );
          if (type == FileSystemEntityType.file) {
            await file.delete();
          } else if (type != FileSystemEntityType.notFound) {
            failed.add(name);
            continue;
          }
          _counts.remove(file.uri);
          if (_lastDaily?.uri == file.uri) _lastDaily = null;
        } on PathNotFoundException {
          // It was already removed.
        } on FileSystemException {
          failed.add(name);
        }
      }
      if (selected.length > failed.length && await directory.exists()) {
        await _cleanExports(directory, all: true);
      }
      return failed;
    });
  }

  // Share an immutable copy, never a URI granting access to future appends.
  static Future<String?> prepareShare(Iterable<String> names) {
    final selected = names.toSet().toList();
    if (selected.isEmpty || !selected.every(_valid)) return Future.value(null);
    _flushActive();
    return _queue(() async {
      File? snapshot;
      try {
        final directory = await _directory();
        await _cleanExports(directory);
        int stamp(String name) => int.parse(_saved.firstMatch(name)![2]!);
        selected.sort((a, b) => stamp(a).compareTo(stamp(b)));
        snapshot = await _newFile(directory, 'export', _nextId(DateTime.now()));
        final output = snapshot.openWrite();
        output.done.ignore();
        try {
          for (final name in selected) {
            final source = File('${directory.path}/$name');
            final type = await FileSystemEntity.type(
              source.path,
              followLinks: false,
            );
            if (type != FileSystemEntityType.file ||
                await source.length() == 0) {
              throw const FileSystemException('Log unavailable');
            }
            await output.addStream(source.openRead());
            if (!await _endsInNewline(source)) output.writeln();
          }
          await output.flush();
        } finally {
          await output.close();
        }
        return snapshot.uri.pathSegments.last;
      } catch (_) {
        try {
          await snapshot?.delete();
        } on FileSystemException {
          // Clean up on a later visit.
        }
        return null;
      }
    });
  }

  // A local timestamp, never the network session token or a device identifier.
  final int attemptId;
  File? _file;
  final _clock = Stopwatch()..start();
  final _pending = StringBuffer();
  Timer? _flushTimer;
  int _nextSampleMs = 0;
  bool _closed = false;
  bool _writeFailed = false;
  Future<void>? _closing;

  bool shouldSample({bool force = false}) {
    if (_closed || _writeFailed) return false;
    final now = _clock.elapsedMilliseconds;
    if (!force && now < _nextSampleMs) return false;
    _nextSampleMs = now + _sampleIntervalMs;
    return true;
  }

  void record(String event, [Map<String, Object?> details = const {}]) {
    if (_closed || _writeFailed) return;
    _pending.writeln(
      jsonEncode({
        'time': DateTime.now().toIso8601String(),
        'elapsedMs': _clock.elapsedMilliseconds,
        'event': event,
        ...details,
        'attemptId': attemptId,
      }),
    );
    if (event == 'session_started') {
      _flush();
    } else {
      _flushTimer ??= Timer(_flushInterval, _flush);
    }
  }

  Future<void> close() {
    _closed = true;
    _flush();
    return _closing ??= _queue(() async {
      _active.remove(this);
    });
  }

  void _flush() {
    _flushTimer?.cancel();
    _flushTimer = null;
    if (_pending.isEmpty) return;
    final text = _pending.toString();
    _pending.clear();
    unawaited(
      _queue(() async {
        final file = _file;
        if (_writeFailed || file == null) return;
        try {
          await file.writeAsString(text, mode: FileMode.append, flush: true);
        } on FileSystemException {
          if (_lastDaily?.uri == file.uri) _lastDaily = null;
          _writeFailed = true;
        }
      }),
    );
  }
}
