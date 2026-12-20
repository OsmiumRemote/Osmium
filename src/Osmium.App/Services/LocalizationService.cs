using System.Collections.Concurrent;
using System.Globalization;
using System.Text.Json;
using System.IO;

namespace Osmium.App.Services;

public static partial class LocalizationService
{
    // Capture the system locale before applying a per-app override.
    private static readonly CultureInfo SystemLanguage = CultureInfo.CurrentUICulture;

    private static readonly Dictionary<string, string> WindowsKeys = LoadKeys();
    private static volatile IReadOnlyDictionary<string, string>? _strings;
    private static string _activeLanguage = SystemLanguage.TwoLetterISOLanguageName == "zh" ? "zh-CN" : "en-US";
    private static readonly Lazy<Dictionary<string, string>> EmbeddedChinese = new(() => LoadEmbeddedStrings("zh-CN"));
    private static readonly Lazy<Dictionary<string, string>> EmbeddedEnglish = new(() => LoadEmbeddedStrings("en-US"));

    private static readonly ConcurrentDictionary<string, LanguagePack> Packs = new(StringComparer.OrdinalIgnoreCase);
    private static string? _packDirectory;

    public static event Action? LanguageChanged;

    public static string ActiveLanguage => _activeLanguage;

    public static string ResolveLanguage(string? preferredLanguage) => preferredLanguage switch
    {
        "en-US" => "en-US",
        "zh-CN" => "zh-CN",
        _ when preferredLanguage != null && Packs.TryGetValue(preferredLanguage, out var pack) => pack.Locale,
        _ => ResolveSystemLanguage()
    };

    private static string ResolveSystemLanguage()
    {
        for (var language = SystemLanguage; language.Name.Length != 0; language = language.Parent)
        {
            if (Packs.TryGetValue(language.Name, out var pack)) return pack.Locale;
        }
        return SystemLanguage.TwoLetterISOLanguageName == "zh" ? "zh-CN" : "en-US";
    }

    internal static IEnumerable<LanguagePack> InstalledPacks => Packs.Values.OrderBy(pack => pack.Name);

    internal static Task<LanguagePack?> ReadPackAsync(string path) =>
        Task.Run(() => LanguagePack.Read(path, EmbeddedEnglish.Value, importing: true));

    internal static void InstallPack(LanguagePack pack)
    {
        pack.Save(_packDirectory ?? throw new InvalidOperationException());
        Packs[pack.Locale] = pack with { Source = null };
    }

    public static void Initialize(string preferredLanguage, string? dataDirectory = null)
    {
        if (dataDirectory != null)
        {
            _packDirectory = Path.Combine(dataDirectory, "Languages");
            Packs.Clear();
            try
            {
                if (Directory.Exists(_packDirectory))
                    foreach (string file in Directory.EnumerateFiles(_packDirectory, "*.json"))
                        if (LanguagePack.Read(file, EmbeddedEnglish.Value) is { } pack &&
                            string.Equals(Path.GetFileNameWithoutExtension(file), pack.Locale, StringComparison.OrdinalIgnoreCase))
                            Packs[pack.Locale] = pack;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                // The built-in languages remain available.
            }
        }

        SetLanguage(ResolveLanguage(preferredLanguage));
    }

    public static void ApplyLanguage(string preferredLanguage, bool reload = false)
    {
        string resolved = ResolveLanguage(preferredLanguage);
        bool changed = !string.Equals(_activeLanguage, resolved, StringComparison.OrdinalIgnoreCase);
        SetLanguage(resolved);
        if (changed || reload)
        {
            LanguageChanged?.Invoke();
        }
    }

    private static void SetLanguage(string resolved)
    {
        _activeLanguage = resolved;
        try
        {
            var culture = CultureInfo.GetCultureInfo(resolved);
            CultureInfo.CurrentUICulture = culture;
            CultureInfo.DefaultThreadCurrentUICulture = culture;
        }
        catch
        {
        }

        _strings = Packs.TryGetValue(resolved, out var pack)
            ? pack.Messages
            : resolved == "zh-CN" ? EmbeddedChinese.Value : EmbeddedEnglish.Value;
    }

    public static string GetString(string key)
    {
        string message = WindowsKeys.GetValueOrDefault(key, key);
        var strings = _strings ?? (_activeLanguage == "zh-CN" ? EmbeddedChinese.Value : EmbeddedEnglish.Value);
        return strings.TryGetValue(message, out var text)
            ? text : EmbeddedEnglish.Value.GetValueOrDefault(message, key);
    }

    private static Stream Resource(string name) =>
        typeof(LocalizationService).Assembly.GetManifestResourceStream($"Osmium.Strings.{name}")
        ?? throw new InvalidDataException(name);

    private static Dictionary<string, string> LoadKeys()
    {
        using var stream = Resource("Keys");
        return JsonSerializer.Deserialize<Dictionary<string, string>>(stream)!;
    }

    private static Dictionary<string, string> LoadEmbeddedStrings(string language)
    {
        using var stream = Resource(language);
        using var catalog = JsonDocument.Parse(stream);
        var root = catalog.RootElement;
        var messages = root.GetProperty("@@windows").Deserialize<Dictionary<string, string>>()!;
        var shared = WindowsKeys.Values.ToHashSet(StringComparer.Ordinal);
        foreach (var entry in root.EnumerateObject())
            if (shared.Contains(entry.Name) && entry.Value.ValueKind == JsonValueKind.String)
                messages.Add(entry.Name, entry.Value.GetString()!);
        return messages;
    }

    public static string Format(string key, params object[] args)
    {
        string template = GetString(key);
        try
        {
            return string.Format(CultureInfo.CurrentUICulture, template, args);
        }
        catch
        {
            return template;
        }
    }
}
