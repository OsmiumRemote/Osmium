# Windows translations

Windows uses the [shared desktop ARB files](../../../mac/lib/l10n/README.md).
[WindowsKeys.json](WindowsKeys.json) maps Windows resource IDs to shared
keys and contains no translations. Use a shared key when the meaning and
placeholders match. Otherwise add the ID under `@@windows` in both catalogs.

The app and updater embed the same catalogs. Elevated recovery processes
use only the bundled translations.
