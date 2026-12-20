# Desktop translations

Windows, macOS and Linux use the same UTF-8 `.arb` file for each language.
Copy [app_en.arb](app_en.arb) or [app_zh.arb](app_zh.arb), set `@@locale`
to the language tag and `languageName` to the name shown in Settings.

Place the file in the application's `Languages` directory, creating it if needed.
The usual locations are

| Platform | Directory |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Osmium\Languages` |
| Windows portable | `OsmiumData\Languages` next to the executable |
| macOS | `~/Library/Application Support/com.osmium.osmiumMac/Languages` |
| Linux | `$XDG_DATA_HOME/com.osmium.desktop/Languages` (usually under `~/.local/share`) |

Restart Osmium after adding, editing or removing files. Select the language
in **Settings → General → Interface Language**. The default follows the
system. A manual selection persists until changed.

## Example file `app_fr_CA.arb`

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
contains platform-specific messages. Missing or invalid messages use English.

Use one file per language tag, up to 1 MiB. The built-in English and Chinese
locales are reserved. Osmium identifies translations by `@@locale` and reads
files in place. Server-provided release notes retain their original language.

## Maintaining built-in translations

Edit both catalogs here. Existing Windows IDs map to shared keys through
[WindowsKeys.json](../../../src/Osmium.App/Strings/WindowsKeys.json).
Run `flutter gen-l10n` and `dart tool/generate_language_pack.dart` from
`mac/`, then run `flutter test test/desktop_parity_test.dart test/language_pack_test.dart`.
Commit regenerated Dart files with the catalogs. Windows embeds the ARB
files directly at build time.
