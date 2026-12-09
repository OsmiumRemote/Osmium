using System.Globalization;
using System.Net.Mime;
using System.Runtime.InteropServices;
using System.Text;
using Windows.Win32;

namespace Osmium.Core.Services;

public static partial class WindowsClipboardHelper
{
    private const uint CfBitmap = 2;
    private const uint CfTiff = 6;
    private static readonly UTF8Encoding RawUtf8 = new(false, true);

    internal static unsafe byte[]? ReadRawClipboardPacket(uint expectedSequence, bool includeImages, long limit, out bool oversized)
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

            var formats = new List<ClipboardRawFormat>();
            var representations = new List<byte[]>();
            int bodySize = 0;
            bool overLimit = false;
            bool tooManyFormats = false;
            var originals = available.Select(item => item.Id).ToHashSet(StringComparer.OrdinalIgnoreCase);
            var aliasesWithIndependentBytes = available.GroupBy(item => item.Id, StringComparer.OrdinalIgnoreCase)
                .Where(group => group.Count() > 1).Select(group => group.Key).ToHashSet(StringComparer.OrdinalIgnoreCase);
            var seen = new HashSet<string>(StringComparer.Ordinal);
            foreach (var (native, id, alias) in available)
            {
                string nativeId = alias != null && aliasesWithIndependentBytes.Contains(id) ? alias : id;
                if (!seen.Add(nativeId)) continue;
                IntPtr data = GetClipboardData(native);
                if (data == IntPtr.Zero) continue;
                nuint length = GlobalSize(data);
                if (length == 0) continue;
                if (length > (nuint)(limit - bodySize))
                {
                    overLimit = true;
                    break;
                }
                IntPtr pointer = GlobalLock(data);
                if (pointer == IntPtr.Zero) continue;
                try
                {
                    var bytes = new ReadOnlySpan<byte>(pointer.ToPointer(), (int)length);
                    if (!AddRepresentation(nativeId, bytes)) break;
                    if (id == ClipboardRaw.WinText && !originals.Contains(ClipboardRaw.PlainText) && !originals.Contains("text/plain"))
                    {
                        var chars = MemoryMarshal.Cast<byte, char>(bytes);
                        int end = chars.IndexOf('\0');
                        if (end > 0)
                        {
                            try
                            {
                                chars = chars[..end];
                                int size = RawUtf8.GetByteCount(chars);
                                if (!CanAdd(size)) break;
                                var text = new byte[size];
                                RawUtf8.GetBytes(chars, text);
                                AddBytes(ClipboardRaw.PlainText, text);
                            }
                            catch (EncoderFallbackException)
                            {
                                // The original Unicode representation is still available.
                            }
                        }
                    }
                    if (id == ClipboardRaw.WinHtml && !originals.Contains(ClipboardRaw.Html) &&
                        !originals.Contains("text/html;charset=utf-8"))
                    {
                        int start = ReadHtmlOffset(bytes, "StartFragment:"u8);
                        int end = ReadHtmlOffset(bytes, "EndFragment:"u8);
                        if (start >= 0 && end > start && end <= bytes.Length &&
                            !AddRepresentation(ClipboardRaw.Html, bytes[start..end])) break;
                    }
                }
                finally
                {
                    GlobalUnlock(data);
                }
            }

            if (GetSequenceNumber() != expectedSequence) return null;
            oversized = overLimit;
            if (overLimit || tooManyFormats || formats.Count == 0) return null;
            byte[] metadata = ClipboardRaw.EncodeManifest(formats);
            if (metadata.Length > ClipboardRaw.MaxMetadataBytes) return null;
            byte[] packet = ClipboardRaw.AllocatePacket(ClipboardSessionIdentity.Stamp(expectedSequence), metadata, bodySize);
            int offset = ClipboardRaw.MinPacketHeaderBytes + metadata.Length;
            foreach (byte[] representation in representations)
            {
                representation.CopyTo(packet, offset);
                offset += representation.Length;
            }
            return packet;

            bool CanAdd(int size)
            {
                if (size > limit - bodySize) overLimit = true;
                tooManyFormats = formats.Count >= ClipboardRaw.MaxFormats;
                return !overLimit && !tooManyFormats;
            }

            bool AddRepresentation(string id, ReadOnlySpan<byte> bytes)
            {
                if (!CanAdd(bytes.Length)) return false;
                AddBytes(id, bytes.ToArray());
                return true;
            }

            void AddBytes(string id, byte[] bytes)
            {
                formats.Add(new ClipboardRawFormat(id, bytes.Length));
                representations.Add(bytes);
                bodySize += bytes.Length;
            }
        }
        finally
        {
            CloseClipboard();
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
        if (CfRemoteClipboard == 0 || !TryOpenClipboardForWrite(out IntPtr owner)) return false;
        var writes = new List<(uint Format, IntPtr Handle)>();
        var usedFormats = new HashSet<uint>();
        try
        {
            if (IsCurrentClipboardCopyLocked(bundle.Stamp.Span))
            {
                duplicate = true;
                return true;
            }
            if (GetSequenceNumber() != expectedSequence) return false;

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