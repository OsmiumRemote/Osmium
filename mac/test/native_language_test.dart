import "dart:ui" show Locale;

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_mac/core/strings.dart';
import 'package:osmium_mac/l10n/language_pack.dart';
import 'package:osmium_mac/services/engine/platform_bridge.dart';
import 'package:osmium_mac/services/network/mac_update_service.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  test(
    'desktop menu, panels, notifications and update labels use the active pack',
    () async {
      const channel = MethodChannel('com.osmium.mac/native');
      final messenger =
          TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
      final sent = <String, Map>{};
      messenger.setMockMethodCallHandler(channel, (call) async {
        sent[call.method] = call.arguments as Map;
        return null;
      });
      const original = Locale('zh');
      addTearDown(() {
        setAppLocale(original);
        messenger.setMockMethodCallHandler(channel, null);
      });
      final bridge = PlatformBridge();
      final pack = LanguagePack.parse({
        '@@locale': 'fr-CA',
        'languageName': 'Français',
        'menuCopy': 'Copier',
        'quitOsmium': 'Quitter Osmium',
        'remoteConnectionBody': 'Connexion de {peer}',
        'authorizeFolder': 'Autoriser',
        'pasteHere': 'Coller ici',
        'newVersionAvailable': 'Version {version} disponible',
      });
      languagePacks.register(pack);
      setAppLocale(pack.locale);
      await bridge.setNativeMenu(appStrings);
      await bridge.chooseClipboardFileDestination();
      await bridge.chooseStandaloneFileDirectory(null);
      await bridge.hostSessionStarted(
        controllerName: 'A{peer}',
        notify: true,
        dockAttention: false,
        lockWindow: false,
      );
      final menu = sent['setNativeMenu']!;
      expect(menu['menuCopy'], 'Copier');
      expect(menu['quitOsmium'], 'Quitter Osmium');
      expect(menu['menuCut'], 'Cut');
      expect(sent['chooseStandaloneFileDirectory']!['prompt'], 'Autoriser');
      expect(sent['chooseClipboardFileDestination']!['accept'], 'Coller ici');
      expect(
        sent['hostSessionStarted']!['notificationBody'],
        'Connexion de A{peer}',
      );
      expect(appStrings.newVersionAvailable('2'), 'Version 2 disponible');
      expect(MacUpdate.updateLanguage(appStrings.localeName), 'fr-CA');
      final update = MacUpdate.fromManifest({
        'ok': true,
        'data': {'version': '2.0.0', 'notes': 'Release {version}'},
      }, '1.0.0');
      expect(update?.notes, 'Release {version}');
      setAppLocale(original);
      await bridge.setNativeMenu(appStrings);
      expect(sent['setNativeMenu']!['menuCopy'], '复制');
      expect(MacUpdate.updateLanguage(appStrings.localeName), 'zh-CN');
      expect(MacUpdate.updateLanguage('en'), 'en-US');
    },
  );
}
