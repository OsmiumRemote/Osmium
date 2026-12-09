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

    internal static ClipboardRawSource? ReadRawClipboard(uint expectedSequence, bool includeImages)
    {
        if (!TryOpenClipboardWithRetry()) return null;
        try
        {
            if (GetSequenceNumber() != expectedSequence || HasFileClipboard() || HasRemoteOrigin()) return null;
            var available = new List<(uint Native, string Id, bool IsAlias)>();
            // Clipboard enumeration also includes on-demand bitmap conversions. Keep the first bitmap entry.
            bool sawBitmapGroup = false;
            for (uint native = EnumerateRawClipboardFormat(0); native != 0; native = EnumerateRawClipboardFormat(native))
            {
                if (native is CfBitmap or CfDib or CfDibV5)
                {
                    if (sawBitmapGroup) continue;
                    sawBitmapGroup = true;
                }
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
                    bool alias = native == CfTiff || nativeName != null && id != nativeName &&
                        !id.StartsWith("win32:", StringComparison.Ordinal);
                    available.Add((native, id, alias));
                }
            }

            var entries = new List<ClipboardRawNativeFormat>();
            var originals = available.Where(item => !item.IsAlias).Select(item => item.Id).ToHashSet(StringComparer.Ordinal);
            var seen = new HashSet<string>(StringComparer.Ordinal);
            foreach (var (native, id, isAlias) in available)
            {
                if (isAlias && originals.Contains(id)) continue;
                AddRawEntry(native, id, ClipboardRawProjection.Native);
                if (id == ClipboardRaw.WinText && !originals.Contains(ClipboardRaw.PlainText) && !originals.Contains("text/plain"))
                    AddRawEntry(native, ClipboardRaw.PlainText, ClipboardRawProjection.PlainText);
                if (id == ClipboardRaw.WinHtml && !originals.Contains(ClipboardRaw.Html) && !originals.Contains("text/html;charset=utf-8"))
                    AddRawEntry(native, ClipboardRaw.Html, ClipboardRawProjection.HtmlFragment);
            }
            return entries.Count == 0 || GetSequenceNumber() != expectedSequence
                ? null : new ClipboardRawSource(entries.ToArray());

            void AddRawEntry(uint native, string id, ClipboardRawProjection projection)
            {
                if (entries.Count == ClipboardRaw.MaxFormats || !seen.Add(id)) return;
                if (TryGetRawValue(native, projection, [], out int size))
                    entries.Add(new ClipboardRawNativeFormat(native, new ClipboardRawFormat(id, size), projection));
            }
        }
        finally
        {
            CloseClipboard();
        }
    }

    internal static byte[]? ReadRawClipboardBody(ClipboardRawSource source, ClipboardRawSelection selection,
        uint expectedSequence)
    {
        if (!TryOpenClipboardWithRetry()) return null;
        try
        {
            if (HasFileClipboard() || HasRemoteOrigin() || GetSequenceNumber() != expectedSequence) return null;
            var body = new byte[selection.Size];
            int offset = 0;
            foreach (int index in selection.Indexes)
            {
                var entry = source.Entries[index];
                if (!TryGetRawValue(entry.NativeFormat, entry.Projection, body.AsSpan(offset, entry.Format.Size), out _))
                    return null;
                offset += entry.Format.Size;
            }
            return GetSequenceNumber() == expectedSequence ? body : null;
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
        if (length == 0 || length > WindowsClipboardSync.MaxContentBytes) return false;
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

    internal static bool SupportsRawClipboardFormat(string id, bool includeImages) =>
        (includeImages || !ClipboardRaw.IsImage(id)) &&
        (id is ClipboardRaw.WinText or ClipboardRaw.WinDib or ClipboardRaw.WinDibV5 ||
         id == ClipboardRaw.WinHtml && CfHtml != 0 || IsSafeRawMime(id));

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
        "image/png" => CfPng,
        "image/jpeg" => RegisterClipboardFormatW("JFIF"),
        "image/gif" => RegisterClipboardFormatW("GIF"),
        "image/tiff" => CfTiff,
        "text/rtf" => RegisterClipboardFormatW("Rich Text Format"),
        _ when IsSafeRawMime(id) => RegisterClipboardFormatW(id),
        _ => 0
    };

    internal static bool WriteRawClipboard(ClipboardRawSelection selection, byte[] body, uint expectedSequence,
        Action<uint> onWritten)
    {
        if (body.Length != selection.Size || CfRemoteClipboard == 0) return false;
        var writes = new List<(uint Format, IntPtr Handle)>();
        var usedFormats = new HashSet<uint>();
        try
        {
            bool hasWinText = selection.Formats.Any(format => format.Id == ClipboardRaw.WinText);
            bool hasWinHtml = selection.Formats.Any(format => format.Id == ClipboardRaw.WinHtml);
            int offset = 0;
            foreach (var entry in selection.Formats)
            {
                var bytes = body.AsSpan(offset, entry.Size);
                offset += entry.Size;
                uint format = ResolveRawClipboardFormat(entry.Id);
                if (format == 0 || !IsValidRawNativeBytes(entry.Id, bytes) || !Prepare(format, bytes)) return false;
                if (entry.Id is "image/png" or "image/jpeg" or "image/gif" or "image/tiff" or "text/rtf")
                {
                    uint exact = RegisterClipboardFormatW(entry.Id);
                    if (exact == 0 || exact != format && !Prepare(exact, bytes)) return false;
                    if (entry.Id == "image/tiff")
                    {
                        uint namedTiff = RegisterClipboardFormatW("TIFF");
                        if (namedTiff == 0 || !Prepare(namedTiff, bytes)) return false;
                    }
                }
                if (!hasWinText && entry.Id is ClipboardRaw.PlainText or "text/plain")
                {
                    byte[] unicode = Encoding.Unicode.GetBytes(RawUtf8.GetString(bytes) + "\0");
                    if (!Prepare(CfUnicodeText, unicode)) return false;
                    hasWinText = true;
                }
                if (!hasWinHtml && CfHtml != 0 && entry.Id is ClipboardRaw.Html or "text/html;charset=utf-8")
                {
                    if (!Prepare(CfHtml, BuildRawCfHtml(bytes))) return false;
                    hasWinHtml = true;
                }
            }
            if (!Prepare(CfRemoteClipboard, [1])) return false;
            if (!TryOpenClipboardForWrite(out IntPtr owner)) return false;
            try
            {
                if (GetSequenceNumber() != expectedSequence || !EmptyClipboard()) return false;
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
        catch (DecoderFallbackException)
        {
            return false;
        }
        finally
        {
            foreach (var (_, handle) in writes)
                if (handle != IntPtr.Zero) GlobalFree(handle);
        }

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