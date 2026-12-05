import 'package:flutter/material.dart';

/// Osmium brand tokens for the Linux host window — the same values as
/// `mac/lib/ui/theme/osmium_mac_theme.dart`, re-hosted on Material 3 so the
/// window speaks the same design language as every other Osmium surface.
class OsmiumLinuxTheme {
  OsmiumLinuxTheme._();

  static const brandLight = Color(0xFF0078D4);
  static const brandDark = Color(0xFF4CC2FF);
  static const success = Color(0xFF2EA043);
  static const warning = Color(0xFFD29922);
  static const danger = Color(0xFFC42B1C);

  /// Page content padding, matching the Windows/mac content frame.
  static const pagePadding = EdgeInsets.fromLTRB(24, 16, 24, 20);
  static const double pageMaxWidth = 960;
  static const double cardRadius = 8;
  static const double rowMinHeight = 48;

  /// Live numbers (device IDs, codes) must not jitter in width.
  static const tabular = [FontFeature.tabularFigures()];

  /// Test-only font hook: golden tests register a real Latin + CJK family and
  /// point the theme at it (production leaves this null and uses the system
  /// font stack).
  static String? testFontFamily;
  static List<String>? testFontFallback;

  static bool isDark(BuildContext context) =>
      Theme.of(context).brightness == Brightness.dark;

  static Color brand(BuildContext context) =>
      isDark(context) ? brandDark : brandLight;

  /// Windows WinUI layer fills: solid card surfaces over the window backdrop.
  static Color cardFill(BuildContext context) =>
      isDark(context) ? const Color(0xFF2B2B2B) : const Color(0xFFFFFFFF);

  static Color cardStroke(BuildContext context) =>
      isDark(context) ? const Color(0xFF3A3A3A) : const Color(0xFFE5E5E5);

  static Color divider(BuildContext context) =>
      isDark(context) ? const Color(0xFF3A3A3A) : const Color(0xFFEBEBEB);

  /// Window backdrop behind the cards (WinUI `ApplicationPageBackgroundThemeBrush`).
  static Color pageBackground(BuildContext context) =>
      isDark(context) ? const Color(0xFF202020) : const Color(0xFFF3F3F3);

  /// WinUI `TextFillColorSecondaryBrush`.
  static Color secondaryText(BuildContext context) =>
      isDark(context) ? const Color(0xFFB0B0B0) : const Color(0xFF5D5D5D);

  /// WinUI `TextFillColorPrimaryBrush`.
  static Color primaryText(BuildContext context) =>
      isDark(context) ? const Color(0xFFFFFFFF) : const Color(0xFF1B1B1B);

  static ThemeData light() => _base(Brightness.light);
  static ThemeData dark() => _base(Brightness.dark);

  static ThemeData _base(Brightness brightness) {
    final isDarkMode = brightness == Brightness.dark;
    final scheme = ColorScheme.fromSeed(
      seedColor: brandLight,
      brightness: brightness,
    ).copyWith(primary: isDarkMode ? brandDark : brandLight);
    return ThemeData(
      useMaterial3: true,
      colorScheme: scheme,
      fontFamily: testFontFamily,
      fontFamilyFallback: testFontFallback,
      scaffoldBackgroundColor: isDarkMode
          ? const Color(0xFF202020)
          : const Color(0xFFF3F3F3),
      dividerColor: isDarkMode
          ? const Color(0x14FFFFFF)
          : const Color(0x0F000000),
      typography: Typography.material2021(platform: TargetPlatform.linux),
    );
  }
}
