import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_linux_host/app.dart';
import 'package:osmium_linux_host/state/host_controller.dart';
import 'package:osmium_linux_host/ui/theme/osmium_linux_theme.dart';

/// Renders the shell to PNG goldens so the Windows-parity layout can be
/// reviewed as an image (the golden doubles as visual evidence).
///
/// Uses the system CJK fallback font so Chinese labels render as glyphs instead
/// of Ahem boxes.
Future<void> _register(String family, List<String> paths) async {
  final loader = FontLoader(family);
  var any = false;
  for (final path in paths) {
    final file = File(path);
    if (!file.existsSync()) continue;
    loader.addFont(Future.value(ByteData.sublistView(await file.readAsBytes())));
    any = true;
  }
  if (any) await loader.load();
}

Future<void> _loadFonts() async {
  // Latin/digits: DejaVu Sans (present on any Ubuntu desktop).
  await _register('Roboto', [
    '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',
    '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',
  ]);
  // Material icons so the goldens show the real glyphs, not Ahem boxes.
  await _register('MaterialIcons', [
    '/home/luis/build/flutter-sdk/bin/cache/artifacts/material_fonts/MaterialIcons-Regular.otf',
  ]);
  // CJK: Droid Sans Fallback covers the Chinese labels.
  await _register('CJK', [
    '/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf',
  ]);
  OsmiumLinuxTheme.testFontFamily = 'Roboto';
  OsmiumLinuxTheme.testFontFallback = const ['CJK'];
}

// Golden rendering is opt-in: the settings page prints a random temporary
// access code, so pixel goldens are visual artefacts rather than a CI gate.
// Generate with: flutter test --dart-define=GOLDENS=true --update-goldens
const bool _goldens = bool.fromEnvironment('GOLDENS');

void main() {
  setUpAll(_loadFonts);

  testWidgets('golden: settings page (Windows parity)', skip: !_goldens, (tester) async {
    await tester.binding.setSurfaceSize(const Size(1180, 900));
    final controller = HostController();
    await tester.pumpWidget(OsmiumLinuxApp(controller: controller));
    await tester.pumpAndSettle(const Duration(milliseconds: 800));
    await tester.tap(find.text('设置').last);
    await tester.pumpAndSettle(const Duration(milliseconds: 400));
    await expectLater(
      find.byType(OsmiumLinuxApp),
      matchesGoldenFile('goldens/settings_page.png'),
    );
  });

  testWidgets('golden: this device page', skip: !_goldens, (tester) async {
    await tester.binding.setSurfaceSize(const Size(1180, 900));
    final controller = HostController();
    await tester.pumpWidget(OsmiumLinuxApp(controller: controller));
    await tester.pumpAndSettle(const Duration(milliseconds: 800));
    await expectLater(
      find.byType(OsmiumLinuxApp),
      matchesGoldenFile('goldens/device_page.png'),
    );
  });
}