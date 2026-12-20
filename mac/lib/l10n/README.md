# Desktop language packs

Windows, macOS and Linux use one UTF-8 JSON file per language.
Copy [app_en.arb](app_en.arb) or [app_zh.arb](app_zh.arb), change `@@locale`
to your language tag and set `languageName` to the name in that language.
Import the same file in **Settings → General → Interface Language** on each
device. Neither a rebuild nor a separate file per platform is required.

```json
{
  "@@locale": "fr-CA",
  "languageName": "Français (Canada)",
  "settings": "Paramètres",
  "online": "En ligne",
  "controllerAndHost": "{controller} contrôle {host}",
  "@@windows": {
    "FastUpdate_Title": "Mise à jour",
    "Session_WhoControllingWhomFmt": "{0} contrôle {1}"
  }
}
```

Keep message keys and placeholders intact. Named placeholders such as
`{host}` and positional placeholders such as `{0:F1}` may be reordered.
The top level contains shared and Flutter messages. The `@@windows` object
contains platform-specific messages. Flutter ignores this metadata. Both
clients retain the complete imported file. Missing or invalid entries fall
back to English. Only import translations from trusted sources.

Use a supported BCP-47 tag with a language and optional script and region.
Imports accept .json or .arb up to 1 MiB. Built-in languages are reserved.
Importing the same language again replaces its installed copy. The default
follows the system and falls back to English. A manual selection persists
until changed. Server-provided release notes keep their original language.

## Maintaining built-in translations

Edit both catalogs here. Existing Windows IDs map to shared keys through
[WindowsKeys.json](../../../src/Osmium.App/Strings/WindowsKeys.json).
Run `flutter gen-l10n` and `dart tool/generate_language_pack.dart` from
`mac/`, then run `flutter test test/desktop_parity_test.dart test/language_pack_test.dart`.
Commit regenerated Dart files with the catalogs. Windows embeds the ARB
files directly at build time.
