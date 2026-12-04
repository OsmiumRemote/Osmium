import 'package:flutter/material.dart';
import 'package:flutter_localizations/flutter_localizations.dart';

import 'state/host_controller.dart';
import 'ui/shell/linux_shell.dart';
import 'ui/theme/osmium_linux_theme.dart';

/// Osmium Linux host window. Visual language mirrors the mac shell (same
/// brand tokens, same page composition) on Material 3.
class OsmiumLinuxApp extends StatelessWidget {
  const OsmiumLinuxApp({super.key, required this.controller});

  final HostController controller;

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Osmium',
      debugShowCheckedModeBanner: false,
      theme: OsmiumLinuxTheme.light(),
      darkTheme: OsmiumLinuxTheme.dark(),
      themeMode: ThemeMode.system,
      locale: const Locale('zh', 'CN'),
      supportedLocales: const [Locale('zh', 'CN'), Locale('en', 'US')],
      localizationsDelegates: const [
        GlobalMaterialLocalizations.delegate,
        GlobalCupertinoLocalizations.delegate,
        GlobalWidgetsLocalizations.delegate,
      ],
      home: LinuxShell(controller: controller),
    );
  }
}
