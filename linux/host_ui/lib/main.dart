import 'package:flutter/material.dart';

import 'app.dart';
import 'services/storage/host_log.dart';
import 'state/host_controller.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  final controller = HostController();
  // Identity + signaling registration happen before the first frame so the
  // window opens already knowing its device code (matches the daemon boot
  // order: load identity, register, then serve).
  await controller.initialize();
  if (controller.settings.startMinimizedToTray) {
    // TODO(Stage 2): hide the window and expose the tray icon instead.
    HostLog.info('start-minimized-to-tray is on: tray icon is a Stage 2 TODO');
  }
  runApp(OsmiumLinuxApp(controller: controller));
}
