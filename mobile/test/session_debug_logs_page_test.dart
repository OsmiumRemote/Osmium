import 'dart:convert';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart' show MiuixTextButton;
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/services/engine/platform_bridge.dart';
import 'package:osmium_mobile/services/storage/session_debug_log.dart';
import 'package:osmium_mobile/state/app_background.dart';
import 'package:osmium_mobile/ui/me/session_debug_logs_page.dart';

class _Bridge extends PlatformBridge {
  final shared = <String>[];

  @override
  Future<bool> shareSessionDebugLog(String name) async {
    shared.add(name);
    return true;
  }
}

// Directory listing and snapshot writes use the real file system. Allow its
// events to arrive, then pump the widget test's virtual clock for each update.
Future<void> _waitForIo(WidgetTester tester, bool Function() ready) async {
  for (var i = 0; i < 250 && !ready(); i++) {
    await tester.runAsync(
      () => Future<void>.delayed(const Duration(milliseconds: 10)),
    );
    await tester.pump(const Duration(milliseconds: 16));
  }
  expect(ready(), isTrue);
  await tester.pumpAndSettle();
}

void main() {
  late Directory directory;
  late List<File> originals;
  late _Bridge bridge;

  setUp(() {
    directory = Directory.systemTemp.createTempSync('osmium-logs-widget-');
    SessionDebugLog.directoryOverride = directory;
    bridge = _Bridge();
    originals = [
      for (var i = 0; i < 2; i++)
        File('${directory.path}/osmium-session-${1700000000000000 + i}.log')
          ..writeAsStringSync('{"event":"session_started","sample":$i}\n'),
    ];
  });

  tearDown(() {
    SessionDebugLog.directoryOverride = null;
    directory.deleteSync(recursive: true);
  });

  Future<void> openPage(WidgetTester tester) async {
    tester.view.devicePixelRatio = 1;
    tester.view.physicalSize = const Size(320, 640);
    addTearDown(tester.view.resetDevicePixelRatio);
    addTearDown(tester.view.resetPhysicalSize);
    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          appBackgroundProvider.overrideWith((ref) => AppBackground()),
        ],
        child: MaterialApp(
          locale: const Locale('zh'),
          supportedLocales: AppLocalizations.supportedLocales,
          localizationsDelegates: AppLocalizations.localizationsDelegates,
          home: SessionDebugLogsPage(platformBridge: bridge),
        ),
      ),
    );
    await _waitForIo(tester, () => find.text('选择').evaluate().isNotEmpty);
    expect(tester.takeException(), isNull);
  }

  testWidgets(
    'select, merge, cancel and confirm deletion of legacy logs on a small screen',
    (tester) async {
      await openPage(tester);
      for (final action in ['选择', '全选', '取消全选', '全选', '合并分享']) {
        await tester.tap(find.text(action));
        await tester.pump();
      }
      await _waitForIo(tester, () => bridge.shared.isNotEmpty);
      final file = File('${directory.path}/${bridge.shared.single}');
      final samples = file
          .readAsLinesSync()
          .where((line) => line.isNotEmpty)
          .map((line) => jsonDecode(line)['sample'])
          .whereType<int>();
      expect(samples, [0, 1]);
      expect(originals.every((file) => file.existsSync()), isTrue);

      await tester.binding.handlePopRoute();
      await tester.pumpAndSettle();
      expect(find.text('选择'), findsOneWidget);
      await tester.longPress(
        find.byKey(ValueKey(originals.first.uri.pathSegments.last)),
      );
      await tester.pumpAndSettle();
      expect(find.text('已选 1 份'), findsOneWidget);
      await tester.tap(find.text('全选'));
      await tester.pumpAndSettle();
      expect(find.text('已选 2 份'), findsOneWidget);
      for (final action in ['取消', '删除']) {
        await tester.tap(find.text('删除'));
        await tester.pumpAndSettle();
        expect(find.textContaining('所选的 2 份日志'), findsOneWidget);
        await tester.tap(find.widgetWithText(MiuixTextButton, action));
        if (action == '取消') {
          await tester.pumpAndSettle();
          expect(originals.every((file) => file.existsSync()), isTrue);
          expect(find.text('已选 2 份'), findsOneWidget);
        }
      }
      await _waitForIo(
        tester,
        () => find.text('暂无远程调试日志').evaluate().isNotEmpty,
      );
      expect(originals.any((file) => file.existsSync()), isFalse);
      final today = File('${directory.path}/osmium-daily-1700000000000050.log');
      today.writeAsStringSync('{"event":"session_started"}\n' * 2);
      await tester.dragFrom(const Offset(150, 130), const Offset(0, 400));
      await tester.pump(const Duration(milliseconds: 200));
      await _waitForIo(
        tester,
        () => find.textContaining('2 次连接尝试').evaluate().isNotEmpty,
      );
      expect(tester.takeException(), isNull);
    },
  );
}
