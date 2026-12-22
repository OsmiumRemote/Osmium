import 'package:flutter/foundation.dart';

import '../../core/strings.dart';
import '../../l10n/language_pack.dart';

/// Session and file windows receive preference changes from the main engine.
final windowLanguage = ValueNotifier(AppLanguage.system);

// Send catalogs only in the initial handshake. Later updates carry just the tag.
List<Map<String, String>> windowCatalogs() => [
  for (final pack in languagePacks.all) pack.toJson(),
];

void updateWindowLanguage(Object? name, {Object? catalogs}) {
  if (catalogs is List) {
    for (final data in catalogs) {
      try {
        languagePacks.register(LanguagePack.parse(data));
      } on FormatException {
        // Ignore malformed entries just as at startup.
      }
    }
  }
  windowLanguage.value = AppLanguage.parse(name);
}
