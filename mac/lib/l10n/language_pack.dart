import 'dart:convert';
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';
import 'package:path_provider/path_provider.dart';

import 'generated/app_localizations.dart';
import 'generated/app_localizations_en.dart';

part 'language_pack.g.dart';

/// An imported catalog is data only. Locale tags never become arbitrary paths.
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
    if (AppLocalizations.supportedLocales.contains(locale)) {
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

class LanguagePacks extends ChangeNotifier {
  LanguagePacks({this.directory});
  final Directory? directory;
  final _installed = <String, LanguagePack>{};
  Iterable<LanguagePack> get all => _installed.values;
  LanguagePack? operator [](String tag) => _installed[tag];

  Future<Directory> _root() async =>
      directory ??
      Directory('${(await getApplicationSupportDirectory()).path}/languages');

  static const _limit = 1024 * 1024;
  Future<List<int>> _read(File file) async {
    final stat = await file.stat();
    if (stat.type != FileSystemEntityType.file || stat.size > _limit) {
      throw const FormatException();
    }
    return file
        .openRead(0, _limit + 1)
        .fold<List<int>>([], (b, chunk) => b..addAll(chunk));
  }

  LanguagePack _parse(List<int> bytes) {
    if (bytes.length > _limit) throw const FormatException();
    return LanguagePack.parse(jsonDecode(utf8.decode(bytes)));
  }

  Future<void> load() async {
    try {
      final dir = await _root();
      if (!await dir.exists()) return;
      await for (final file in dir.list(followLinks: false)) {
        if (file is! File || !file.path.endsWith('.json')) continue;
        try {
          final pack = _parse(await _read(file));
          if (file.path == '${dir.path}/${pack.tag}.json') {
            _installed[pack.tag] = pack;
          }
        } on Exception {
          // A damaged pack must not prevent the remaining catalogs from loading.
        }
      }
    } on Exception {
      // The built-in catalogs remain available without a writable profile.
    }
  }

  Future<LanguagePack> install(File file) async {
    final bytes = await _read(file);
    final pack = _parse(bytes);
    final dir = await _root();
    await dir.create(recursive: true);
    final temp = await dir.createTemp('.import-');
    try {
      final out = File('${temp.path}/pack.json');
      await out.writeAsBytes(bytes, flush: true);
      await out.rename('${dir.path}/${pack.tag}.json');
    } finally {
      await temp.delete(recursive: true);
    }
    register(pack);
    return pack;
  }

  void register(LanguagePack pack) {
    _installed[pack.tag] = pack;
    notifyListeners();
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
