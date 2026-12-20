import 'dart:convert';
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';
import 'package:path_provider/path_provider.dart';

import 'generated/app_localizations.dart';
import 'generated/app_localizations_en.dart';

part 'language_pack.g.dart';

/// A read-only catalog identified by its locale, independent of its filename.
class LanguagePack {
  LanguagePack._(this.locale, this.messages);
  final Locale locale;
  final Map<String, String> messages;
  late final AppLocalizations strings = _PackMessages(this);
  String get tag => locale.toLanguageTag();

  static final _tag = RegExp(
    r'^([A-Za-z]{2,3})(?:-([A-Za-z]{4}))?(?:-([A-Za-z]{2}|[0-9]{3}))?$',
  );
  static final _brace = RegExp(r'[{}]');
  static final _placeholder = RegExp(r'\{(\w+)\}');

  factory LanguagePack.parse(Object? data) {
    if (data is! Map) throw const FormatException();
    final tag = data['@@locale'];
    final name = data['languageName'];
    final parts = tag is String ? _tag.firstMatch(tag) : null;
    if (parts == null ||
        name is! String ||
        name.trim().isEmpty ||
        name.length > 64 ||
        name.contains(RegExp(r'[\x00-\x1f\x7f]'))) {
      throw const FormatException();
    }
    final script = parts[2];
    final locale = Locale.fromSubtags(
      languageCode: parts[1]!.toLowerCase(),
      scriptCode: script == null
          ? null
          : script[0].toUpperCase() + script.substring(1).toLowerCase(),
      countryCode: parts[3]?.toUpperCase(),
    );
    if (AppLocalizations.supportedLocales.contains(locale) ||
        locale == const Locale('en', 'US') ||
        locale == const Locale('zh', 'CN')) {
      throw const FormatException();
    }
    final values = <String, String>{};
    for (final entry in data.entries) {
      final key = entry.key;
      final value = entry.value;
      if (key is String &&
          !key.startsWith('@') &&
          value is String &&
          value.trim().isNotEmpty &&
          value.length <= 8192) {
        values[key] = value;
      }
    }
    if (values.length < 2 || name.contains(_brace)) {
      throw const FormatException();
    }
    return LanguagePack._(locale, Map.unmodifiable(values));
  }

  Map<String, String> toJson() => {'@@locale': tag, ...messages};

  String? text(String key, [Map<String, Object> args = const {}]) {
    final value = messages[key];
    if (value == null) return null;
    if (args.isEmpty) return value.contains(_brace) ? null : value;
    if (value.replaceAll(_placeholder, '').contains(_brace)) return null;
    final used = <String>{};
    var valid = true;
    final result = value.replaceAllMapped(_placeholder, (match) {
      final name = match[1]!;
      if (!args.containsKey(name) || !used.add(name)) valid = false;
      return args[name].toString();
    });
    return valid && used.length == args.length ? result : null;
  }
}

final languagePacks = LanguagePacks();

class LanguagePacks {
  static const _limit = 1024 * 1024;
  final _installed = <String, LanguagePack>{};
  Iterable<LanguagePack> get all => _installed.values;
  LanguagePack? operator [](String tag) => _installed[tag];

  void register(LanguagePack pack) =>
      _installed.putIfAbsent(pack.tag, () => pack);

  Future<void> load({Directory? supportDirectory}) async {
    try {
      final root = supportDirectory ?? await getApplicationSupportDirectory();
      final dir = Directory('${root.path}/Languages');
      if (!await dir.exists()) return;
      final files = await dir
          .list(followLinks: false)
          .where(
            (entry) =>
                entry is File && entry.path.toLowerCase().endsWith('.arb'),
          )
          .cast<File>()
          .toList();
      files.sort((a, b) => a.path.compareTo(b.path));
      for (final file in files) {
        try {
          if (await file.length() > _limit) continue;
          final bytes = await file
              .openRead(0, _limit + 1)
              .fold<List<int>>([], (b, chunk) => b..addAll(chunk));
          if (bytes.length <= _limit) {
            register(LanguagePack.parse(jsonDecode(utf8.decode(bytes))));
          }
        } on Exception {
          // A broken file must not hide other languages.
        }
      }
    } on Exception {
      // Built-in languages work even when the profile is unavailable.
    }
  }
}

class LanguagePackDelegate extends LocalizationsDelegate<AppLocalizations> {
  const LanguagePackDelegate(this.pack);
  final LanguagePack pack;
  @override
  bool isSupported(Locale locale) => true;
  @override
  Future<AppLocalizations> load(Locale locale) =>
      SynchronousFuture(pack.strings);
  @override
  bool shouldReload(LanguagePackDelegate old) => !identical(pack, old.pack);
}
