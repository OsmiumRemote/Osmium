import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_mobile/services/storage/session_debug_log.dart';

void main() {
  late Directory directory;
  final day = DateTime(2026, 12, 25, 10);
  File file(String name) => File('${directory.path}/$name');
  List<Map<String, dynamic>> records(String name) =>
      file(name)
          .readAsLinesSync()
          .map((line) => jsonDecode(line) as Map<String, dynamic>)
          .toList();
  SessionDebugLog start(DateTime time) =>
      SessionDebugLog.at(time)..record('session_started', {'schema': 2});

  setUp(() {
    directory = Directory.systemTemp.createTempSync('osmium-daily-logs-');
    SessionDebugLog.directoryOverride = directory;
  });
  tearDown(() {
    SessionDebugLog.directoryOverride = null;
    directory.deleteSync(recursive: true);
  });

  test(
    'retries and later connects append with distinct per-attempt timings',
    () async {
      final ids = <int>[];
      for (var i = 0; i < 4; i++) {
        final log = start(day.add(Duration(seconds: i)));
        ids.add(log.attemptId);
        log.record(i.isEven ? 'network_retry' : 'first_frame_rendered');
        log.record('session_closed');
        await log.close();
        log.record('ignored');
      }
      final saved = (await SessionDebugLog.listSaved()).single;
      expect(saved.attemptCount, 4);
      expect(saved.isActive, isFalse);
      expect(saved.startedAt, day);
      expect(saved.sizeBytes, file(saved.name).lengthSync());
      final rows = records(saved.name);
      expect(rows, hasLength(12));
      expect(rows.map((row) => row['attemptId']).toSet(), ids.toSet());
      expect(ids.toSet(), hasLength(4));
      for (final id in ids) {
        final attempt = rows.where((row) => row['attemptId'] == id);
        expect(attempt.first['event'], 'session_started');
        expect(attempt.last['event'], 'session_closed');
        expect(
          attempt.last['elapsedMs'],
          greaterThanOrEqualTo(attempt.first['elapsedMs'] as int),
        );
      }
    },
  );

  test(
    'a new day starts a new log and a prior day on disk can be resumed',
    () async {
      final existing = file('osmium-daily-${day.microsecondsSinceEpoch}.log');
      existing.writeAsStringSync('{"event":"session_started"}');
      await start(day.add(const Duration(hours: 1))).close();
      await start(day.add(const Duration(days: 1))).close();
      final saved = await SessionDebugLog.listSaved();
      expect(saved.map((log) => log.attemptCount), [1, 2]);
      expect(saved.first.startedAt.day, 26);
      expect(records(saved.last.name), hasLength(2));
    },
  );

  test(
    'a large log rolls over on the next attempt without losing the old file',
    () async {
      final original = file('osmium-daily-${day.microsecondsSinceEpoch}.log');
      final output = original.openSync(mode: FileMode.write);
      output.truncateSync(8 * 1024 * 1024);
      output.closeSync();
      await start(day.add(const Duration(minutes: 1))).close();
      expect(original.lengthSync(), 8 * 1024 * 1024);
      expect(directory.listSync().whereType<File>(), hasLength(2));
    },
  );

  test('overlapping writers protect the file until the last close, and snapshots freeze', () async {
    final first = start(day);
    final second = start(day.add(const Duration(seconds: 1)));
    await first.close();
    second.record('direct_attempt');
    final current = (await SessionDebugLog.listSaved()).single;
    expect(current.isActive, isTrue);
    expect(current.attemptCount, 2);
    expect(await SessionDebugLog.deleteSaved(current.name), isFalse);
    final copy = await SessionDebugLog.prepareShare([current.name]);
    expect(copy, startsWith('osmium-export-'));
    expect(records(copy!).last['event'], 'direct_attempt');
    second.record('first_frame_rendered');
    await second.close();
    expect(records(current.name), hasLength(4));
    expect(records(copy), hasLength(3));
    final saved = (await SessionDebugLog.listSaved()).single;
    expect(saved.isActive, isFalse);
    expect(await SessionDebugLog.deleteSaved(saved.name), isTrue);
    expect(file(copy).existsSync(), isFalse);
  });

  test('legacy and daily logs merge oldest first, without duplicate rows or extra list entries', () async {
    final old = 'osmium-session-${day.microsecondsSinceEpoch}.log';
    file(old).writeAsStringSync('{"event":"old"}');
    await start(day.add(const Duration(seconds: 2))).close();
    final logs = await SessionDebugLog.listSaved();
    expect(logs, hasLength(2));
    final copy = await SessionDebugLog.prepareShare([
      logs.first.name,
      old,
      old,
    ]);
    expect(records(copy!).map((row) => row['event']), [
      'old',
      'session_started',
    ]);
    expect((await SessionDebugLog.listSaved()).length, 2);
    expect(file(old).readAsStringSync(), '{"event":"old"}');
    file(copy)
        .setLastModifiedSync(DateTime.now().subtract(const Duration(days: 2)));
    expect((await SessionDebugLog.listSaved()).length, 2);
    expect(file(copy).existsSync(), isFalse);
  });

  test(
    'partial deletion rejects unknown paths, directories and the active log',
    () async {
      final live = start(day);
      final active = (await SessionDebugLog.listSaved()).single.name;
      final legacy = 'osmium-session-123.log';
      file(legacy).writeAsStringSync('{}');
      final blocked = 'osmium-session-234.log';
      Directory(file(blocked).path).createSync();
      file('keep.txt').writeAsStringSync('keep');
      final rejected = {active, blocked, 'keep.txt', '../$legacy', '$legacy\n'};
      expect(
        await SessionDebugLog.deleteMany([...rejected, legacy, legacy]),
        rejected,
      );
      expect(file(legacy).existsSync(), isFalse);
      expect(file('keep.txt').existsSync(), isTrue);
      expect(await SessionDebugLog.prepareShare([]), isNull);
      expect(
        await SessionDebugLog.prepareShare([active, '../$legacy']),
        isNull,
      );
      expect(await SessionDebugLog.prepareShare([active, legacy]), isNull);
      expect(
        directory.listSync().where((f) => f.path.contains('osmium-export-')),
        isEmpty,
      );
      await live.close();
      expect(await SessionDebugLog.deleteMany([active, legacy]), isEmpty);
    },
  );
}
