using System.Text.Json;
using System.Text.Json.Serialization;

namespace Osmium.Core.Services;

internal sealed record ClipboardFileEntry(
    [property: JsonPropertyName("rel")] string Path,
    [property: JsonPropertyName("size")] long Size,
    [property: JsonPropertyName("dir")] bool Directory);

internal sealed record ClipboardFileOffer(
    [property: JsonPropertyName("roots")] string[] Roots,
    [property: JsonPropertyName("items")] ClipboardFileEntry[] Entries)
{
    internal const int MaxEntries = 10000;

    [JsonIgnore]
    public long TotalBytes { get; private set; }

    [JsonIgnore]
    public string Summary => Roots.Length == 1 ? Roots[0] : $"{Roots[0]} (+{Roots.Length - 1})";

    public static ClipboardFileOffer? Read(ReadOnlySpan<byte> bytes)
    {
        ClipboardFileOffer? offer;
        try { offer = JsonSerializer.Deserialize<ClipboardFileOffer>(bytes); }
        catch (JsonException) { return null; }

        if (offer is not { Roots.Length: > 0 and <= MaxEntries, Entries.Length: > 0 and <= MaxEntries }) return null;
        var paths = new Dictionary<string, ClipboardFileEntry>(StringComparer.OrdinalIgnoreCase);
        foreach (var entry in offer.Entries)
        {
            if (entry == null || string.IsNullOrEmpty(entry.Path) || entry.Path.Length >= 260 ||
                entry.Size < 0 || entry.Directory && entry.Size != 0 || entry.Size > long.MaxValue - offer.TotalBytes ||
                !paths.TryAdd(entry.Path, entry))
                return null;
            offer.TotalBytes += entry.Size;
            foreach (var part in entry.Path.Split('/'))
            {
                if (part.Length == 0 || part is "." or ".." || part.EndsWith('.') || part.EndsWith(' ') ||
                    part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0) return null;
            }
        }

        var roots = new HashSet<string>(offer.Roots, StringComparer.OrdinalIgnoreCase);
        foreach (var path in paths.Keys)
        {
            int slash = path.LastIndexOf('/');
            if (slash < 0 ? !roots.Remove(path) :
                !paths.TryGetValue(path[..slash], out var parent) || !parent.Directory) return null;
        }
        return roots.Count == 0 && offer.Roots.Length == offer.Roots.Distinct(StringComparer.OrdinalIgnoreCase).Count()
            ? offer : null;
    }
}
