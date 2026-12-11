import 'dart:ui';

import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';

class OsmiumColors {
  OsmiumColors._();

  static const Color brandLight = Color(0xFF3FDEB8);
  static const Color brandDark = brandLight;
  static const Color onBrand = Color(0xFF092C23);
  static const Color brandTextLight = Color(0xFF116A56);
  static const Color brandSoftDisabledLight = Color(0xFFBEE8DC);
  static const Color brandSoftDisabledDark = Color(0xFF24453C);

  /// Accent for text, strokes and fills on the always-dark session HUD.
  static const Color accentOnGlass = brandDark;

  // Page & card surfaces
  static const Color pageBgLight = Color(0xFFF4F6FA);
  static const Color pageBgDark = Color(0xFF101218);
  static const Color cardBgLight = Color(0xFFFFFFFF);
  static const Color cardBgDark = Color(0xFF1B1E26);
  static const Color cardSubtleBgLight = Color(0xFFEAEEF4);
  static const Color cardSubtleBgDark = Color(0xFF232732);
  static const Color inputFillLight = Color(0xFFF3F4F8);
  static const Color inputFillDark = Color(0xFF242834);
  static const Color pillBgLight = Color(0xFFE9EDF4);
  static const Color pillBgDark = Color(0xFF252A36);
  static const Color dividerLight = Color(0xFFF0F2F6);
  static const Color dividerDark = Color(0xFF272B36);
  static const Color navBarBgLight = Color(0xFFFFFFFF);
  static const Color navBarBgDark = Color(0xFF161920);
  static const Color navBarBorderLight = Color(0xFFECEFF4);
  static const Color navBarBorderDark = Color(0xFF252933);

  // Typography
  static const Color textPrimaryLight = Color(0xFF1A1D26);
  static const Color textPrimaryDark = Color(0xFFF2F4F8);
  static const Color textSecondaryLight = Color(0xFF6E7480);
  static const Color textSecondaryDark = Color(0xFF9AA1B0);
  static const Color textMutedLight = Color(0xFF9EA4B2);
  static const Color textMutedDark = Color(0xFF6E7482);
  static const Color chevronLight = Color(0xFFB4B9C5);
  static const Color chevronDark = Color(0xFF5D6372);

  // Champagne-gold banner on Me tab
  static const Color goldBannerStart = Color(0xFFFDE9B4);
  static const Color goldBannerEnd = Color(0xFFF5D384);
  static const Color goldBannerBorder = Color(0xFFEAC873);
  static const Color goldBannerTitle = Color(0xFF3A2A10);
  static const Color goldBannerSub = Color(0xFF6E5326);
  static const Color goldBannerCtaBg = Color(0xFF2C2F36);
  static const Color goldBannerCtaFg = Color(0xFFF7D58B);

  // Status badges
  static const Color onlineDot = Color(0xFF22C55E);
  static const Color busyDot = Color(0xFFF59E0B);
  static const Color offlineDot = Color(0xFF9EA4B2);

  static const Color onlineBgLight = Color(0xFFE6F6EC);
  static const Color onlineFgLight = Color(0xFF13934A);
  static const Color onlineBgDark = Color(0xFF16301F);
  static const Color onlineFgDark = Color(0xFF4CD07D);

  static const Color directBgLight = Color(0xFFEAF2FF);
  static const Color directFgLight = Color(0xFF2E7CF6);
  static const Color directBgDark = Color(0xFF1E2C44);
  static const Color directFgDark = Color(0xFF5DAAFF);

  static const Color warnBgLight = Color(0xFFFFF3E0);
  static const Color warnFgLight = Color(0xFFD26B00);
  static const Color warnBgDark = Color(0xFF382813);
  static const Color warnFgDark = Color(0xFFFFB347);

  static const Color dangerBgLight = Color(0xFFFDEEEC);
  static const Color dangerFgLight = Color(0xFFD94436);
  static const Color dangerBgDark = Color(0xFF3A1714);
  static const Color dangerFgDark = Color(0xFFFF6E61);

  static const Color cardBorderLight = Color(0x0A000000);
  static const Color cardBorderDark = Color(0x1AFFFFFF);
  static const Color cardShadowLight = Color(0x09000000);
  static const Color cardShadowDark = Color(0x28000000);

  // Translucent crystalline frosted-glass tokens (kept for compatibility).
  static const Color frostedOverlayLight = Color(0x5CF8FAFF);
  static const Color frostedOverlayBottomLight = Color(0x80F3F7FD);
  static const Color frostedOverlayDark = Color(0x5212161F);
  static const Color frostedOverlayBottomDark = Color(0x7810141D);
  static const Color frostedOverlayOfflineLight = Color(0x66F2F2F3);
  static const Color frostedOverlayOfflineBottomLight = Color(0x8CE8E8EA);
  static const Color frostedOverlayOfflineDark = Color(0x5E18181A);
  static const Color frostedOverlayOfflineBottomDark = Color(0x82131315);
  static const Color frostedDividerLight = Color(0x9EFFFFFF);
  static const Color frostedDividerDark = Color(0x2EFFFFFF);

  /// Luminance grayscale filter for desaturating offline device artwork and
  /// cached wallpapers.
  static const ColorFilter grayscaleFilter = ColorFilter.matrix(<double>[
    0.2126, 0.7152, 0.0722, 0, 0, //
    0.2126, 0.7152, 0.0722, 0, 0, //
    0.2126, 0.7152, 0.0722, 0, 0, //
    0, 0, 0, 1, 0,
  ]);

  /// Interpolated Rec.709 saturation filter for smooth color <-> grayscale
  /// transitions (`0.0` = grayscale, `1.0` = full color).
  static ColorFilter saturationFilter(double saturation) {
    final s = saturation.clamp(0.0, 1.0);
    if (s <= 0.001) return grayscaleFilter;
    const lr = 0.2126, lg = 0.7152, lb = 0.0722;
    final i = 1.0 - s;
    return ColorFilter.matrix(<double>[
      lr * i + s, lg * i, lb * i, 0, 0, //
      lr * i, lg * i + s, lb * i, 0, 0, //
      lr * i, lg * i, lb * i + s, 0, 0, //
      0, 0, 0, 1, 0,
    ]);
  }

  static const Color glassSurfaceTopLight = Color(0xF5FFFFFF);
  static const Color glassSurfaceBottomLight = Color(0xF0FFFFFF);
  static const Color glassSurfaceTopDark = Color(0xE81B1E26);
  static const Color glassSurfaceBottomDark = Color(0xE0161920);
  static const Color glassBorderLight = Color(0x14000000);
  static const Color glassBorderDark = Color(0x1FFFFFFF);

  // Session dark HUD tokens matching reference screenshots 5, 6, 7, 8.
  static const Color sessionGlassFill = Color(0xCC181B22);
  static const Color sessionGlassRailFill = Color(0xFF000000);
  static const Color sessionGlassPanelFill = Color(0xE61F222A);
  static const Color sessionCardFill = Color(0xFF474C57);
  static const Color sessionCardInactiveTab = Color(0xFF2B2E36);
  static const Color sessionTileFill = Color(0xFF3E424C);
  static const Color sessionGlassBorder = Color(0x1FFFFFFF);
  static const Color sessionGlassHairline = Color(0x18FFFFFF);

  // Session keyboard & virtual mouse tokens (screenshots 5 & 6)
  static const Color keyboardHeaderBg = Color(0xFF23252D);
  static const Color keyboardBodyBg = Color(0xFF14161B);
  static const Color keyboardKeyBg = Color(0xFF2B2D35);
  static const Color keyboardKeyPressed = Color(0xFF3C404C);
  static const Color virtualMouseFill = Color(0xE8E5EEFA);
  static const Color virtualMousePressed = Color(0xFFD0E1FA);
  static const Color virtualMouseStroke = Color(0xFF7B8392);
  static const Color virtualMouseWheelBg = Color(0xFFF6F9FE);

  static const Color profileCircleLight = brandLight;
  static const Color profileCircleDark = brandDark;

  static Color pageBg(bool isDark) => isDark ? pageBgDark : pageBgLight;
  static Color cardBg(bool isDark) => isDark ? cardBgDark : cardBgLight;
  static Color cardSubtleBg(bool isDark) =>
      isDark ? cardSubtleBgDark : cardSubtleBgLight;
  static Color inputFill(bool isDark) =>
      isDark ? inputFillDark : inputFillLight;
  static Color pillBg(bool isDark) => isDark ? pillBgDark : pillBgLight;
  static Color divider(bool isDark) => isDark ? dividerDark : dividerLight;
  static Color navBarBg(bool isDark) => isDark ? navBarBgDark : navBarBgLight;
  static Color navBarBorder(bool isDark) =>
      isDark ? navBarBorderDark : navBarBorderLight;
  static Color brand(bool isDark) => isDark ? brandDark : brandTextLight;
  static Color brandSoftDisabled(bool isDark) =>
      isDark ? brandSoftDisabledDark : brandSoftDisabledLight;
  static Color textPrimary(bool isDark) =>
      isDark ? textPrimaryDark : textPrimaryLight;
  static Color textSecondary(bool isDark) =>
      isDark ? textSecondaryDark : textSecondaryLight;
  static Color textMuted(bool isDark) =>
      isDark ? textMutedDark : textMutedLight;
  static Color chevron(bool isDark) => isDark ? chevronDark : chevronLight;

  static Color onlineBg(bool isDark) => isDark ? onlineBgDark : onlineBgLight;
  static Color onlineFg(bool isDark) => isDark ? onlineFgDark : onlineFgLight;
  static Color directBg(bool isDark) => isDark ? directBgDark : directBgLight;
  static Color directFg(bool isDark) => isDark ? directFgDark : directFgLight;
  static Color warnBg(bool isDark) => isDark ? warnBgDark : warnBgLight;
  static Color warnFg(bool isDark) => isDark ? warnFgDark : warnFgLight;
  static Color dangerBg(bool isDark) => isDark ? dangerBgDark : dangerBgLight;
  static Color dangerFg(bool isDark) => isDark ? dangerFgDark : dangerFgLight;
  static Color cardBorder(bool isDark) =>
      isDark ? cardBorderDark : cardBorderLight;
  static Color cardShadow(bool isDark) =>
      isDark ? cardShadowDark : cardShadowLight;
  static Color frostedOverlay(bool isDark) =>
      isDark ? frostedOverlayDark : frostedOverlayLight;
  static Color frostedOverlayBottom(bool isDark) =>
      isDark ? frostedOverlayBottomDark : frostedOverlayBottomLight;
  static Color frostedOverlayOffline(bool isDark) =>
      isDark ? frostedOverlayOfflineDark : frostedOverlayOfflineLight;
  static Color frostedOverlayOfflineBottom(bool isDark) => isDark
      ? frostedOverlayOfflineBottomDark
      : frostedOverlayOfflineBottomLight;
  static Color frostedDivider(bool isDark) =>
      isDark ? frostedDividerDark : frostedDividerLight;
  static Color glassSurfaceTop(bool isDark) =>
      isDark ? glassSurfaceTopDark : glassSurfaceTopLight;
  static Color glassSurfaceBottom(bool isDark) =>
      isDark ? glassSurfaceBottomDark : glassSurfaceBottomLight;
  static Color glassBorder(bool isDark) =>
      isDark ? glassBorderDark : glassBorderLight;
  static Color profileCircle(bool isDark) =>
      isDark ? profileCircleDark : profileCircleLight;
}

/// Cached backdrop filter for glass surfaces: Gaussian blur plus a saturation
/// lift so a thin tint stays crisp and translucent instead of washing grey.
class OsmiumGlass {
  OsmiumGlass._();

  static final Map<(double, double), ImageFilter> _cache =
      <(double, double), ImageFilter>{};
  static final Map<double, ImageFilter> _pureBlurCache =
      <double, ImageFilter>{};

  static ImageFilter filter(double sigma, {double saturation = 1.4}) =>
      _cache.putIfAbsent((sigma, saturation), () {
        const lr = 0.2126, lg = 0.7152, lb = 0.0722;
        final s = saturation, i = 1 - s;
        return ImageFilter.compose(
          outer: ColorFilter.matrix(<double>[
            lr * i + s, lg * i, lb * i, 0, 0, //
            lr * i, lg * i + s, lb * i, 0, 0, //
            lr * i, lg * i, lb * i + s, 0, 0, //
            0, 0, 0, 1, 0,
          ]),
          inner: ImageFilter.blur(
            sigmaX: sigma,
            sigmaY: sigma,
            tileMode: TileMode.clamp,
          ),
        );
      });

  /// Pure colorless Gaussian blur without saturation shift or surface tint.
  static ImageFilter pureBlur(double sigma) => _pureBlurCache.putIfAbsent(
    sigma,
    () => ImageFilter.blur(
      sigmaX: sigma,
      sigmaY: sigma,
      tileMode: TileMode.clamp,
    ),
  );
}

class OsmiumTheme {
  OsmiumTheme._();

  static const String fontFamily = 'OsmiumGlobalFont';

  static const List<FontFeature> tabularFeatures = [
    FontFeature.tabularFigures(),
  ];

  static MiuixColors lightColors() => lightColorScheme().copy(
    primary: OsmiumColors.brandLight,
    onPrimary: OsmiumColors.onBrand,
    primaryVariant: const Color(0xFF2AC8A3),
    onPrimaryVariant: OsmiumColors.onBrand,
    primaryContainer: const Color(0xFFD6F7EE),
    onPrimaryContainer: OsmiumColors.brandTextLight,
    disabledPrimary: OsmiumColors.brandSoftDisabledLight,
    disabledPrimaryButton: OsmiumColors.brandSoftDisabledLight,
    disabledPrimarySlider: OsmiumColors.brandSoftDisabledLight,
    background: OsmiumColors.pageBgLight,
    surface: OsmiumColors.pageBgLight,
    surfaceContainer: OsmiumColors.cardBgLight,
    onSurface: OsmiumColors.textPrimaryLight,
    onSurfaceVariantSummary: OsmiumColors.textSecondaryLight,
    dividerLine: OsmiumColors.dividerLight,
  );

  static MiuixColors darkColors() => darkColorScheme().copy(
    primary: OsmiumColors.brandDark,
    onPrimary: OsmiumColors.onBrand,
    primaryVariant: const Color(0xFF2AC8A3),
    onPrimaryVariant: OsmiumColors.onBrand,
    primaryContainer: const Color(0xFF173E33),
    onPrimaryContainer: OsmiumColors.brandDark,
    disabledPrimary: OsmiumColors.brandSoftDisabledDark,
    disabledPrimaryButton: OsmiumColors.brandSoftDisabledDark,
    disabledPrimarySlider: OsmiumColors.brandSoftDisabledDark,
    background: OsmiumColors.pageBgDark,
    surface: OsmiumColors.pageBgDark,
    surfaceContainer: OsmiumColors.cardBgDark,
    onSurface: OsmiumColors.textPrimaryDark,
    onSurfaceVariantSummary: OsmiumColors.textSecondaryDark,
    dividerLine: OsmiumColors.dividerDark,
  );

  static MiuixTextStyles textStyles() => const MiuixTextStyles(
    main: TextStyle(
      fontFamily: fontFamily,
      fontSize: 16,
      fontWeight: FontWeight.w500,
    ),
    paragraph: TextStyle(
      fontFamily: fontFamily,
      fontSize: 15,
      height: 1.35,
      fontWeight: FontWeight.w400,
    ),
    body1: TextStyle(
      fontFamily: fontFamily,
      fontSize: 15,
      fontWeight: FontWeight.w500,
    ),
    body2: TextStyle(
      fontFamily: fontFamily,
      fontSize: 13,
      fontWeight: FontWeight.w400,
    ),
    button: TextStyle(
      fontFamily: fontFamily,
      fontSize: 16,
      fontWeight: FontWeight.w600,
    ),
    footnote1: TextStyle(
      fontFamily: fontFamily,
      fontSize: 12,
      fontWeight: FontWeight.w500,
    ),
    footnote2: TextStyle(
      fontFamily: fontFamily,
      fontSize: 11,
      fontWeight: FontWeight.w500,
    ),
    headline1: TextStyle(
      fontFamily: fontFamily,
      fontSize: 17,
      fontWeight: FontWeight.w600,
    ),
    headline2: TextStyle(
      fontFamily: fontFamily,
      fontSize: 15,
      fontWeight: FontWeight.w600,
    ),
    subtitle: TextStyle(
      fontFamily: fontFamily,
      fontSize: 13,
      fontWeight: FontWeight.w600,
    ),
    title1: TextStyle(
      fontFamily: fontFamily,
      fontSize: 28,
      fontWeight: FontWeight.w700,
      height: 1.2,
    ),
    title2: TextStyle(
      fontFamily: fontFamily,
      fontSize: 24,
      fontWeight: FontWeight.w700,
      height: 1.25,
    ),
    title3: TextStyle(
      fontFamily: fontFamily,
      fontSize: 18,
      fontWeight: FontWeight.w600,
      height: 1.25,
    ),
    title4: TextStyle(
      fontFamily: fontFamily,
      fontSize: 16,
      fontWeight: FontWeight.w600,
      height: 1.25,
    ),
  );

  static TextStyle monoStyle({
    required double fontSize,
    FontWeight fontWeight = FontWeight.w500,
    Color? color,
    double? letterSpacing,
  }) {
    return TextStyle(
      fontFamily: fontFamily,
      fontSize: fontSize,
      fontWeight: fontWeight,
      color: color,
      letterSpacing: letterSpacing,
      fontFeatures: tabularFeatures,
    );
  }
}
