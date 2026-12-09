using System.Text;
using System.Text.Json;

namespace Osmium.Core.Services;

internal sealed record ClipboardRawFormat(string Id, int Size);

internal sealed record ClipboardRawSelection(ClipboardRawFormat[] Formats, int[] Indexes, int Size);

internal static class ClipboardRaw
{
    internal const int MaxFormats = 64;
    internal const int MaxFormatBytes = 255;
    internal const int MaxMetadataBytes = 32 * 1024;
    internal const string PlainText = "text/plain;charset=utf-8";
    internal const string Html = "text/html";
    internal const string WinText = "win32:CF_UNICODETEXT";
    internal const string WinHtml = "win32:CF_HTML";
    internal const string WinDib = "win32:CF_DIB";
    internal const string WinDibV5 = "win32:CF_DIBV5";

    internal static bool IsImage(string id)
    {
        int slash = id.IndexOf('/');
        return id is WinDib or WinDibV5 || slash >= 0 &&
            id.AsSpan(0, slash).Trim().Equals("image", StringComparison.OrdinalIgnoreCase);
    }

    internal static byte[] EncodeManifest(IEnumerable<ClipboardRawFormat> formats)
    {
        using var bytes = new MemoryStream();
        using (var json = new Utf8JsonWriter(bytes))
        {
            json.WriteStartArray();
            foreach (var format in formats)
            {
                json.WriteStartArray();
                json.WriteStringValue(format.Id);
                json.WriteNumberValue(format.Size);
                json.WriteEndArray();
            }
            json.WriteEndArray();
        }
        return bytes.ToArray();
    }

    internal static ClipboardRawFormat[]? ReadManifest(ReadOnlyMemory<byte> metadata)
    {
        if (metadata.Length is 0 or > MaxMetadataBytes) return null;
        try
        {
            using var json = JsonDocument.Parse(metadata);
            if (json.RootElement.ValueKind != JsonValueKind.Array ||
                json.RootElement.GetArrayLength() is 0 or > MaxFormats) return null;
            var ids = new HashSet<string>(StringComparer.Ordinal);
            var formats = new List<ClipboardRawFormat>();
            foreach (var entry in json.RootElement.EnumerateArray())
            {
                if (entry.ValueKind != JsonValueKind.Array || entry.GetArrayLength() != 2 ||
                    entry[0].ValueKind != JsonValueKind.String || entry[0].GetString() is not { Length: > 0 } id ||
                    Encoding.UTF8.GetByteCount(id) > MaxFormatBytes || id.Any(char.IsControl) || !ids.Add(id) ||
                    entry[1].ValueKind != JsonValueKind.Number || !entry[1].TryGetInt32(out int size) ||
                    size is <= 0 or > WindowsClipboardSync.MaxContentBytes) return null;
                formats.Add(new ClipboardRawFormat(id, size));
            }
            return formats.ToArray();
        }
        catch (JsonException)
        {
            return null;
        }
    }

    internal static int[]? ReadIndexes(ReadOnlyMemory<byte> metadata)
    {
        if (metadata.Length is 0 or > MaxMetadataBytes) return null;
        try
        {
            using var json = JsonDocument.Parse(metadata);
            if (json.RootElement.ValueKind != JsonValueKind.Array ||
                json.RootElement.GetArrayLength() is 0 or > MaxFormats) return null;
            var indexes = new List<int>();
            int previous = -1;
            foreach (var entry in json.RootElement.EnumerateArray())
            {
                if (entry.ValueKind != JsonValueKind.Number || !entry.TryGetInt32(out int index) ||
                    index <= previous || index >= MaxFormats) return null;
                indexes.Add(index);
                previous = index;
            }
            return indexes.ToArray();
        }
        catch (JsonException)
        {
            return null;
        }
    }

    internal static ClipboardRawSelection? Select(ClipboardRawFormat[] manifest, int[] indexes)
    {
        if (indexes.Length == 0 || indexes[^1] >= manifest.Length) return null;
        ClipboardRawFormat[] formats = Array.ConvertAll(indexes, index => manifest[index]);
        long size = formats.Sum(format => (long)format.Size);
        return size <= WindowsClipboardSync.MaxContentBytes
            ? new ClipboardRawSelection(formats, indexes, (int)size) : null;
    }
}