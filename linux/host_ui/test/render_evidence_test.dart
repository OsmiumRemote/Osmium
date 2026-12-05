import 'dart:io';
import 'dart:ui' show ImageByteFormat;

import 'package:flutter/material.dart' show RepaintBoundary;
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart' show FontLoader;
import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_linux_host/app.dart';
import 'package:osmium_linux_host/services/host/daemon_guard.dart';
import 'package:osmium_linux_host/services/storage/linux_host_store.dart';
import 'package:osmium_linux_host/state/host_controller.dart';

/// Daemon guard that always reports the daemon online — renders the
/// UI/daemon mutual-exclusion banner state.
class _FakeDaemonGuard extends DaemonGuard {
  @override
  Future<bool> isDaemonActive() async => true;
}

/// The test harness font renders every glyph as a filled box; load the system
/// CJK font under 'Roboto' (Material's default family) so the evidence PNGs
/// are readable. Missing font files degrade to the box font silently.
Future<void> _loadRealFont() async {
  for (final path in const [
    '/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc',
    '/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc',
  ]) {
    final file = File(path);
    if (!file.existsSync()) continue;
    final loader = FontLoader('Roboto')
      ..addFont(Future.value(file.readAsBytesSync().buffer.asByteData()));
    await loader.load();
  }
}

/// Renders the two Stage 1 pages to PNGs under docs/ so the UI evidence is
/// reproducible even where window capture is unavailable (Wayland session
/// without a working X11 input/capture path). Image encoding runs through
/// [WidgetTester.runAsync] — `toImage` needs the real event loop.
Future<void> _capture(WidgetTester tester, String name) async {
  final boundary = tester.renderObject<RenderRepaintBoundary>(
    find.byType(RepaintBoundary).first,
  );
  await tester.runAsync(() async {
    final image = await boundary.toImage(pixelRatio: 1.5);
    final bytes = await image.toByteData(format: ImageByteFormat.png);
    File('docs/$name.png').writeAsBytesSync(bytes!.buffer.asUint8List());
    image.dispose();
  });
}

void main() {
  testWidgets('render host page and settings page evidence', (tester) async {
    await _loadRealFont();
    final tmp = Directory.systemTemp.createTempSync('osmium_host_ui_evidence');
    addTearDown(() => tmp.deleteSync(recursive: true));
    Directory('docs').createSync(recursive: true);

    tester.view.physicalSize = const Size(1040, 720);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);

    final controller = HostController(
      store: LinuxHostStore(configDir: tmp.path),
      autoStart: false,
    );
    await controller.initialize();
    await tester.pumpWidget(
      RepaintBoundary(child: OsmiumLinuxApp(controller: controller)),
    );
    await tester.pump(const Duration(milliseconds: 400));

    // Host page: device code + access code + status light.
    await _capture(tester, 'stage1_host_page');

    // Tap navigation to settings (same gesture a real user makes) ...
    await tester.tap(find.text('Settings'));
    await tester.pump(const Duration(milliseconds: 400));
    expect(find.text('Device name'), findsOneWidget);
    expect(find.text('Reset access code'), findsOneWidget);
    expect(find.text('Minimize to tray on startup'), findsOneWidget);
    await _capture(tester, 'stage1_settings_page');

    // Daemon online: mutual-exclusion banner with stop/start buttons.
    final guarded = HostController(
      store: LinuxHostStore(configDir: tmp.path),
      daemonGuard: _FakeDaemonGuard(),
      autoStart: false,
    );
    await guarded.initialize();
    await guarded.refreshDaemonStatus();
    await tester.pumpWidget(
      RepaintBoundary(child: OsmiumLinuxApp(controller: guarded)),
    );
    // Same-type pumpWidget updates in place: the shell kept the Settings
    // selection from the previous app — navigate back to This Device.
    await tester.tap(find.text('This Device'));
    await tester.pump(const Duration(milliseconds: 400));
    expect(find.text('osmium-linux-daemon is running'), findsOneWidget);
    expect(find.text('Stop service'), findsOneWidget);
    await _capture(tester, 'stage2_daemon_banner');
  });
}
