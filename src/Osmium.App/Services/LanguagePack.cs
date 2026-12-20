using System.Globalization;
using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Osmium.App.Services;

internal sealed record LanguagePack(string Locale, string Name, Dictionary<string, string> Messages, byte[]? Source)
{
    private const int MaxBytes = 1024 * 1024;
    private static readonly Regex Tag = new(@"\A[a-zA-Z]{2,3}(?:-[a-zA-Z]{4})?(?:-[a-zA-Z]{2}|-[0-9]{3})?\z");
    private static readonly Regex Placeholder = new(@"\{\d+(?::[^{}]+)?\}", RegexOptions.NonBacktracking);

    internal static LanguagePack? Read(string file, IReadOnlyDictionary<string, string> english, bool importing = false)
    {
        try
        {
            if ((File.GetAttributes(file) & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != 0)
                return null;
            using var stream = File.Open(file, FileMode.Open, FileAccess.Read, FileShare.Read);
            if (stream.Length is 0 or > MaxBytes) return null;
            var bytes = new byte[stream.Length];
            stream.ReadExactly(bytes);
            using var doc = JsonDocument.Parse(bytes, new JsonDocumentOptions { MaxDepth = 12, AllowDuplicateProperties = false });
            var root = doc.RootElement;
            if (root.ValueKind != JsonValueKind.Object ||
                !root.TryGetProperty("@@locale", out var tag) || tag.ValueKind != JsonValueKind.String ||
                !root.TryGetProperty("languageName", out var label) || label.ValueKind != JsonValueKind.String)
                return null;

            string locale = tag.GetString()!;
            string name = label.GetString()!.Trim();
            if (!Tag.IsMatch(locale) || name.IndexOfAny(['{', '}']) >= 0 ||
                name.Length is 0 or > 64 || name.Any(char.IsControl)) return null;
            locale = CultureInfo.GetCultureInfo(locale, predefinedOnly: true).Name;
            if (locale is "" or "en" or "zh" or "en-US" or "zh-CN") return null;

            var messages = new Dictionary<string, string>(StringComparer.Ordinal);
            ReadMessages(root);
            if (root.TryGetProperty("@@windows", out var windows) && windows.ValueKind == JsonValueKind.Object)
                ReadMessages(windows);
            return messages.Count == 0 ? null : new(locale, name, messages, importing ? bytes : null);

            void ReadMessages(JsonElement section)
            {
                foreach (var entry in section.EnumerateObject())
                {
                    if (entry.Value.ValueKind != JsonValueKind.String ||
                        !english.TryGetValue(entry.Name, out var original)) continue;
                    string text = entry.Value.GetString()!;
                    if (string.IsNullOrWhiteSpace(text) || text.Length > 8192 || text.Contains('\0')) continue;
                    if (HasMatchingPlaceholders(original, text)) messages[entry.Name] = text;
                }
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or CultureNotFoundException or InvalidOperationException)
        {
            return null;
        }
    }

    // Keep format specifiers as well as argument numbers. Reordering is allowed.
    private static bool HasMatchingPlaceholders(string original, string text)
    {
        if (!text.Contains('{') && !text.Contains('}')) return !original.Contains('{');
        string plain = Placeholder.Replace(text, "");
        if (plain.Contains('{') || plain.Contains('}')) return false;
        return Placeholder.Matches(original).Select(m => m.Value).Order(StringComparer.Ordinal)
            .SequenceEqual(Placeholder.Matches(text).Select(m => m.Value).Order(StringComparer.Ordinal));
    }

    internal void Save(string directory)
    {
        Directory.CreateDirectory(directory);
        string path = Path.Combine(directory, Locale + ".json");
        string temporary = Path.Combine(directory, Guid.NewGuid().ToString("N") + ".tmp");
        try
        {
            // Keep the original catalog, including translations used only by other platforms.
            File.WriteAllBytes(temporary, Source ?? throw new InvalidDataException());
            File.Move(temporary, path, overwrite: true);
        }
        finally
        {
            File.Delete(temporary);
        }
    }
}
