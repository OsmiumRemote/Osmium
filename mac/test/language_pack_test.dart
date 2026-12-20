import 'dart:convert';
import 'dart:io';
import 'dart:isolate';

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
      for (final tag in ['../../x', 'zh', 'En', '', 'fr/CA', 'en\n']) {
        expect(
          () => LanguagePack.parse({...french, '@@locale': tag}),
          throwsFormatException,
        );
      }
    },
  );

  test('import, replace, restart, damaged file and oversize input', () async {
    final dir = await Directory.systemTemp.createTemp('pack-');
    addTearDown(() => dir.delete(recursive: true));
    final store = LanguagePacks(directory: dir);
    final input = File('${dir.path}/input.arb');
    final catalog = jsonEncode({
      ...french,
      '@@windows': {'FastUpdate_Title': 'Mise à jour'},
    });
    await input.writeAsString(catalog);
    await store.install(input);
    expect(await File('${dir.path}/fr-CA.json').readAsString(), catalog);
    await input.writeAsString(jsonEncode({...french, 'settings': 'Nouveau'}));
    await store.install(input);
    await File('${dir.path}/broken.json').writeAsString('{');
    final restored = LanguagePacks(directory: dir);
    await restored.load();
    expect(restored.all.single.strings.settings, 'Nouveau');
    await input.writeAsString('X' * (1024 * 1024 + 1));
    await expectLater(store.install(input), throwsFormatException);
    expect(store.all.single.strings.settings, 'Nouveau');
  });

  testWidgets(
    'secondary window switches across imported, updated and built-in languages',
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
      for (final label in ['Paramètres', 'Nouveau']) {
        expect(
          receiveLanguagePack([
            'languagePack',
            {...french, 'settings': label},
          ]),
          true,
        );
        updateWindowLanguage('fr-CA');
        await tester.pumpAndSettle();
        expect(find.text(label), findsOneWidget);
        expect(appStrings.settings, label);
      }
      updateWindowLanguage('en');
      await tester.pumpAndSettle();
      expect(find.text('Settings'), findsOneWidget);
      updateWindowLanguage('zh');
      await tester.pumpAndSettle();
      expect(find.text('设置'), findsOneWidget);
    },
  );

  test(
    'new and existing windows receive each installed version once',
    () async {
      final inbox = ReceivePort();
      final messages = inbox.toList();
      final sender = WindowLanguageSender();
      for (final value in ['A', 'B']) {
        languagePacks.register(
          LanguagePack.parse({...french, 'settings': value}),
        );
        sender.sync(inbox.sendPort, AppLanguage.system);
        sender.sync(inbox.sendPort, AppLanguage.parse('fr-CA'));
      }
      await Future<void>.delayed(Duration.zero);
      inbox.close();
      expect((await messages).map((m) => m[1]['settings']), ['A', 'B']);
    },
  );
}
