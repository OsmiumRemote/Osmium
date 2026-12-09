using System.Text.Json;
using System.Text.Json.Serialization;

namespace Osmium.Core.Services;

internal sealed class ClipboardFileEntry
{
    [JsonPropertyName("rel")] public string RelPath { get; init; } = string.Empty;
    [JsonPropertyName("size")] public long Size { get; init; }
    [JsonPropertyName("dir")] public bool IsDirectory { get; init; }
}

internal sealed class ClipboardFileManifest
{
    [JsonPropertyName("roots")] public List<string> Roots { get; init; } = [];
    [JsonPropertyName("items")] public List<ClipboardFileEntry> Items { get; init; } = [];
}

// Only validated manifests can be presented to Explorer as virtual files.
internal sealed record ClipboardFileOffer(IReadOnlyList<ClipboardFileEntry> Entries, string Summary, long TotalBytes)
{
    internal const int MaxEntries = 10000;
    internal const int MaxManifestBytes = 4 * 1024 * 1024;

    public static ClipboardFileOffer? Read(ReadOnlySpan<byte> bytes)
    {
        ClipboardFileManifest? offer;
        try { offer = JsonSerializer.Deserialize<ClipboardFileManifest>(bytes); }
        catch (JsonException) { return null; }

        return Validate(offer);
    }

    internal static ClipboardFileOffer? Validate(ClipboardFileManifest? offer)
    {
        if (offer is not { Roots.Count: > 0 and <= MaxEntries, Items.Count: > 0 and <= MaxEntries }) return null;
        long totalBytes = 0;
        var paths = new Dictionary<string, ClipboardFileEntry>(StringComparer.OrdinalIgnoreCase);
        foreach (var entry in offer.Items)
        {
            if (entry == null || string.IsNullOrEmpty(entry.RelPath) || entry.RelPath.Length >= 260 ||
                entry.Size < 0 || entry.IsDirectory && entry.Size != 0 || entry.Size > long.MaxValue - totalBytes ||
                !paths.TryAdd(entry.RelPath, entry))
                return null;
            totalBytes += entry.Size;
            foreach (var part in entry.RelPath.Split('/'))
            {
                if (part.Length == 0 || part is "." or ".." || part.EndsWith('.') || part.EndsWith(' ') ||
                    part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0) return null;
            }
        }

        var roots = new HashSet<string>(offer.Roots, StringComparer.OrdinalIgnoreCase);
        if (roots.Count != offer.Roots.Count) return null;
        foreach (var path in paths.Keys)
        {
            int slash = path.LastIndexOf('/');
            if (slash < 0 ? !roots.Remove(path) :
                !paths.TryGetValue(path[..slash], out var parent) || !parent.IsDirectory) return null;
        }
        if (roots.Count != 0) return null;
        string first = offer.Roots[0];
        string summary = offer.Roots.Count == 1 ? first : $"{first} (+{offer.Roots.Count - 1})";
        return new ClipboardFileOffer(offer.Items, summary, totalBytes);
    }
}
