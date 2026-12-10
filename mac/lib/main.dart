import 'dart:async';
import 'dart:io';

import 'package:flutter/widgets.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:macos_ui/macos_ui.dart';

import 'app.dart';
import 'core/models/osmium_settings.dart';
import 'ui/session/remote_session_page.dart';
import 'services/storage/crash_log.dart';
import 'services/storage/secure_storage_service.dart';
import 'state/app_controller.dart';
import 'ui/session/session_windows.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  if (Platform.isMacOS) {
    await const MacosWindowUtilsConfig(
      toolbarStyle: NSWindowToolbarStyle.unified,
    ).apply();
  }
  await CrashLog.initialize();
  // Read the saved sign-in before the first frame, so a returning user opens
  // signed in while the token and device list refresh behind it.
  final session = await SecureStorageService().loadAccountSession().timeout(
    const Duration(seconds: 2),
    onTimeout: () => null,
  );
  runApp(
    ProviderScope(
      overrides: [savedAccountSessionProvider.overrideWithValue(session)],
      child: OsmiumMacApp(disableWallpaperTinting: Platform.isLinux),
    ),
  );
}

@pragma('vm:entry-point')
void sessionWindowMain(List<String> args) {
  WidgetsFlutterBinding.ensureInitialized();
  runApp(
    ProviderScope(
      child: FutureBuilder(
        future: startSessionWindow(args),
        builder: (context, snapshot) {
          final session = snapshot.data;
          final waiting = snapshot.connectionState != ConnectionState.done;
          return OsmiumMacApp(
            key: ValueKey(waiting),
            sessionTheme: session?.$2 ?? ThemePreference.system,
            sessionPage:
                session?.$1 ??
                ColoredBox(
                  color: const Color(0xFF000000),
                  child: SessionConnectionPanel(
                    message: waiting ? '正在准备远程连接…' : '远控窗口未能取得连接资料，请关闭后重新连接。',
                    failed: !waiting,
                    onClose: closeSessionWindow,
                  ),
                ),
          );
        },
      ),
    ),
  );
}
