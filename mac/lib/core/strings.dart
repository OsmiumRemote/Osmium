import 'package:flutter/widgets.dart';

import '../l10n/generated/app_localizations.dart';
import '../l10n/language_pack.dart';

export '../l10n/generated/app_localizations.dart' show AppLocalizations;

extension LocalizedContext on BuildContext {
  AppLocalizations get l10n => AppLocalizations.of(this);
}

/// Persist BCP-47 tags, including the original "en" and "zh" preferences.
/// The language menu and secondary windows use the same generated catalog.
extension type const AppLanguage._(String name) {
  static const system = AppLanguage._('system');
  static Map<AppLanguage, Locale> get choices => {
    for (final locale in AppLocalizations.supportedLocales)
      AppLanguage._(locale.toLanguageTag()): locale,
    for (final pack in languagePacks.all) AppLanguage._(pack.tag): pack.locale,
  };

  static AppLanguage parse(Object? value) {
    if (value is! String) return system;
    final language = AppLanguage._(value);
    return choices.containsKey(language) ? language : system;
  }

  Locale resolve(List<Locale> preferred) {
    final available = choices;
    final selected = available[this];
    if (selected != null) return selected;
    for (final locale in preferred) {
      final matches = available.values.where(
        (l) => l.languageCode == locale.languageCode,
      );
      if (matches.isNotEmpty) {
        return basicLocaleListResolution([locale], matches);
      }
    }
    return const Locale('en');
  }
}

/// Each desktop window has its own Flutter isolate. Services without a widget
/// context use the same generated messages as the window's localization delegate.
AppLocalizations _messages = lookupAppLocalizations(const Locale('zh'));
AppLocalizations get appStrings => _messages;
void setAppLocale(Locale locale) {
  _messages =
      languagePacks[locale.toLanguageTag()]?.strings ??
      lookupAppLocalizations(locale);
}

String languageName(Locale locale) =>
    languagePacks[locale.toLanguageTag()]?.strings.languageName ??
    lookupAppLocalizations(locale).languageName;
