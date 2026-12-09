using System.Buffers.Binary;
using System.Text;
using System.Text.Json;

namespace Osmium.Core.Services;

internal sealed record ClipboardRawFormat(string Id, int Size);

internal sealed record ClipboardRawBundle(ReadOnlyMemory<byte> Stamp, ClipboardRawFormat[] Formats, ReadOnlyMemory<byte> Body);

internal static class ClipboardRaw
{
    internal const int MaxFormats = 64;
    internal const int MaxFormatBytes = 255;
    internal const int MaxMetadataBytes = 32 * 1024;
    internal const int StampBytes = 32;
    internal const int LengthFieldBytes = sizeof(uint);
    internal const int MinPacketHeaderBytes = StampBytes + LengthFieldBytes;
    internal const int MaxPacketHeaderBytes = MinPacketHeaderBytes + MaxMetadataBytes;
    internal const int MaxPacketBytes = MaxPacketHeaderBytes + WindowsClipboardSync.MaxContentBytes;
    internal const string PlainText = "text/plain;charset=utf-8";
    internal const string Html = "text/html";
    internal const string WinText = "win32:CF_UNICODETEXT";
    internal const string WinHtml = "win32:CF_HTML";
    internal const string WinDib = "win32:CF_DIB";
    internal const string WinDibV5 = "win32:CF_DIBV5";
    internal const string WinPng = "win32:PNG";
    internal const string WinJpeg = "win32:JFIF";
    internal const string WinGif = "win32:GIF";
    internal const string WinNamedTiff = "win32:TIFF";
    internal const string WinTiff = "win32:CF_TIFF";
    internal const string WinRtf = "win32:Rich Text Format";

    internal static bool IsImage(string id)
    {
        int slash = id.IndexOf('/');
        return id is WinDib or WinDibV5 or WinPng or WinJpeg or WinGif or WinNamedTiff or WinTiff || slash >= 0 &&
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

    internal static int? GetBodySize(ClipboardRawFormat[] formats)
    {
        long size = formats.Sum(format => (long)format.Size);
        return size is > 0 and <= WindowsClipboardSync.MaxContentBytes ? (int)size : null;
    }

    internal static byte[] AllocatePacket(ReadOnlySpan<byte> stamp, byte[] metadata, int bodySize)
    {
        var packet = new byte[MinPacketHeaderBytes + metadata.Length + bodySize];
        stamp.CopyTo(packet);
        BinaryPrimitives.WriteUInt32LittleEndian(packet.AsSpan(StampBytes), (uint)metadata.Length);
        metadata.CopyTo(packet, MinPacketHeaderBytes);
        return packet;
    }

    internal static ClipboardRawBundle? ReadPacket(byte[] packet)
    {
        if (packet.Length is <= MinPacketHeaderBytes or > MaxPacketBytes) return null;
        uint metadataLength = BinaryPrimitives.ReadUInt32LittleEndian(packet.AsSpan(StampBytes));
        if (metadataLength is 0 or > MaxMetadataBytes || metadataLength > packet.Length - MinPacketHeaderBytes)
            return null;
        int headerLength = MinPacketHeaderBytes + (int)metadataLength;
        if (ReadManifest(packet.AsMemory(MinPacketHeaderBytes, (int)metadataLength)) is not { } formats ||
            GetBodySize(formats) != packet.Length - headerLength) return null;
        return new ClipboardRawBundle(packet.AsMemory(0, StampBytes), formats, packet.AsMemory(headerLength));
    }
}