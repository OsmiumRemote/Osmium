import 'package:flutter/material.dart';

/// Osmium brand tokens for the Linux host window — the same values as
/// `mac/lib/ui/theme/osmium_mac_theme.dart`, re-hosted on Material 3 so the
/// window speaks the same design language as every other Osmium surface.
class OsmiumLinuxTheme {
  OsmiumLinuxTheme._();

  static const brandLight = Color(0xFF0067C0);
  static const brandDark = Color(0xFF60CDFF);
  static const success = Color(0xFF2EA043);
  static const warning = Color(0xFFD29922);
  static const danger = Color(0xFFC42B1C);

  /// Page content padding, matching the Windows/mac content frame.
  static const pagePadding = EdgeInsets.fromLTRB(24, 16, 24, 20);
  static const double pageMaxWidth = 960;
  static const double cardRadius = 10;
  static const double rowMinHeight = 52;

  /// Live numbers (device IDs, codes) must not jitter in width.
  static const tabular = [FontFeature.tabularFigures()];

  static bool isDark(BuildContext context) =>
      Theme.of(context).brightness == Brightness.dark;

  static Color brand(BuildContext context) =>
      isDark(context) ? brandDark : brandLight;

  static Color cardFill(BuildContext context) =>
      isDark(context) ? const Color(0x0DFFFFFF) : const Color(0xB3FFFFFF);

  static Color cardStroke(BuildContext context) =>
      isDark(context) ? const Color(0x1AFFFFFF) : const Color(0x14000000);

  static Color divider(BuildContext context) =>
      isDark(context) ? const Color(0x14FFFFFF) : const Color(0x0F000000);

  static Color secondaryText(BuildContext context) => isDark(context)
      ? const Color(0xB3FFFFFF)
      : const Color(0x99000000);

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
      scaffoldBackgroundColor: isDarkMode
          ? const Color(0xFF1E1E1E)
          : const Color(0xFFF5F5F5),
      dividerColor: isDarkMode
          ? const Color(0x14FFFFFF)
          : const Color(0x0F000000),
      typography: Typography.material2021(platform: TargetPlatform.linux),
    );
  }
}
