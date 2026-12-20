import 'dart:isolate';

import 'package:flutter/foundation.dart';

import '../../core/strings.dart';
import '../../l10n/language_pack.dart';

/// Session and file windows receive preference changes from the main engine.
final windowLanguage = ValueNotifier(AppLanguage.system);
void updateWindowLanguage(Object? name) {
  windowLanguage.value = AppLanguage.parse(name);
}

// The main engine sends a pack once per window or replacement, before its
// language preference. Ordinary session state updates stay small.
class WindowLanguageSender {
  final _sent = <String, LanguagePack>{};
  void sync(SendPort? client, AppLanguage language) {
    if (client == null) return;
    for (final pack in languagePacks.all) {
      if (language != AppLanguage.system && language.name != pack.tag) continue;
      if (identical(_sent[pack.tag], pack)) continue;
      _sent[pack.tag] = pack;
      client.send(['languagePack', pack.toJson()]);
    }
  }
}

bool receiveLanguagePack(Object? message) {
  if (message case ['languagePack', final Map data]) {
    try {
      languagePacks.register(LanguagePack.parse(data));
    } on FormatException {
      // Keep this window usable with its current language.
    }
    return true;
  }
  return false;
}
