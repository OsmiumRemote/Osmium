using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using static Osmium.Core.Network.AuxTransferChannel;

namespace Osmium.Core.Services;

// Shell FILEGROUPDESCRIPTORW is metadata. Only reading a file stream starts the transfer.
[ComVisible(true), Guid("3d8b0590-f691-11d2-8ea9-006097df5bd4"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IDataObjectAsyncCapability
{
    void SetAsyncMode([MarshalAs(UnmanagedType.Bool)] bool enabled);
    void GetAsyncMode([MarshalAs(UnmanagedType.Bool)] out bool enabled);
    void StartOperation(IBindCtx? context);
    void InOperation([MarshalAs(UnmanagedType.Bool)] out bool pending);
    void EndOperation(int result, IBindCtx? context, uint effects);
}

[ComVisible(true), ClassInterface(ClassInterfaceType.None)]
internal sealed class WindowsVirtualClipboard(ClipboardFileOffer offer, byte[] stamp, Func<ClipboardPasteDownload?> begin)
    : IDataObject, IDataObjectAsyncCapability
{
    private const int Unsupported = unchecked((int)0x80004001);
    private const int InvalidFormat = unchecked((int)0x80040064);
    private const int ReadFailed = unchecked((int)0x8003001E);
    private const int OutOfMemory = unchecked((int)0x8007000E);
    private static readonly short Descriptors = Register("FileGroupDescriptorW");
    private static readonly short Contents = Register("FileContents");
    private static readonly short RemoteOrigin = Register("Osmium Remote Clipboard");

    [ThreadStatic] private static bool _oleInitialized;

    internal bool Publish()
    {
        if (!_oleInitialized && !(_oleInitialized = OleInitialize(IntPtr.Zero) >= 0)) return false;
        return OleSetClipboard(this) >= 0;
    }
    internal bool IsCurrent => OleIsCurrentClipboard(this) == 0;

    internal void ClearIfCurrent()
    {
        if (IsCurrent) OleSetClipboard(null);
    }

    private volatile bool _asynchronous = true;
    private readonly object _operationGate = new();
    private Lazy<ClipboardPasteDownload?> _paste = new(begin);
    private int _operations;
    private bool _operationSucceeded = true;

    public void SetAsyncMode(bool enabled) => _asynchronous = enabled;
    public void GetAsyncMode(out bool enabled) => enabled = _asynchronous;
    public void StartOperation(IBindCtx? context)
    {
        Lazy<ClipboardPasteDownload?> paste;
        lock (_operationGate)
        {
            _operations++;
            paste = _paste;
        }
        ClipboardPasteDownload? download;
        try { download = paste.Value; }
        catch (Exception ex) when (ex is IOException or ObjectDisposedException) { download = null; }
        lock (_operationGate)
        {
            if (ReferenceEquals(_paste, paste))
            {
                if (download != null) return;
                if (--_operations == 0)
                {
                    _operationSucceeded = true;
                    _paste = new(begin);
                }
            }
        }
        download?.Finish(false);
        throw new COMException("The clipboard file offer is no longer available.", ReadFailed);
    }

    public void InOperation(out bool pending)
    {
        lock (_operationGate) pending = _operations != 0;
    }

    public void EndOperation(int result, IBindCtx? context, uint effects)
    {
        Lazy<ClipboardPasteDownload?> paste;
        bool success;
        lock (_operationGate)
        {
            if (_operations == 0) return;
            _operationSucceeded &= result >= 0;
            if (--_operations != 0) return;
            success = _operationSucceeded;
            _operationSucceeded = true;
            paste = _paste;
            _paste = new(begin);
        }
        if (paste.IsValueCreated) paste.Value?.Finish(success);
    }

    public int QueryGetData(ref FORMATETC format)
    {
        if (format.dwAspect != DVASPECT.DVASPECT_CONTENT) return InvalidFormat;
        if ((format.cfFormat == Descriptors || format.cfFormat == RemoteOrigin) &&
            (format.tymed & TYMED.TYMED_HGLOBAL) != 0) return 0;
        if (format.cfFormat == Contents && (format.tymed & TYMED.TYMED_ISTREAM) != 0 &&
            TryGetFileIndex(format.lindex, out _)) return 0;
        return InvalidFormat;
    }

    public void GetData(ref FORMATETC format, out STGMEDIUM medium)
    {
        if (QueryGetData(ref format) < 0) throw new COMException("Invalid clipboard format.", InvalidFormat);
        medium = default;
        if (format.cfFormat == Contents)
        {
            TryGetFileIndex(format.lindex, out int index);
            Lazy<ClipboardPasteDownload?> paste;
            lock (_operationGate) paste = _operations > 0 ? _paste : new(JoinOrBegin);
            medium.tymed = TYMED.TYMED_ISTREAM;
            medium.unionmember = Marshal.GetComInterfaceForObject(
                new RemoteFileStream(index, offer.Entries[index], paste), typeof(IStream));
            return;
        }

        medium.tymed = TYMED.TYMED_HGLOBAL;
        medium.unionmember = format.cfFormat == RemoteOrigin
            ? WindowsClipboardHelper.AllocateClipboardData(stamp)
            : AllocateDescriptors();
        if (medium.unionmember == IntPtr.Zero) throw new COMException(null, OutOfMemory);
    }

    private bool TryGetFileIndex(int requested, out int index)
    {
        index = requested == -1 && offer.Entries.Count == 1 ? 0 : requested;
        return (uint)index < (uint)offer.Entries.Count && !offer.Entries[index].IsDirectory;
    }

    private IntPtr AllocateDescriptors()
    {
        int length = Marshal.SizeOf<FileDescriptor>();
        return WindowsClipboardHelper.AllocateClipboardData(checked(4 + length * offer.Entries.Count), offer.Entries,
            static (address, entries) =>
            {
                int stride = Marshal.SizeOf<FileDescriptor>();
                Marshal.WriteInt32(address, entries.Count);
                for (int i = 0; i < entries.Count; i++)
                {
                    var entry = entries[i];
                    Marshal.StructureToPtr(new FileDescriptor
                    {
                        Flags = entry.IsDirectory ? 0x80000004 : 0x80004044, // FD_ATTRIBUTES, FD_FILESIZE, FD_UNICODE
                        Attributes = entry.IsDirectory ? 0x10u : 0x80u,
                        HighSize = (uint)(entry.Size >> 32),
                        LowSize = unchecked((uint)entry.Size),
                        Name = entry.RelPath.Replace('/', Path.DirectorySeparatorChar)
                    }, address + 4 + stride * i, false);
                }
            });
    }

    private ClipboardPasteDownload? JoinOrBegin()
    {
        Lazy<ClipboardPasteDownload?>? current;
        lock (_operationGate) current = _operations > 0 ? _paste : null;
        return current == null ? begin() : current.Value;
    }

    public IEnumFORMATETC EnumFormatEtc(DATADIR direction)
    {
        if (direction != DATADIR.DATADIR_GET) throw new COMException("Unsupported clipboard direction.", Unsupported);
        var formats = new List<FORMATETC>(3)
        {
            new() { cfFormat = Descriptors, dwAspect = DVASPECT.DVASPECT_CONTENT, lindex = -1, tymed = TYMED.TYMED_HGLOBAL },
            new() { cfFormat = RemoteOrigin, dwAspect = DVASPECT.DVASPECT_CONTENT, lindex = -1, tymed = TYMED.TYMED_HGLOBAL },
        };
        for (int index = 0; index < offer.Entries.Count; index++)
        {
            if (offer.Entries[index].IsDirectory) continue;
            formats.Insert(1, new FORMATETC
            {
                cfFormat = Contents, dwAspect = DVASPECT.DVASPECT_CONTENT, lindex = index, tymed = TYMED.TYMED_ISTREAM
            });
            break;
        }
        Marshal.ThrowExceptionForHR(SHCreateStdEnumFmtEtc((uint)formats.Count, formats.ToArray(), out var enumerator));
        return enumerator;
    }

    public void GetDataHere(ref FORMATETC format, ref STGMEDIUM medium) => throw new COMException(null, Unsupported);
    public int GetCanonicalFormatEtc(ref FORMATETC input, out FORMATETC output) { output = input; output.ptd = IntPtr.Zero; return 0x00040130; }
    public void SetData(ref FORMATETC format, ref STGMEDIUM medium, bool release)
    {
        // Explorer can report the drop effect after copying; the source remains a copy.
        if (release) ReleaseStgMedium(ref medium);
    }
    public int DAdvise(ref FORMATETC format, ADVF flags, IAdviseSink sink, out int connection)
    { connection = 0; return unchecked((int)0x80040003); }
    public void DUnadvise(int connection) => throw new COMException(null, Unsupported);
    public int EnumDAdvise(out IEnumSTATDATA? enumerator) { enumerator = null; return Unsupported; }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct FileDescriptor
    {
        public uint Flags;
        public Guid Class;
        public int Width, Height, X, Y;
        public uint Attributes;
        public long Created, Accessed, Modified;
        public uint HighSize, LowSize;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)]
        public string Name;
    }

    [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
    private sealed class RemoteFileStream(int index, FileBatchItem entry, Lazy<ClipboardPasteDownload?> paste) : IStream
    {
        private long _position;
        private long _rangeStart;
        private ReadOnlyMemory<byte> _range;

        public void Read(byte[] buffer, int count, IntPtr read)
        {
            try
            {
                if (count < 0 || count > buffer.Length) throw new COMException(null, InvalidFormat);
                if (count > 0 && entry.Size == 0 && paste.Value == null)
                    throw new IOException("The clipboard file offer is no longer available.");
                int requested = (int)Math.Min(count, Math.Max(0, entry.Size - _position));
                long start = _position;
                int bytes = 0;
                while (bytes < requested)
                {
                    if (_position < _rangeStart || _position - _rangeStart >= _range.Length)
                    {
                        var download = paste.Value ?? throw new IOException("The clipboard file offer is no longer available.");
                        int length = (int)Math.Min(ClipboardPasteDownload.RangeSize, entry.Size - _position);
                        _range = download.ReadRange(index, _position, length);
                        _rangeStart = _position;
                    }
                    int offset = (int)(_position - _rangeStart);
                    int toCopy = Math.Min(requested - bytes, _range.Length - offset);
                    _range.Span.Slice(offset, toCopy).CopyTo(buffer.AsSpan(bytes));
                    _position += toCopy;
                    bytes += toCopy;
                }
                if (read != IntPtr.Zero) Marshal.WriteInt32(read, bytes);
                if (bytes > 0) paste.Value?.ReportRead(index, start, bytes);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                if (paste.IsValueCreated) paste.Value?.Finish(false);
                throw new COMException(ex.Message, ReadFailed);
            }
        }

        public void Seek(long move, int origin, IntPtr position)
        {
            long start = origin switch { 0 => 0, 1 => _position, 2 => entry.Size, _ => -1 };
            if (start < 0 || move < -start || move > long.MaxValue - start) throw new COMException(null, InvalidFormat);
            _position = start + move;
            if (position != IntPtr.Zero) Marshal.WriteInt64(position, _position);
        }

        public unsafe void CopyTo(IStream target, long count, IntPtr read, IntPtr written)
        {
            var buffer = new byte[64 * 1024];
            long done = 0;
            while (done < count)
            {
                int bytes = 0, saved = 0;
                Read(buffer, (int)Math.Min(count - done, buffer.Length), (IntPtr)(&bytes));
                if (bytes == 0) break;
                target.Write(buffer, bytes, (IntPtr)(&saved));
                if (saved != bytes) throw new COMException("Incomplete clipboard file write.", ReadFailed);
                done += bytes;
            }
            if (read != IntPtr.Zero) Marshal.WriteInt64(read, done);
            if (written != IntPtr.Zero) Marshal.WriteInt64(written, done);
        }

        public void Stat(out STATSTG stat, int flags) =>
            stat = new() { cbSize = entry.Size, type = 2, pwcsName = (flags & 1) == 0 ? entry.RelPath : null! };
        public void Clone(out IStream stream) =>
            stream = new RemoteFileStream(index, entry, paste)
            {
                _position = _position, _rangeStart = _rangeStart, _range = _range
            };
        public void Write(byte[] buffer, int count, IntPtr written) => throw new COMException(null, Unsupported);
        public void SetSize(long size) => throw new COMException(null, Unsupported);
        public void Commit(int flags) { }
        public void Revert() => throw new COMException(null, Unsupported);
        public void LockRegion(long offset, long count, int type) => throw new COMException(null, Unsupported);
        public void UnlockRegion(long offset, long count, int type) => throw new COMException(null, Unsupported);
    }

    private static short Register(string name) => unchecked((short)WindowsClipboardHelper.RegisterClipboardFormatW(name));
    [DllImport("ole32.dll")] private static extern int OleInitialize(IntPtr reserved);
    [DllImport("ole32.dll")] private static extern int OleSetClipboard([MarshalAs(UnmanagedType.Interface)] IDataObject? data);
    [DllImport("ole32.dll")] private static extern int OleIsCurrentClipboard([MarshalAs(UnmanagedType.Interface)] IDataObject data);
    [DllImport("ole32.dll")] private static extern void ReleaseStgMedium(ref STGMEDIUM medium);
    [DllImport("shell32.dll")] private static extern int SHCreateStdEnumFmtEtc(uint count, [In] FORMATETC[] formats, out IEnumFORMATETC enumerator);
}
