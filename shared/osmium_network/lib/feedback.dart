import 'dart:convert';
import 'dart:io';
import 'dart:isolate';

import 'package:crypto/crypto.dart';

String feedbackOwner(String userId) =>
    sha256.convert(utf8.encode(userId)).toString().substring(0, 24);

const _limits = [
  0,
  1,
  1,
  1,
  1,
  1,
  1,
  1,
  1,
  1,
  1000,
  60000,
  1000,
  1000000,
  1,
  1,
  1,
  1,
  1,
  1,
  1,
];

class FeedbackRecord {
  FeedbackRecord._(
    this.started,
    this._owner, {
    this.host = false,
    this.legacy = false,
  });

  final DateTime started;
  final bool host;
  final bool legacy;
  final String _owner;
  final _events = <List<int>>[];
  int _duration = 0;
  int _route = 0;
  int _sampleAt = -5;
  int get seconds => _duration;

  bool belongsTo(String userId) =>
      userId.isNotEmpty && feedbackOwner(userId) == _owner;

  String get displayTime {
    final date = started.toLocal().toString().split('.').first;
    final duration = Duration(seconds: seconds).toString().split('.').first;
    return '$date - $duration';
  }

  void _add(int offset, int code, [int value = 1]) {
    if (offset < 0 ||
        offset > 604800 ||
        code < 1 ||
        code >= _limits.length ||
        value < 0 ||
        value > _limits[code]) {
      return;
    }
    if (_events.length == 48) _events.removeAt(4);
    _events.add([offset, code, value]);
    if (offset > _duration) _duration = offset;
  }

  void _routeChanged(int elapsed, int route) {
    if (_route == route || route < 1 || route > 4) return;
    if (_route != 0) _add(elapsed, 20);
    _route = route;
    _add(elapsed, switch (route) {
      1 => 2,
      4 => 4,
      _ => 3,
    });
  }

  void _sample(
    int elapsed, {
    int? route,
    num? loss,
    num? rttMs,
    num? fps,
    num? bitrateKbps,
  }) {
    if (route != null) _routeChanged(elapsed, route);
    if (elapsed - _sampleAt < 5) return;
    _sampleAt = elapsed;
    void measure(int code, num? value) {
      if (value != null && value.isFinite && value >= 0) {
        _add(elapsed, code, value.clamp(0, _limits[code]).round());
      }
    }

    measure(10, loss == null ? null : loss * 10);
    measure(11, rttMs);
    measure(12, fps);
    measure(13, bitrateKbps);
  }

  Map<String, Object> toJson() => {
    'at': started.millisecondsSinceEpoch ~/ 60000 * 60,
    'role': host ? 'host' : 'controller',
    'duration': seconds,
    'events': _events.map((event) => List<int>.of(event)).toList(),
  };

  static Future<List<FeedbackRecord>> load(
    Directory directory,
    String userId, {
    Set<String> active = const {},
  }) {
    if (userId.isEmpty) return Future.value([]);
    final owner = feedbackOwner(userId);
    final path = directory.path;
    final excluded = Set<String>.of(active);
    return Isolate.run(() => _read(path, owner, excluded));
  }

  static List<FeedbackRecord> _read(
    String path,
    String owner,
    Set<String> excluded,
  ) {
    final directory = Directory(path);
    if (!directory.existsSync()) return [];
    final result = <FeedbackRecord>[];
    final files = <({File file, int stamp, bool debug})>[];
    final name = RegExp(r'^osmium-(session|metrics)-([0-9]{16,17})\.log$');
    final last = DateTime.now()
        .add(const Duration(days: 1))
        .microsecondsSinceEpoch;
    for (final file in directory.listSync(followLinks: false)) {
      if (file is! File) continue;
      final leaf = file.uri.pathSegments.last;
      final match = name.firstMatch(leaf);
      if (match == null || match.end != leaf.length || excluded.contains(leaf)) {
        continue;
      }
      final stamp = int.parse(match[2]!);
      if (stamp < 1577836800000000 || stamp > last) continue;
      files.add((file: file, stamp: stamp, debug: match[1] == 'session'));
    }
    files.sort((a, b) => b.stamp.compareTo(a.stamp));
    for (final entry in files.take(120)) {
      try {
        final started = DateTime.fromMicrosecondsSinceEpoch(entry.stamp);
        final record = entry.debug
            ? _debugLog(entry.file, started, owner)
            : _metricLog(entry.file, started, owner);
        if (record != null && record._events.isNotEmpty) result.add(record);
        if (result.length >= 60) break;
      } on FileSystemException {
        continue;
      } on FormatException {
        continue;
      }
    }
    return result;
  }

  static FeedbackRecord? _metricLog(File file, DateTime started, String owner) {
    if (file.lengthSync() > 8192) return null;
    final data = jsonDecode(file.readAsStringSync());
    if (data is! Map || data['owner'] != owner || data['events'] is! List) {
      return null;
    }
    final record = FeedbackRecord._(
      started,
      owner,
      host: data['role'] == 'host',
    );
    for (final event in data['events'] as List) {
      if (event case [int at, int code, int value]) {
        record._add(at, code, value);
      }
    }
    return record;
  }

  static FeedbackRecord? _debugLog(File file, DateTime started, String owner) {
    final reader = file.openSync();
    try {
      final size = reader.lengthSync();
      if (size < 2) return null;
      final start = utf8.decode(reader.readSync(8192), allowMalformed: true);
      final first = jsonDecode(start.split('\n').first);
      if (first is! Map || first['event'] != 'session_started') return null;
      final legacy = !first.containsKey('feedbackOwner');
      if (!legacy && first['feedbackOwner'] != owner) return null;
      final record = FeedbackRecord._(started, owner, legacy: legacy)
        .._add(0, 1);
      const maxBytes = 384 * 1024;
      reader.setPositionSync((size - maxBytes).clamp(0, size));
      final text = utf8.decode(reader.readSync(maxBytes), allowMalformed: true);
      for (final line in const LineSplitter().convert(text).skip(1)) {
        if (line.length > 16384 || !line.startsWith('{')) continue;
        try {
          final row = jsonDecode(line);
          if (row is! Map || row['elapsedMs'] is! int) continue;
          final elapsed = (row['elapsedMs'] as int) ~/ 1000;
          if (elapsed < 0 || elapsed > 604800) continue;
          num? metric(String key) => row[key] is num ? row[key] as num : null;
          switch (row['event']) {
            case 'phase' when row['phase'] == 'streaming':
              record._add(elapsed, 5);
            case 'first_frame_rendered':
              record._add(elapsed, 19);
            case 'route_changed' when row['current'] is int:
              record._routeChanged(elapsed, row['current'] as int);
            case 'video_sample':
              record._sample(
                elapsed,
                route: row['transportRoute'] is int
                    ? row['transportRoute'] as int
                    : null,
                loss: metric('packetLossPercent'),
                rttMs: metric('rttMs'),
                fps: metric('fps'),
                bitrateKbps: metric('bitrateKbps'),
              );
            case 'video_relay_recovery_started':
              record._add(elapsed, 9);
            case 'remote_ended':
              record._add(
                elapsed,
                row['reason'] == 'Connection timed out' ? 7 : 8,
              );
            case 'connect_exception' || 'connection_failed':
              record._add(elapsed, 18);
            case 'session_closed':
              record._add(elapsed, 6);
          }
        } on FormatException {
          continue;
        }
      }
      return record._events.length < 2 ? null : record;
    } finally {
      reader.closeSync();
    }
  }
}

class FeedbackJournal {
  FeedbackJournal(
    String userId,
    Future<Directory> Function() directory, {
    required bool host,
  }) : _data = FeedbackRecord._(
         DateTime.now(),
         feedbackOwner(userId),
         host: host,
       ) {
    _file = _prepare(directory);
    _data._add(0, 1);
    _persist();
  }

  final FeedbackRecord _data;
  late final Future<File?> _file;
  final _timer = Stopwatch()..start();
  Future<void> _pending = Future.value();
  bool _finished = false;
  int _nextWrite = 10;
  bool _saving = false;
  int get _seconds => _timer.elapsed.inSeconds.clamp(0, 604800);

  Future<File?> _prepare(Future<Directory> Function() directory) async {
    try {
      final root = await directory();
      await root.create(recursive: true);
      final name = RegExp(r'^osmium-metrics-[0-9]{16,17}\.log$');
      final files = await root
          .list(followLinks: false)
          .where(
            (file) => file is File && name.hasMatch(file.uri.pathSegments.last),
          )
          .toList();
      files.sort((a, b) => b.path.compareTo(a.path));
      for (final file in files.skip(59)) {
        try {
          await file.delete();
        } on FileSystemException {
          continue;
        }
      }
      return File(
        '${root.path}/osmium-metrics-${_data.started.microsecondsSinceEpoch}.log',
      );
    } catch (_) {
      return null;
    }
  }

  void mark(int code) {
    if (!_finished) _data._add(_seconds, code);
  }

  void sample(int route, {num? loss, num? rttMs, num? fps, num? bitrateKbps}) {
    if (_finished) return;
    final seconds = _seconds;
    _data._sample(
      seconds,
      route: route,
      loss: loss,
      rttMs: rttMs,
      fps: fps,
      bitrateKbps: bitrateKbps,
    );
    if (seconds >= _nextWrite && !_saving) {
      _nextWrite = seconds + 10;
      _persist();
    }
  }

  void _persist() {
    _saving = true;
    _pending = _pending.then((_) async {
      try {
        final file = await _file;
        if (file == null) return;
        final document = jsonEncode({'owner': _data._owner, ..._data.toJson()});
        final tmp = File('${file.path}.part');
        await tmp.writeAsString(document);
        await tmp.rename(file.path);
      } on FileSystemException {
        return;
      } finally {
        _saving = false;
      }
    });
  }

  void finish({bool interrupted = false}) {
    if (_finished) return;
    _data._add(_seconds, interrupted ? 8 : 6);
    _finished = true;
    _persist();
  }
}

class FeedbackPortal {
  FeedbackPortal({
    required this.userId,
    required this.issue,
    required this.open,
  });
  final String? userId;
  final Future<String?> Function(String userId, List<FeedbackRecord> logs)
  issue;
  final Future<bool> Function(String url) open;

  Future<bool> launch({
    required bool mine,
    List<FeedbackRecord> logs = const [],
    bool manual = false,
  }) async {
    final id = userId;
    if (logs.length > 6 ||
        (logs.isNotEmpty &&
            (id == null ||
                manual ||
                logs.any((item) => !item.belongsTo(id))))) {
      return false;
    }
    try {
      final page = Uri.https('feedback.osmium.org.cn', mine ? '/mine' : '/new');
      if (manual || id == null) return await open(page.toString());
      final ticket = await issue(id, logs);
      if (ticket == null ||
          ticket.length != 46 ||
          !RegExp(r'^fb_[a-zA-Z0-9_-]{43}$').hasMatch(ticket)) {
        return false;
      }
      return await open(page.replace(fragment: 'ticket=$ticket').toString());
    } catch (_) {
      return false;
    }
  }
}
