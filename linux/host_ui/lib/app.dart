import 'package:flutter/material.dart';
import 'package:flutter_localizations/flutter_localizations.dart';

import 'core/i18n/osmium_strings.dart';
import 'state/host_controller.dart';
import 'ui/shell/linux_shell.dart';
import 'ui/theme/osmium_linux_theme.dart';

/// Osmium Linux host window. Visual language mirrors the mac shell (same
/// brand tokens, same page composition) on Material 3.
class OsmiumLinuxApp extends StatelessWidget {
  const OsmiumLinuxApp({super.key, required this.controller});

  final HostController controller;

  ThemeMode get _themeMode {
    switch (controller.settings.theme) {
      case 'light':
        return ThemeMode.light;
      case 'dark':
        return ThemeMode.dark;
      default:
        return ThemeMode.system;
    }
  }

  String get _language => controller.settings.language;

  Locale get _locale => _language == 'en' ? const Locale('en', 'US') : const Locale('zh', 'CN');

  @override
  Widget build(BuildContext context) {
    return ListenableBuilder(
      listenable: controller,
      builder: (context, _) => OsmiumI18n(
        strings: OsmiumStrings.forLanguage(_language),
        child: MaterialApp(
      title: 'Osmium',
      debugShowCheckedModeBanner: false,
      theme: OsmiumLinuxTheme.light(),
      darkTheme: OsmiumLinuxTheme.dark(),
      themeMode: _themeMode,
      locale: _locale,
      supportedLocales: const [Locale('zh', 'CN'), Locale('en', 'US')],
      localizationsDelegates: const [
        GlobalMaterialLocalizations.delegate,
        GlobalCupertinoLocalizations.delegate,
        GlobalWidgetsLocalizations.delegate,
      ],
      home: LinuxShell(controller: controller),
      ),
      ),
    );
  }
}
