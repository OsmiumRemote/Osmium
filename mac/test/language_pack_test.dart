import 'dart:convert';
import 'dart:io';

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_mac/app.dart';
import 'package:osmium_mac/core/models/osmium_settings.dart';
import 'package:osmium_mac/core/strings.dart';
import 'package:osmium_mac/l10n/language_pack.dart';
import 'package:osmium_mac/ui/shell/window_language.dart';

const french = {
  '@@locale': 'fr-CA',
  'languageName': 'Français',
  'settings': 'Paramètres',
  'controllerAndHost': '{host} ← {controller}',
  'deleteItemPrompt': '{wrong}',
  'OtherPlatform.String': '{0}',
};

void main() {
  test(
    'first run follows system, manual override persists and can be reset',
    () {
      final defaults = OsmiumSettings.fromJson({});
      expect(defaults.languagePreference, AppLanguage.system);
      expect(
        defaults.languagePreference.resolve(const [Locale('zh', 'CN')]),
        const Locale('zh'),
      );
      expect(
        defaults.languagePreference.resolve(const [Locale('xx')]),
        const Locale('en'),
      );
      languagePacks.register(LanguagePack.parse(french));
      const preferred = [Locale('fr', 'CA')];
      expect(defaults.languagePreference.resolve(preferred), preferred.first);
      final manual = defaults.copyWith(
        languagePreference: AppLanguage.parse('en'),
      );
      expect(
        OsmiumSettings.fromJson(manual.toJson()).languagePreference
            .resolve(preferred),
        const Locale('en'),
      );
      final custom = manual.copyWith(
        languagePreference: AppLanguage.parse('fr-CA'),
      );
      expect(
        OsmiumSettings.fromJson(custom.toJson()).languagePreference
            .resolve(const [Locale('zh')]),
        preferred.first,
      );
      final reset = custom.copyWith(languagePreference: AppLanguage.system);
      expect(
        OsmiumSettings.fromJson(reset.toJson()).languagePreference
            .resolve(const [Locale('zh')]),
        const Locale('zh'),
      );
      expect(AppLanguage.parse('missing'), AppLanguage.system);
    },
  );

  test(
    'invalid entries fall back and user values are never expanded twice',
    () {
      final strings = LanguagePack.parse(french).strings;
      expect(strings.settings, 'Paramètres');
      expect(strings.controllerAndHost('{host}', 'B'), 'B ← {host}');
      expect(strings.deleteItemPrompt('X'), 'Delete “X”?');
      expect(strings.languageSystem, 'System');
      for (final tag in [
        '../../x',
        'zh',
        'En',
        'en-US',
        'ZH-cn',
        '',
        'fr/CA',
        'en\n',
      ]) {
        expect(
          () => LanguagePack.parse({...french, '@@locale': tag}),
          throwsFormatException,
        );
      }
    },
  );

  test('startup discovers only valid ARB files by metadata', () async {
    final dir = await Directory.systemTemp.createTemp('pack-');
    addTearDown(() => dir.delete(recursive: true));
    final store = LanguagePacks();
    await store.load(supportDirectory: dir);
    expect(store.all, isEmpty);
    final folder = await Directory('${dir.path}/Languages').create();
    Future<File> write(String name, String value) =>
        File('${folder.path}/$name').writeAsString(value);
    final catalog = jsonEncode({
      ...french,
      '@@windows': {'FastUpdate_Title': 'Mise à jour'},
    });
    final original = await write('Any filename.arb', catalog);
    await write('not-arb.json', jsonEncode({...french, '@@locale': 'it'}));
    await write('broken.arb', '{');
    await write(
      'oversize.arb',
      jsonEncode({...french, '@@locale': 'pt', 'padding': 'X' * (1024 * 1024)}),
    );
    await write('second.arb', jsonEncode({...french, 'settings': 'Duplicate'}));
    await write('reserved.arb', jsonEncode({...french, '@@locale': 'en-US'}));
    await store.load(supportDirectory: dir);
    expect(store.all.single.tag, 'fr-CA');
    expect(store['fr-CA']!.strings.settings, 'Paramètres');
    expect(await original.readAsString(), catalog);
  });

  testWidgets(
    'secondary window switches by tag after a single catalog handshake',
    (tester) async {
      tester.binding.defaultBinaryMessenger.setMockMethodCallHandler(
        const MethodChannel('appkit_ui_element_colors'),
        (call) async => {'hueComponent': 0.6085324903200698},
      );
      addTearDown(() {
        windowLanguage.value = AppLanguage.system;
        setAppLocale(const Locale('zh'));
      });
      windowLanguage.value = AppLanguage.parse('en');
      await tester.pumpWidget(
        ProviderScope(
          child: OsmiumMacApp(
            sessionTheme: ThemePreference.light,
            sessionPage: Builder(
              builder: (context) => Text(context.l10n.settings),
            ),
          ),
        ),
      );
      await tester.pumpAndSettle();
      expect(find.text('Settings'), findsOneWidget);
      updateWindowLanguage(
        'en',
        catalogs: [
          null,
          {...french, '@@locale': 'fr-FR'},
        ],
      );
      updateWindowLanguage('fr-FR');
      await tester.pumpAndSettle();
      expect(find.text('Paramètres'), findsOneWidget);
      expect(appStrings.settings, 'Paramètres');
      expect(
        windowCatalogs().where((p) => p['@@locale'] == 'fr-FR'),
        hasLength(1),
      );
      updateWindowLanguage('en');
      await tester.pumpAndSettle();
      expect(find.text('Settings'), findsOneWidget);
      updateWindowLanguage('zh');
      await tester.pumpAndSettle();
      expect(find.text('设置'), findsOneWidget);
    },
  );
}
