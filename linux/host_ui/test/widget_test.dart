import 'dart:io';
import 'dart:ui' show Size;

import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_linux_host/app.dart';
import 'package:osmium_linux_host/services/storage/linux_host_store.dart';
import 'package:osmium_linux_host/state/host_controller.dart';

void main() {
  testWidgets('host shell shows device code, access code and status light', (
    tester,
  ) async {
    final tmp = Directory.systemTemp.createTempSync('osmium_host_ui_test');
    addTearDown(() => tmp.deleteSync(recursive: true));

    // Emulate the real host window (gtk default size in runner/my_application.cc).
    tester.view.physicalSize = const Size(1040, 720);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);

    // autoStart:false keeps the test hermetic — no signaling socket is open.
    final controller = HostController(
      store: LinuxHostStore(configDir: tmp.path),
      autoStart: false,
    );
    await controller.initialize();
    await tester.pumpWidget(OsmiumLinuxApp(controller: controller));
    await tester.pumpAndSettle();

    // Device code (9 digits, formatted) is on screen.
    expect(find.text(controller.formattedDeviceId), findsOneWidget);
    // Temporary access code is masked until revealed.
    expect(find.text('••••••'), findsOneWidget);
    // Status light reflects the (offline, hermetic) state.
    expect(find.text('Signaling disconnected (auto-reconnecting)'), findsOneWidget);
    // Settings page renders the minimal set.
    await tester.tap(find.text('Settings'));
    await tester.pumpAndSettle();
    expect(find.text('Device name'), findsOneWidget);
    expect(find.text('Reset access code'), findsOneWidget);
    expect(find.text('Minimize to tray on startup'), findsOneWidget);
  });
}
