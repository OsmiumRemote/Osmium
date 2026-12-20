# Windows desktop translations

Use the [shared desktop catalogs](../../../mac/lib/l10n/README.md). The Windows
app and updater embed the same ARB files used by Flutter.

[WindowsKeys.json](WindowsKeys.json) maps existing Windows resource IDs to
shared message keys. It contains no translations. For a new message, reuse
a shared key when the meaning and placeholders match. Otherwise add the
Windows-specific ID under `@@windows` in both catalogs. Keep format specifiers
such as `{0:F1}` intact. Both targets must include the same embedded resources.

The **+** button in **Settings → General → Language** imports a catalog.
Windows keeps the complete file in `Languages/<locale>.json` in the application's
data directory. Elevated updater processes only use bundled resources.
