using System.Buffers.Binary;
using System.Buffers.Text;
using System.Globalization;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text;
using Windows.Graphics.Imaging;
using Windows.Storage.Streams;
using Windows.Win32;
using Windows.Win32.Foundation;
using Windows.Win32.System.Memory;
using Windows.Win32.UI.Shell;
using Windows.Win32.UI.WindowsAndMessaging;

namespace Osmium.Core.Services;

public static class WindowsClipboardHelper
{
    private const uint CfDib = 8;
    private const uint CfUnicodeText = 13;
    private const uint CfHDrop = 15;
    private const uint CfDibV5 = 17;
    private const uint GmemMoveable = 0x0002;
    private const uint GmemZeroInit = 0x0040;
    private const uint DropEffectCopy = 1;

    private static readonly uint CfPreferredDropEffect = RegisterClipboardFormatW("Preferred DropEffect");
    private static readonly SemaphoreSlim ClipboardAccess = new(1, 1);
    private static readonly uint CfRemoteClipboard = RegisterClipboardFormatW("Osmium Remote Clipboard");
    private static readonly uint CfHtml = RegisterClipboardFormatW("HTML Format");
    private static readonly uint CfPng = RegisterClipboardFormatW("PNG");
    private static readonly uint CfFileGroupDescriptor = RegisterClipboardFormatW("FileGroupDescriptorW");
    private static readonly uint CfOsmiumFileOffer = RegisterClipboardFormatW("Osmium File Clipboard Offer");

    public static string StagingRootDir
    {
        get;
    } = Path.Combine(Path.GetTempPath(), "OsmiumFileTransfer");

    public static uint GetSequenceNumber() => PInvoke.GetClipboardSequenceNumber();

    public static bool HasDropFiles() => IsClipboardFormatAvailable(CfHDrop);

    internal static bool HasFileClipboard() => HasDropFiles() ||
        CfFileGroupDescriptor != 0 && IsClipboardFormatAvailable(CfFileGroupDescriptor);

    public static bool HasUnicodeText() => IsClipboardFormatAvailable(CfUnicodeText);

    public static bool HasDibImage() =>
        IsClipboardFormatAvailable(CfDib) ||
        IsClipboardFormatAvailable(CfDibV5) ||
        (CfPng != 0 && IsClipboardFormatAvailable(CfPng));

    internal static bool HasHtml() => CfHtml != 0 && IsClipboardFormatAvailable(CfHtml);

    internal static bool HasRemoteOrigin() =>
        (CfRemoteClipboard != 0 && IsClipboardFormatAvailable(CfRemoteClipboard)) ||
        (CfOsmiumFileOffer != 0 && IsClipboardFormatAvailable(CfOsmiumFileOffer));

    public static void CleanupOldStagingDirs(TimeSpan maxAge)
    {
        try
        {
            if (!Directory.Exists(StagingRootDir)) return;
            DateTime cutoff = DateTime.UtcNow - maxAge;
            foreach (string roleDir in Directory.EnumerateDirectories(StagingRootDir))
            {
                foreach (string batchDir in Directory.EnumerateDirectories(roleDir))
                {
                    try
                    {
                        var info = new DirectoryInfo(batchDir);
                        if (info.LastWriteTimeUtc < cutoff)
                        {
                            info.Delete(recursive: true);
                        }
                    }
                    catch
                    {
                    }
                }
            }
        }
        catch
        {
        }
    }

    public static long ClearAllStagingCache()
    {
        long freedBytes = 0;
        try
        {
            if (!Directory.Exists(StagingRootDir)) return 0;
            foreach (string file in Directory.EnumerateFiles(StagingRootDir, "*", SearchOption.AllDirectories))
            {
                try
                {
                    freedBytes += new FileInfo(file).Length;
                }
                catch
                {
                }
            }

            foreach (string entry in Directory.EnumerateFileSystemEntries(StagingRootDir))
            {
                try
                {
                    if (Directory.Exists(entry))
                        Directory.Delete(entry, recursive: true);
                    else if (File.Exists(entry))
                        File.Delete(entry);
                }
                catch
                {
                }
            }
        }
        catch
        {
        }

        return freedBytes;
    }

    public static bool TryReadText(out string text, int maxBytes = int.MaxValue)
    {
        text = string.Empty;
        if (!IsClipboardFormatAvailable(CfUnicodeText)) return false;
        if (!TryOpenClipboardWithRetry()) return false;
        try
        {
            IntPtr hData = GetClipboardData(CfUnicodeText);
            if (hData == IntPtr.Zero) return false;
            nuint byteCount = GlobalSize(hData);
            if (byteCount < sizeof(char) || byteCount > (nuint)maxBytes) return false;
            IntPtr ptr = GlobalLock(hData);
            if (ptr == IntPtr.Zero) return false;
            try
            {
                unsafe
                {
                    var chars = new ReadOnlySpan<char>(ptr.ToPointer(), (int)byteCount / sizeof(char));
                    int terminator = chars.IndexOf('\0');
                    if (terminator < 0) return false;
                    text = new string(chars[..terminator]);
                }
                return true;
            }
            finally
            {
                GlobalUnlock(hData);
            }
        }
        catch
        {
            return false;
        }
        finally
        {
            CloseClipboard();
        }
    }

    internal static bool TryReadHtml(int maxBytes, out string html)
    {
        html = string.Empty;
        if (!TryOpenClipboardWithRetry()) return false;
        try
        {
            if (!TryReadFormatLocked(CfHtml, maxBytes, out byte[] bytes)) return false;
            int start = ReadHtmlOffset(bytes, "StartFragment:"u8);
            int end = ReadHtmlOffset(bytes, "EndFragment:"u8);
            if (start < 0 || end <= start || end > bytes.Length) return false;
            html = Encoding.UTF8.GetString(bytes, start, end - start);
            return true;
        }
        finally
        {
            CloseClipboard();
        }
    }

    private static int ReadHtmlOffset(ReadOnlySpan<byte> data, ReadOnlySpan<byte> label)
    {
        int field = data[..Math.Min(data.Length, 1024)].IndexOf(label);
        if (field < 0) return -1;
        return Utf8Parser.TryParse(data[(field + label.Length)..], out int offset, out _) ? offset : -1;
    }

    public static bool TrySetHtml(string plain, string html, Action<uint>? onBeforeClose = null,
        uint? expectedSequence = null, bool resolveStale = false)
    {
        if (CfHtml == 0) return TrySetText(plain, onBeforeClose, expectedSequence, resolveStale);
        const string prefix = "<html><body><!--StartFragment-->";
        const string suffix = "<!--EndFragment--></body></html>";
        const string header = "Version:1.0\r\nStartHTML:{0:D10}\r\nEndHTML:{1:D10}\r\nStartFragment:{2:D10}\r\nEndFragment:{3:D10}\r\n";
        int startHtml = string.Format(CultureInfo.InvariantCulture, header, 0, 0, 0, 0).Length;
        int startFragment = startHtml + prefix.Length;
        int endFragment = startFragment + Encoding.UTF8.GetByteCount(html);
        string formatted = string.Format(CultureInfo.InvariantCulture, header,
            startHtml, endFragment + suffix.Length, startFragment, endFragment);
        return SetClipboardFormats(CfUnicodeText, Encoding.Unicode.GetBytes(plain + "\0"), onBeforeClose,
            expectedSequence, CfHtml, Encoding.UTF8.GetBytes(formatted + prefix + html + suffix + "\0"),
            requireExtra: true, resolveStale: resolveStale).HasValue;
    }

    public static bool TrySetText(string text, Action<uint>? onBeforeClose = null, uint? expectedSequence = null,
        bool resolveStale = false)
    {
        byte[] bytes = Encoding.Unicode.GetBytes((text ?? string.Empty) + "\0");
        return SetClipboardFormats(CfUnicodeText, bytes, onBeforeClose, expectedSequence, resolveStale: resolveStale).HasValue;
    }

    public static bool TryReadDib(int maxRawBytes, out byte[] dibBytes)
    {
        dibBytes = [];
        int cap = Math.Max(1024, maxRawBytes);
        byte[]? pngBytes = null;

        if (!HasDibImage()) return false;
        if (!TryOpenClipboardWithRetry()) return false;
        try
        {
            if (TryReadFormatLocked(CfDib, cap, out byte[] raw) && raw.Length >= 40)
            {
                dibBytes = raw;
                return true;
            }

            if (TryReadFormatLocked(CfDibV5, cap, out raw) && raw.Length >= 40)
            {
                dibBytes = raw;
                return true;
            }

            if (CfPng != 0 && TryReadFormatLocked(CfPng, cap, out raw) && raw.Length >= 8)
            {
                pngBytes = raw;
            }
        }
        catch
        {
            return false;
        }
        finally
        {
            CloseClipboard();
        }

        return pngBytes != null && TryConvertPngToDib(pngBytes, cap, out dibBytes);
    }

    public static bool TrySetDib(byte[] dibBytes, Action<uint>? onBeforeClose = null, uint? expectedSequence = null,
        bool resolveStale = false)
    {
        if (dibBytes == null || dibBytes.Length < 40) return false;

        uint headerSize = BinaryPrimitives.ReadUInt32LittleEndian(dibBytes);
        uint primaryDibFormat = headerSize == 124 ? CfDibV5 : CfDib;

        TryConvertDibToPng(dibBytes, out byte[]? pngBytes);
        return SetClipboardFormats(primaryDibFormat, dibBytes, onBeforeClose, expectedSequence, CfPng, pngBytes,
            resolveStale: resolveStale).HasValue;
    }

    private static bool TryReadFormatLocked(uint format, int maxBytes, out byte[] data)
    {
        data = [];
        if (!IsClipboardFormatAvailable(format)) return false;
        IntPtr hData = GetClipboardData(format);
        if (hData == IntPtr.Zero) return false;

        nuint size = GlobalSize(hData);
        if (size == 0 || size > (nuint)maxBytes) return false;

        IntPtr ptr = GlobalLock(hData);
        if (ptr == IntPtr.Zero) return false;
        try
        {
            data = new byte[(int)size];
            Marshal.Copy(ptr, data, 0, data.Length);
            return true;
        }
        finally
        {
            GlobalUnlock(hData);
        }
    }

    private static IntPtr AllocateClipboardData(byte[] data)
    {
        IntPtr hGlobal = GlobalAlloc(GmemMoveable | GmemZeroInit, (UIntPtr)data.Length);
        if (hGlobal == IntPtr.Zero) return IntPtr.Zero;

        IntPtr ptr = GlobalLock(hGlobal);
        if (ptr == IntPtr.Zero)
        {
            GlobalFree(hGlobal);
            return IntPtr.Zero;
        }

        bool copied = false;
        try
        {
            Marshal.Copy(data, 0, ptr, data.Length);
            copied = true;
            return hGlobal;
        }
        finally
        {
            GlobalUnlock(hGlobal);
            if (!copied) GlobalFree(hGlobal);
        }
    }

    private static uint? SetClipboardFormats(uint format, byte[] data, Action<uint>? onBeforeClose,
        uint? expectedSequence, uint extraFormat = 0, byte[]? extraData = null,
        bool requireExtra = false, bool resolveStale = false)
    {
        IntPtr primary = IntPtr.Zero;
        IntPtr extra = IntPtr.Zero;
        IntPtr origin = IntPtr.Zero;
        try
        {
            primary = AllocateClipboardData(data);
            if (primary == IntPtr.Zero) return null;
            if (extraFormat != 0 && extraData is { Length: > 0 })
                extra = AllocateClipboardData(extraData);
            if (requireExtra && extra == IntPtr.Zero) return null;
            if (format != CfOsmiumFileOffer)
            {
                if (CfRemoteClipboard == 0 || (origin = AllocateClipboardData([1])) == IntPtr.Zero) return null;
            }

            if (!TryOpenClipboardForWrite(out IntPtr owner)) return null;
            try
            {
                if (expectedSequence is uint expected && GetSequenceNumber() != expected)
                    return resolveStale ? expected : null;
                if (!EmptyClipboard()) return null;
                if (origin != IntPtr.Zero)
                {
                    if (SetClipboardData(CfRemoteClipboard, origin) == IntPtr.Zero) return null;
                    origin = IntPtr.Zero;
                }
                if (SetClipboardData(format, primary) == IntPtr.Zero) return null;
                primary = IntPtr.Zero;
                if (extra != IntPtr.Zero && SetClipboardData(extraFormat, extra) != IntPtr.Zero)
                    extra = IntPtr.Zero;
                if (requireExtra && extra != IntPtr.Zero) return null;

                uint sequence = GetSequenceNumber();
                onBeforeClose?.Invoke(sequence);
                return sequence;
            }
            finally
            {
                CloseClipboard();
                DestroyWindow(owner);
            }
        }
        catch
        {
            return null;
        }
        finally
        {
            if (primary != IntPtr.Zero) GlobalFree(primary);
            if (extra != IntPtr.Zero) GlobalFree(extra);
            if (origin != IntPtr.Zero) GlobalFree(origin);
        }
    }

    public static byte[]? BuildBmpFromDib(byte[] dibBytes)
    {
        if (dibBytes == null || dibBytes.Length < 40) return null;
        uint header = BinaryPrimitives.ReadUInt32LittleEndian(dibBytes.AsSpan(0, 4));
        if (header is not (40 or 52 or 56 or 108 or 124) || header >= dibBytes.Length) return null;

        int width = BinaryPrimitives.ReadInt32LittleEndian(dibBytes.AsSpan(4, 4));
        int height = Math.Abs(BinaryPrimitives.ReadInt32LittleEndian(dibBytes.AsSpan(8, 4)));
        ushort depth = BinaryPrimitives.ReadUInt16LittleEndian(dibBytes.AsSpan(14, 2));
        uint compression = BinaryPrimitives.ReadUInt32LittleEndian(dibBytes.AsSpan(16, 4));
        if (width <= 0 || height <= 0 || depth is not (1 or 4 or 8 or 16 or 24 or 32) ||
            compression is not (0 or 3 or 6))
        {
            return null;
        }

        uint palette = BinaryPrimitives.ReadUInt32LittleEndian(dibBytes.AsSpan(32, 4));
        if (palette > 256) return null;

        long paletteEntries = palette == 0 && depth <= 8 ? (1L << depth) : palette;
        long maskBytes = header == 40 && compression != 0 ? (compression == 6 ? 16L : 12L) : 0L;
        long pixelOffset = header + paletteEntries * 4L + maskBytes;
        long rowBytes = ((width * (long)depth + 31L) / 32L) * 4L;
        if (pixelOffset + rowBytes * height > dibBytes.Length) return null;

        const int bmpHeaderSize = 14;
        byte[] bmp = new byte[bmpHeaderSize + dibBytes.Length];
        bmp[0] = (byte)'B';
        bmp[1] = (byte)'M';
        BinaryPrimitives.WriteUInt32LittleEndian(bmp.AsSpan(2, 4), (uint)bmp.Length);
        BinaryPrimitives.WriteUInt32LittleEndian(bmp.AsSpan(10, 4), (uint)(bmpHeaderSize + pixelOffset));
        System.Buffer.BlockCopy(dibBytes, 0, bmp, bmpHeaderSize, dibBytes.Length);
        return bmp;
    }

    public static bool TryConvertPngToDib(byte[] pngBytes, int maxRawBytes, out byte[] dibBytes)
    {
        dibBytes = [];
        if (pngBytes == null || pngBytes.Length < 8) return false;
        try
        {
            using var ras = new InMemoryRandomAccessStream();
            using (var writer = new DataWriter(ras.GetOutputStreamAt(0)))
            {
                writer.WriteBytes(pngBytes);
                writer.StoreAsync().AsTask().GetAwaiter().GetResult();
                writer.DetachStream();
            }

            ras.Seek(0);
            var decoder = BitmapDecoder.CreateAsync(ras).AsTask().GetAwaiter().GetResult();
            int w = checked((int)decoder.PixelWidth);
            int h = checked((int)decoder.PixelHeight);
            long pixelBytes = (long)w * h * 4L;
            if (w <= 0 || h <= 0 || pixelBytes + 40 > maxRawBytes) return false;

            var pixelData = decoder.GetPixelDataAsync(
                BitmapPixelFormat.Bgra8,
                BitmapAlphaMode.Straight,
                new BitmapTransform(),
                ExifOrientationMode.RespectExifOrientation,
                ColorManagementMode.DoNotColorManage).AsTask().GetAwaiter().GetResult();
            byte[] src = pixelData.DetachPixelData();
            if (src.Length < pixelBytes) return false;

            byte[] dib = new byte[40 + (int)pixelBytes];
            BinaryPrimitives.WriteUInt32LittleEndian(dib.AsSpan(0, 4), 40);
            BinaryPrimitives.WriteInt32LittleEndian(dib.AsSpan(4, 4), w);
            BinaryPrimitives.WriteInt32LittleEndian(dib.AsSpan(8, 4), h);
            BinaryPrimitives.WriteUInt16LittleEndian(dib.AsSpan(12, 2), 1);
            BinaryPrimitives.WriteUInt16LittleEndian(dib.AsSpan(14, 2), 32);
            BinaryPrimitives.WriteUInt32LittleEndian(dib.AsSpan(16, 4), 0);
            BinaryPrimitives.WriteUInt32LittleEndian(dib.AsSpan(20, 4), (uint)pixelBytes);

            int rowBytes = w * 4;
            for (int y = 0; y < h; y++)
            {
                System.Buffer.BlockCopy(src, (h - 1 - y) * rowBytes, dib, 40 + y * rowBytes, rowBytes);
            }

            dibBytes = dib;
            return true;
        }
        catch
        {
            return false;
        }
    }

    public static bool TryConvertDibToPng(byte[] dibBytes, out byte[]? pngBytes)
    {
        pngBytes = null;
        byte[]? bmp = BuildBmpFromDib(dibBytes);
        if (bmp == null) return false;
        try
        {
            using var inStream = new InMemoryRandomAccessStream();
            using (var writer = new DataWriter(inStream.GetOutputStreamAt(0)))
            {
                writer.WriteBytes(bmp);
                writer.StoreAsync().AsTask().GetAwaiter().GetResult();
                writer.DetachStream();
            }

            inStream.Seek(0);
            var decoder = BitmapDecoder.CreateAsync(inStream).AsTask().GetAwaiter().GetResult();
            var pixelData = decoder.GetPixelDataAsync(
                BitmapPixelFormat.Bgra8,
                BitmapAlphaMode.Straight,
                new BitmapTransform(),
                ExifOrientationMode.IgnoreExifOrientation,
                ColorManagementMode.DoNotColorManage).AsTask().GetAwaiter().GetResult();
            byte[] pixels = pixelData.DetachPixelData();

            using var outStream = new InMemoryRandomAccessStream();
            var encoder = BitmapEncoder.CreateAsync(BitmapEncoder.PngEncoderId, outStream)
                .AsTask().GetAwaiter().GetResult();
            encoder.SetPixelData(
                BitmapPixelFormat.Bgra8,
                BitmapAlphaMode.Straight,
                decoder.PixelWidth,
                decoder.PixelHeight,
                96.0,
                96.0,
                pixels);
            encoder.FlushAsync().AsTask().GetAwaiter().GetResult();

            uint outLen = checked((uint)outStream.Size);
            if (outLen < 8) return false;
            outStream.Seek(0);
            byte[] result = new byte[outLen];
            using (var reader = new DataReader(outStream.GetInputStreamAt(0)))
            {
                reader.LoadAsync(outLen).AsTask().GetAwaiter().GetResult();
                reader.ReadBytes(result);
                reader.DetachStream();
            }

            pngBytes = result;
            return true;
        }
        catch
        {
            return false;
        }
    }

    public static bool TryReadDropFiles(out List<string> paths) => TryReadDropFiles(out paths, out _);

    internal static bool TryReadDropFiles(out List<string> paths, out uint sequence, bool localOnly = false)
    {
        paths = [];
        sequence = 0;
        if (!IsClipboardFormatAvailable(CfHDrop)) return false;
        if (!TryOpenClipboardWithRetry()) return false;
        List<string> result;
        uint capturedSequence;
        try
        {
            if (localOnly && HasRemoteOrigin()) return false;
            IntPtr hDrop = GetClipboardData(CfHDrop);
            if (hDrop == IntPtr.Zero) return false;

            uint count = DragQueryFileW(hDrop, 0xFFFFFFFF, null, 0);
            if (count == 0 || count > 4096) return false;

            result = new List<string>((int)count);
            for (uint i = 0; i < count; i++)
            {
                uint charLen = DragQueryFileW(hDrop, i, null, 0);
                if (charLen == 0 || charLen > 32767) continue;
                var sb = new StringBuilder((int)charLen + 2);
                if (DragQueryFileW(hDrop, i, sb, (uint)sb.Capacity) > 0)
                {
                    result.Add(sb.ToString());
                }
            }

            capturedSequence = GetSequenceNumber();
        }
        catch
        {
            return false;
        }
        finally
        {
            CloseClipboard();
        }

        result.RemoveAll(path => !File.Exists(path) && !Directory.Exists(path));
        if (result.Count == 0) return false;
        paths = result;
        sequence = capturedSequence;
        return true;
    }

    internal static uint? SetFileOffer(Action<uint> onBeforeClose, uint expectedSequence, bool resolveStale = false) =>
        CfOsmiumFileOffer == 0 ? null :
            SetClipboardFormats(CfOsmiumFileOffer, [1], onBeforeClose, expectedSequence, resolveStale: resolveStale);

    internal static bool IsCurrentFileOffer(uint sequence) =>
        CfOsmiumFileOffer != 0 && GetSequenceNumber() == sequence && IsClipboardFormatAvailable(CfOsmiumFileOffer);

    internal static void ClearFileOffer(uint sequence, Action<uint> onBeforeClose)
    {
        if (!TryOpenClipboardForWrite(out IntPtr owner)) return;
        try
        {
            if (IsCurrentFileOffer(sequence) && EmptyClipboard())
                onBeforeClose(GetSequenceNumber());
        }
        finally
        {
            CloseClipboard();
            DestroyWindow(owner);
        }
    }

    public static bool TrySetDropFiles(IReadOnlyList<string> paths, Action<uint>? onBeforeClose = null,
        uint? expectedSequence = null, bool resolveStale = false)
    {
        if (paths == null || paths.Count == 0) return false;

        var valid = new List<string>(paths.Count);
        foreach (string p in paths)
        {
            if (!string.IsNullOrWhiteSpace(p) && (File.Exists(p) || Directory.Exists(p)))
            {
                valid.Add(Path.GetFullPath(p));
            }
        }

        if (valid.Count == 0) return false;

        var sb = new StringBuilder();
        foreach (string p in valid)
        {
            sb.Append(p);
            sb.Append('\0');
        }

        sb.Append('\0');

        byte[] pathBytes = Encoding.Unicode.GetBytes(sb.ToString());
        int dropFilesSize = Marshal.SizeOf<DropFilesStruct>();
        var dropData = new byte[dropFilesSize + pathBytes.Length];
        var header = new DropFilesStruct { PFiles = (uint)dropFilesSize, FWide = 1 };
        MemoryMarshal.Write(dropData, in header);
        pathBytes.CopyTo(dropData, dropFilesSize);
        var dropEffect = new byte[sizeof(uint)];
        BinaryPrimitives.WriteUInt32LittleEndian(dropEffect, DropEffectCopy);
        return SetClipboardFormats(CfHDrop, dropData, onBeforeClose, expectedSequence,
            CfPreferredDropEffect, dropEffect, resolveStale: resolveStale).HasValue;
    }

    public static byte[] CompressDib(byte[] dibBytes)
    {
        using var ms = new MemoryStream(Math.Max(1024, dibBytes.Length / 4));
        using (var ds = new DeflateStream(ms, CompressionLevel.Optimal, leaveOpen: true))
        {
            ds.Write(dibBytes, 0, dibBytes.Length);
        }

        return ms.ToArray();
    }

    public static byte[]? DecompressDib(byte[] compressed, int maxOutputBytes)
    {
        if (compressed == null || compressed.Length == 0) return null;
        try
        {
            using var input = new MemoryStream(compressed);
            using var ds = new DeflateStream(input, CompressionMode.Decompress);
            using var output = new MemoryStream();
            byte[] buffer = new byte[16384];
            int total = 0;
            int read;
            while ((read = ds.Read(buffer, 0, buffer.Length)) > 0)
            {
                total += read;
                if (total > maxOutputBytes) return null;
                output.Write(buffer, 0, read);
            }

            return output.ToArray();
        }
        catch
        {
            return null;
        }
    }

    private static bool TryOpenClipboardForWrite(out IntPtr owner)
    {
        owner = CreateWindowExW(0, "STATIC", null, 0, 0, 0, 0, 0, new IntPtr(-3),
            IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
        if (owner == IntPtr.Zero) return false;
        if (TryOpenClipboardWithRetry(owner)) return true;
        DestroyWindow(owner);
        return false;
    }

    private static bool TryOpenClipboardWithRetry(IntPtr owner = default)
    {
        if (!ClipboardAccess.Wait(0)) return false;
        bool opened = false;
        try
        {
            for (int attempt = 0; attempt < 10; attempt++)
            {
                if (opened = OpenClipboard(owner)) return true;
                Thread.Sleep(15);
            }
            return false;
        }
        finally
        {
            if (!opened) ClipboardAccess.Release();
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct DropFilesStruct
    {
        public uint PFiles;
        public int PtX;
        public int PtY;
        public int FNc;
        public int FWide;
    }

    private static bool OpenClipboard(IntPtr hWndNewOwner) => PInvoke.OpenClipboard((HWND)hWndNewOwner);

    private static unsafe IntPtr CreateWindowExW(uint exStyle, string className, string? name, uint style,
        int x, int y, int width, int height, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr parameter)
    {
        fixed (char* pClassName = className)
        fixed (char* pName = name)
        {
            return (IntPtr)PInvoke.CreateWindowExW(
                (WINDOW_EX_STYLE)exStyle, new PCWSTR(pClassName), new PCWSTR(pName), (WINDOW_STYLE)style, x, y,
                width, height, (HWND)parent, (HMENU)menu, (HINSTANCE)instance, (void*)parameter);
        }
    }

    private static bool DestroyWindow(IntPtr window) => PInvoke.DestroyWindow((HWND)window);

    private static void CloseClipboard()
    {
        try { PInvoke.CloseClipboard(); }
        finally { ClipboardAccess.Release(); }
    }

    private static bool EmptyClipboard() => PInvoke.EmptyClipboard();

    private static IntPtr GetClipboardData(uint uFormat) => (IntPtr)PInvoke.GetClipboardData(uFormat);

    private static IntPtr SetClipboardData(uint uFormat, IntPtr hMem) =>
        (IntPtr)PInvoke.SetClipboardData(uFormat, (HANDLE)hMem);

    private static bool IsClipboardFormatAvailable(uint format) => PInvoke.IsClipboardFormatAvailable(format);

    private static unsafe uint RegisterClipboardFormatW(string lpszFormat)
    {
        fixed (char* pLpszFormat = lpszFormat)
        {
            return PInvoke.RegisterClipboardFormatW(new PCWSTR(pLpszFormat));
        }
    }

    private static unsafe uint DragQueryFileW(IntPtr hDrop, uint iFile, StringBuilder? lpszFile, uint cch)
    {
        char[] buffer = lpszFile is null ? [] : new char[checked((int)cch)];
        fixed (char* pBuffer = buffer)
        {
            uint result = PInvoke.DragQueryFileW((HDROP)hDrop, iFile, new PWSTR(pBuffer), cch);
            if (lpszFile is not null && result > 0)
            {
                lpszFile.Clear();
                lpszFile.Append(buffer, 0, (int)result);
            }
            return result;
        }
    }

    private static IntPtr GlobalAlloc(uint uFlags, UIntPtr dwBytes) =>
        (IntPtr)PInvoke.GlobalAlloc((GLOBAL_ALLOC_FLAGS)uFlags, (nuint)dwBytes);

    private static unsafe IntPtr GlobalLock(IntPtr hMem) => (IntPtr)PInvoke.GlobalLock((HGLOBAL)hMem);

    private static bool GlobalUnlock(IntPtr hMem) => PInvoke.GlobalUnlock((HGLOBAL)hMem);

    private static IntPtr GlobalFree(IntPtr hMem) => (IntPtr)PInvoke.GlobalFree((HGLOBAL)hMem);

    private static nuint GlobalSize(IntPtr hMem) => PInvoke.GlobalSize((HGLOBAL)hMem);
}
