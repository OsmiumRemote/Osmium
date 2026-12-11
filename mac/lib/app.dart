import 'package:flutter/material.dart' show Material, MaterialType, ThemeMode;
import 'package:flutter/widgets.dart';
import 'package:flutter_localizations/flutter_localizations.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:macos_glass/macos_glass.dart';
import 'package:macos_ui/macos_ui.dart';

import 'core/models/osmium_settings.dart';
import 'state/app_controller.dart';
import 'ui/shell/mac_shell.dart';
import 'ui/theme/osmium_mac_theme.dart';

class OsmiumMacApp extends ConsumerWidget {
  const OsmiumMacApp({
    super.key,
    this.disableWallpaperTinting = false,
    this.sessionPage,
    this.sessionTheme,
  });

  final bool disableWallpaperTinting;
  final Widget? sessionPage;
  final ThemePreference? sessionTheme;

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final pref =
        sessionTheme ??
        ref.watch<ThemePreference>(
          appControllerProvider.select((c) => c.settings.themePreference),
        );
    return MacosApp(
      title: 'Osmium',
      debugShowCheckedModeBanner: false,
      theme: OsmiumMacTheme.light(),
      darkTheme: OsmiumMacTheme.dark(),
      themeMode: switch (pref) {
        ThemePreference.light => ThemeMode.light,
        ThemePreference.dark => ThemeMode.dark,
        ThemePreference.system => ThemeMode.system,
      },
      locale: const Locale('zh', 'CN'),
      supportedLocales: const [Locale('zh', 'CN'), Locale('en', 'US')],
      localizationsDelegates: const [
        GlobalMaterialLocalizations.delegate,
        GlobalCupertinoLocalizations.delegate,
        GlobalWidgetsLocalizations.delegate,
      ],
      // Material ancestor so the few material primitives (selection areas,
      // tooltips) render without a Scaffold.
      builder: (context, child) => GlassTheme(
        data: switch (pref) {
          ThemePreference.dark => GlassThemeData.dark(),
          ThemePreference.light => GlassThemeData.light(),
          ThemePreference.system =>
            MediaQuery.platformBrightnessOf(context) == Brightness.dark
                ? GlassThemeData.dark()
                : GlassThemeData.light(),
        },
        child: ColoredBox(
          // Linux has no macOS vibrancy layer behind the window: without an
          // explicit backdrop the transparent Material below shows black.
          color: switch (pref) {
            ThemePreference.dark => OsmiumMacTheme.windowBackdropDark,
            ThemePreference.light => OsmiumMacTheme.windowBackdropLight,
            ThemePreference.system =>
              MediaQuery.platformBrightnessOf(context) == Brightness.dark
                  ? OsmiumMacTheme.windowBackdropDark
                  : OsmiumMacTheme.windowBackdropLight,
          },
          child: Material(
            type: MaterialType.transparency,
            // Without this, Material applies the fallback light theme's text color.
            textStyle: MacosTheme.of(context).typography.body,
            child: child ?? const SizedBox.shrink(),
          ),
        ),
      ),
      home:
          sessionPage ??
          MacShell(disableWallpaperTinting: disableWallpaperTinting),
    );
  }
}
