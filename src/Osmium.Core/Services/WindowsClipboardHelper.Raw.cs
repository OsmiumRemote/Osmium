using System.Globalization;
using System.Net.Mime;
using System.Runtime.InteropServices;
using System.Text;
using Windows.Win32;

namespace Osmium.Core.Services;

internal enum ClipboardRawProjection { Native, PlainText, HtmlFragment }

internal sealed record ClipboardRawNativeFormat(uint NativeFormat, ClipboardRawFormat Format, ClipboardRawProjection Projection);
internal sealed record ClipboardRawSource(ClipboardRawNativeFormat[] Entries)
{
    internal ClipboardRawFormat[] Formats { get; } = Array.ConvertAll(Entries, entry => entry.Format);
}

public static partial class WindowsClipboardHelper
{
    private const uint CfBitmap = 2;
    private const uint CfTiff = 6;
    private static readonly UTF8Encoding RawUtf8 = new(false, true);

    internal static ClipboardRawSource? ReadRawClipboard(uint expectedSequence, bool includeImages, out bool oversized)
    {
        oversized = false;
        if (!TryOpenClipboardWithRetry()) return null;
        try
        {
            if (GetSequenceNumber() != expectedSequence || HasFileClipboard() || HasRemoteOrigin()) return null;
            var available = new List<(uint Native, string Id, string? NativeAlias)>();
            for (uint native = EnumerateRawClipboardFormat(0); native != 0; native = EnumerateRawClipboardFormat(native))
            {
                // CF_BITMAP exposes a GDI handle. Both bitmap byte formats can be read from the clipboard.
                if (native == CfBitmap) continue;
                string? nativeName = GetRawFormatName(native);
                string? id = native switch
                {
                    CfUnicodeText => ClipboardRaw.WinText,
                    CfTiff => "image/tiff",
                    CfDib => ClipboardRaw.WinDib,
                    CfDibV5 => ClipboardRaw.WinDibV5,
                    _ when native == CfHtml => ClipboardRaw.WinHtml,
                    _ => nativeName switch
                    {
                        "PNG" => "image/png",
                        "JFIF" => "image/jpeg",
                        "GIF" => "image/gif",
                        "TIFF" => "image/tiff",
                        "Rich Text Format" => "text/rtf",
                        _ when nativeName != null && IsSafeRawMime(nativeName) => nativeName,
                        _ => null
                    }
                };
                if (id != null && (includeImages || !ClipboardRaw.IsImage(id)))
                {
                    string? alias = native == CfTiff ? ClipboardRaw.WinTiff :
                        nativeName != null && id != nativeName && !id.StartsWith("win32:", StringComparison.Ordinal)
                            ? $"win32:{nativeName}" : null;
                    available.Add((native, id, alias));
                }
            }

            var entries = new List<ClipboardRawNativeFormat>();
            bool incomplete = false;
            bool representationTooLarge = false;
            var originals = available.Select(item => item.Id).ToHashSet(StringComparer.OrdinalIgnoreCase);
            var aliasesWithIndependentBytes = available.GroupBy(item => item.Id, StringComparer.OrdinalIgnoreCase)
                .Where(group => group.Count() > 1).Select(group => group.Key).ToHashSet(StringComparer.OrdinalIgnoreCase);
            var seen = new HashSet<string>(StringComparer.Ordinal);
            foreach (var (native, id, alias) in available)
            {
                // A Windows alias can contain different bytes from an independently declared MIME representation.
                string nativeId = alias != null && aliasesWithIndependentBytes.Contains(id) ? alias : id;
                AddRawEntry(native, nativeId, ClipboardRawProjection.Native);
                if (id == ClipboardRaw.WinText && !originals.Contains(ClipboardRaw.PlainText) && !originals.Contains("text/plain"))
                    AddRawEntry(native, ClipboardRaw.PlainText, ClipboardRawProjection.PlainText);
                if (id == ClipboardRaw.WinHtml && !originals.Contains(ClipboardRaw.Html) && !originals.Contains("text/html;charset=utf-8"))
                    AddRawEntry(native, ClipboardRaw.Html, ClipboardRawProjection.HtmlFragment);
            }
            oversized = representationTooLarge && GetSequenceNumber() == expectedSequence;
            return incomplete || entries.Count == 0 || GetSequenceNumber() != expectedSequence
                ? null : new ClipboardRawSource(entries.ToArray());

            void AddRawEntry(uint native, string id, ClipboardRawProjection projection)
            {
                if (incomplete || !seen.Add(id)) return;
                if (TryGetRawValue(native, projection, [], out int size))
                {
                    if (entries.Count == ClipboardRaw.MaxFormats)
                        incomplete = true;
                    else
                        entries.Add(new ClipboardRawNativeFormat(native, new ClipboardRawFormat(id, size), projection));
                }
                else if (size > WindowsClipboardSync.MaxContentBytes)
                    incomplete = representationTooLarge = true;
            }
        }
        finally
        {
            CloseClipboard();
        }
    }

    internal static byte[]? ReadRawClipboardPacket(ClipboardRawSource source, byte[] metadata, int bodySize,
        uint expectedSequence)
    {
        if (!TryOpenClipboardWithRetry()) return null;
        try
        {
            if (HasFileClipboard() || HasRemoteOrigin() || GetSequenceNumber() != expectedSequence) return null;
            byte[] packet = ClipboardRaw.AllocatePacket(ClipboardSessionIdentity.Stamp(expectedSequence), metadata, bodySize);
            int offset = ClipboardRaw.MinPacketHeaderBytes + metadata.Length;
            foreach (var entry in source.Entries)
            {
                if (!TryGetRawValue(entry.NativeFormat, entry.Projection, packet.AsSpan(offset, entry.Format.Size), out _))
                    return null;
                offset += entry.Format.Size;
            }
            return GetSequenceNumber() == expectedSequence ? packet : null;
        }
        finally
        {
            CloseClipboard();
        }
    }

    private static unsafe bool TryGetRawValue(uint format, ClipboardRawProjection projection,
        Span<byte> destination, out int size)
    {
        size = 0;
        IntPtr data = GetClipboardData(format);
        if (data == IntPtr.Zero) return false;
        nuint length = GlobalSize(data);
        if (length == 0) return false;
        if (length > WindowsClipboardSync.MaxContentBytes)
        {
            size = WindowsClipboardSync.MaxContentBytes + 1;
            return false;
        }
        IntPtr pointer = GlobalLock(data);
        if (pointer == IntPtr.Zero) return false;
        try
        {
            ReadOnlySpan<byte> bytes = new(pointer.ToPointer(), (int)length);
            if (projection == ClipboardRawProjection.PlainText)
            {
                var chars = MemoryMarshal.Cast<byte, char>(bytes);
                int end = chars.IndexOf('\0');
                if (end < 0) return false;
                chars = chars[..end];
                size = RawUtf8.GetByteCount(chars);
                if (size is <= 0 or > WindowsClipboardSync.MaxContentBytes) return false;
                return destination.IsEmpty || destination.Length == size && RawUtf8.GetBytes(chars, destination) == size;
            }

            if (projection == ClipboardRawProjection.HtmlFragment)
            {
                int start = ReadHtmlOffset(bytes, "StartFragment:"u8);
                int end = ReadHtmlOffset(bytes, "EndFragment:"u8);
                if (start < 0 || end <= start || end > bytes.Length) return false;
                bytes = bytes[start..end];
            }
            size = bytes.Length;
            if (destination.IsEmpty) return true;
            if (destination.Length != size) return false;
            bytes.CopyTo(destination);
            return true;
        }
        catch (EncoderFallbackException)
        {
            return false;
        }
        finally
        {
            GlobalUnlock(data);
        }
    }

    private static bool IsSafeRawMime(string id)
    {
        if (id.Length is 0 or > ClipboardRaw.MaxFormatBytes || id.Any(char.IsControl) ||
            Encoding.UTF8.GetByteCount(id) > ClipboardRaw.MaxFormatBytes || !id.Contains('/')) return false;
        try
        {
            string mediaType = new ContentType(id).MediaType.ToLowerInvariant();
            return !mediaType.StartsWith("application/x-osmium-", StringComparison.Ordinal) && mediaType is not
                ("text/uri-list" or "text/x-moz-url" or "text/x-moz-url-data" or "application/x-qt-windows-mime" or
                 "application/x-gnome-copied-files" or
                 "application/x-kde-cutselection" or "application/x-kde4-urilist" or "application/x-moz-file" or
                 "application/x-java-file-list" or "application/vnd.portal.filetransfer" or "application/vnd.portal.files" or
                 "application/x-file-promise" or "application/x-file-list" or "application/x-ole-object" or
                 "application/x-windows-file-drop");
        }
        catch (FormatException)
        {
            return false;
        }
    }

    private static uint EnumerateRawClipboardFormat(uint previous) => PInvoke.EnumClipboardFormats(previous);

    private static unsafe string? GetRawFormatName(uint format)
    {
        if (format < 0xC000) return null;
        Span<char> buffer = stackalloc char[256];
        fixed (char* pointer = buffer)
        {
            int count = PInvoke.GetClipboardFormatNameW(format, new Windows.Win32.Foundation.PWSTR(pointer), buffer.Length);
            return count > 0 ? new string(buffer[..count]) : null;
        }
    }

    private static uint ResolveRawClipboardFormat(string id) => id switch
    {
        ClipboardRaw.WinText => CfUnicodeText,
        ClipboardRaw.WinHtml => CfHtml,
        ClipboardRaw.WinDib => CfDib,
        ClipboardRaw.WinDibV5 => CfDibV5,
        ClipboardRaw.WinPng => CfPng,
        ClipboardRaw.WinJpeg => RegisterClipboardFormatW("JFIF"),
        ClipboardRaw.WinGif => RegisterClipboardFormatW("GIF"),
        ClipboardRaw.WinTiff => CfTiff,
        ClipboardRaw.WinNamedTiff => RegisterClipboardFormatW("TIFF"),
        ClipboardRaw.WinRtf => RegisterClipboardFormatW("Rich Text Format"),
        _ when IsSafeRawMime(id) => RegisterClipboardFormatW(id),
        _ => 0
    };

    internal static bool WriteRawClipboard(ClipboardRawBundle bundle, uint expectedSequence, bool includeImages,
        Action<uint> onWritten, out bool duplicate)
    {
        duplicate = false;
        if (CfRemoteClipboard == 0) return false;
        var writes = new List<(uint Format, IntPtr Handle)>();
        var usedFormats = new HashSet<uint>();
        try
        {
            ReadOnlyMemory<byte> portableText = default;
            ReadOnlyMemory<byte> portableHtml = default;
            var compatibleAliases = new List<(string Mime, ReadOnlyMemory<byte> Bytes)>();
            int offset = 0;
            foreach (var entry in bundle.Formats)
            {
                var representation = bundle.Body.Slice(offset, entry.Size);
                offset += entry.Size;
                if ((!includeImages && ClipboardRaw.IsImage(entry.Id)) || !IsValidRawNativeBytes(entry.Id, representation.Span))
                    continue;
                uint format = ResolveRawClipboardFormat(entry.Id);
                if (format == 0 || usedFormats.Contains(format)) continue;
                if (!Prepare(format, representation.Span)) return false;

                compatibleAliases.Add((entry.Id, representation));
                if (portableText.IsEmpty && entry.Id is ClipboardRaw.PlainText or "text/plain")
                    portableText = representation;
                if (portableHtml.IsEmpty && entry.Id is ClipboardRaw.Html or "text/html;charset=utf-8")
                    portableHtml = representation;
            }
            if (writes.Count == 0) return false;
            foreach (var (mime, bytes) in compatibleAliases)
                if (!PrepareCompatibleAliases(mime, bytes.Span)) return false;
            if (!portableText.IsEmpty && !usedFormats.Contains(CfUnicodeText))
            {
                try
                {
                    byte[] unicode = Encoding.Unicode.GetBytes(RawUtf8.GetString(portableText.Span) + "\0");
                    if (!Prepare(CfUnicodeText, unicode)) return false;
                }
                catch (DecoderFallbackException)
                {
                    // The registered MIME representation still contains the original bytes.
                }
            }
            if (!portableHtml.IsEmpty && CfHtml != 0 && !usedFormats.Contains(CfHtml) &&
                !Prepare(CfHtml, BuildRawCfHtml(portableHtml.Span))) return false;
            if (!Prepare(CfRemoteClipboard, bundle.Stamp.Span)) return false;
            if (!TryOpenClipboardForWrite(out IntPtr owner)) return false;
            try
            {
                if (GetSequenceNumber() != expectedSequence) return false;
                if (IsCurrentClipboardCopyLocked(bundle.Stamp.Span))
                {
                    duplicate = true;
                    return true;
                }
                if (!EmptyClipboard()) return false;
                // Install the origin tag before any content so listeners never relay a partial remote write.
                if (!Set(writes.Count - 1)) return false;
                for (int index = 0; index < writes.Count - 1; index++)
                    if (!Set(index))
                    {
                        EmptyClipboard();
                        return false;
                    }
                onWritten(GetSequenceNumber());
                return true;
            }
            finally
            {
                CloseClipboard();
                DestroyWindow(owner);
            }
        }
        finally
        {
            foreach (var (_, handle) in writes)
                if (handle != IntPtr.Zero) GlobalFree(handle);
        }

        bool PrepareCompatibleAliases(string mime, ReadOnlySpan<byte> bytes) => mime.ToLowerInvariant() switch
        {
            "image/png" => PrepareAlias(CfPng, bytes),
            "image/jpeg" => PrepareAlias(RegisterClipboardFormatW("JFIF"), bytes),
            "image/gif" => PrepareAlias(RegisterClipboardFormatW("GIF"), bytes),
            "image/tiff" => PrepareAlias(CfTiff, bytes) && PrepareAlias(RegisterClipboardFormatW("TIFF"), bytes),
            "text/rtf" => PrepareAlias(RegisterClipboardFormatW("Rich Text Format"), bytes),
            _ => true
        };

        bool PrepareAlias(uint alias, ReadOnlySpan<byte> bytes) =>
            alias == 0 || usedFormats.Contains(alias) || Prepare(alias, bytes);

        bool Prepare(uint format, ReadOnlySpan<byte> bytes)
        {
            if (!usedFormats.Add(format)) return false;
            IntPtr handle = AllocateClipboardData(bytes);
            if (handle == IntPtr.Zero) return false;
            writes.Add((format, handle));
            return true;
        }

        bool Set(int index)
        {
            var (format, handle) = writes[index];
            if (SetClipboardData(format, handle) == IntPtr.Zero) return false;
            writes[index] = (format, IntPtr.Zero);
            return true;
        }
    }

    internal static bool IsCurrentClipboardCopy(ReadOnlySpan<byte> stamp)
    {
        if (!TryOpenClipboardWithRetry()) return false;
        try { return IsCurrentClipboardCopyLocked(stamp); }
        finally { CloseClipboard(); }
    }

    private static bool IsCurrentClipboardCopyLocked(ReadOnlySpan<byte> stamp) =>
        stamp.Length == ClipboardRaw.StampBytes &&
        TryReadFormatLocked(CfRemoteClipboard, ClipboardRaw.StampBytes, out var marker) &&
        marker.Length == ClipboardRaw.StampBytes && marker.AsSpan(sizeof(ulong)).SequenceEqual(stamp[sizeof(ulong)..]);

    internal static void ClearRemoteClipboard(Guid source, uint expectedSequence)
    {
        if (!HasRemoteOrigin() || !TryOpenClipboardForWrite(out IntPtr owner)) return;
        try
        {
            if (GetSequenceNumber() == expectedSequence &&
                TryReadFormatLocked(CfRemoteClipboard, ClipboardRaw.StampBytes, out var marker) &&
                ClipboardSessionIdentity.IsFrom(marker, source))
                EmptyClipboard();
        }
        finally
        {
            CloseClipboard();
            DestroyWindow(owner);
        }
    }

    private static bool IsValidRawNativeBytes(string id, ReadOnlySpan<byte> bytes) => id switch
    {
        ClipboardRaw.WinText => (bytes.Length & 1) == 0 && MemoryMarshal.Cast<byte, char>(bytes).Contains('\0'),
        ClipboardRaw.WinDib => bytes.Length >= 40,
        ClipboardRaw.WinDibV5 => bytes.Length >= 124,
        _ => !bytes.IsEmpty
    };

    private static byte[] BuildRawCfHtml(ReadOnlySpan<byte> fragment)
    {
        const string header = "Version:1.0\r\nStartHTML:{0:D10}\r\nEndHTML:{1:D10}\r\nStartFragment:{2:D10}\r\nEndFragment:{3:D10}\r\n";
        ReadOnlySpan<byte> prefix = "<html><body><!--StartFragment-->"u8;
        ReadOnlySpan<byte> suffix = "<!--EndFragment--></body></html>"u8;
        int startHtml = string.Format(CultureInfo.InvariantCulture, header, 0, 0, 0, 0).Length;
        int startFragment = startHtml + prefix.Length;
        int endFragment = startFragment + fragment.Length;
        var result = new byte[endFragment + suffix.Length + 1];
        var formatted = string.Format(CultureInfo.InvariantCulture, header, startHtml, result.Length - 1, startFragment, endFragment);
        Encoding.ASCII.GetBytes(formatted, result);
        prefix.CopyTo(result.AsSpan(startHtml));
        fragment.CopyTo(result.AsSpan(startFragment));
        suffix.CopyTo(result.AsSpan(endFragment));
        return result;
    }
}