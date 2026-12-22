using System.IO;
using System.Text.Json;
using Osmium.App.Services;

namespace Osmium.Updater;

internal static class UpdaterStrings
{
    static UpdaterStrings()
    {
        // The elevated recovery path must not read user-controlled files.
        if (UpdateTransaction.IsElevated)
        {
            LocalizationService.Initialize("auto");
            return;
        }

        string root = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, ".."));
        string data = File.Exists(Path.Combine(root, "portable.dat")) ? Path.Combine(root, "OsmiumData") :
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Osmium");
        LocalizationService.Initialize(ReadLanguage(Path.Combine(data, "settings.json")), data);
    }

    private static string ReadLanguage(string path)
    {
        try
        {
            using var file = File.OpenRead(path);
            if (file.Length <= 4 * 1024 * 1024)
            {
                using var settings = JsonDocument.Parse(file);
                if (settings.RootElement.TryGetProperty("language", out var value) &&
                    value.ValueKind == JsonValueKind.String) return value.GetString()!;
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException)
        {
            // Updating must also work before first launch or with damaged settings.
        }
        return "auto";
    }

    public static string Get(string key) => LocalizationService.GetString(key);

    public static string Format(string key, params object[] args) => LocalizationService.Format(key, args);
}
