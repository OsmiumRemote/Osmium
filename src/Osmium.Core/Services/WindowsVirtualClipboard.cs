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
    private const int SyncIdleMs = 30000;
    private const int Unsupported = unchecked((int)0x80004001);
    private const int InvalidFormat = unchecked((int)0x80040064);
    private const int ReadFailed = unchecked((int)0x8003001E);
    private const int OutOfMemory = unchecked((int)0x8007000E);
    private static readonly short Descriptors = Register("FileGroupDescriptorW");
    private static readonly short Contents = Register("FileContents");
    private static readonly short RemoteOrigin = Register("Osmium Remote Clipboard");

    internal bool Publish() =>
        WindowsClipboardHelper.EnsureOleForCurrentThread() && OleSetClipboard(this) >= 0;
    internal bool IsCurrent => OleIsCurrentClipboard(this) == 0;

    internal void ClearIfCurrent()
    {
        if (IsCurrent) OleSetClipboard(null);
    }

    private volatile bool _asynchronous = true;
    private readonly object _operationGate = new();
    private Paste? _operation;
    private Paste? _sync;
    private int _operations;

    private sealed class Paste(Func<ClipboardPasteDownload?> begin)
    {
        public readonly Lazy<ClipboardPasteDownload?> Download = new(begin);
        public int Readers;
        public bool Failed;
        public bool Complete;
        public Timer? Idle;
        public long IdleSince;

        public void Finish()
        {
            Idle?.Dispose();
            if (Download.IsValueCreated) Download.Value?.Finish(!Failed);
        }
    }

    public void SetAsyncMode(bool enabled) => _asynchronous = enabled;
    public void GetAsyncMode(out bool enabled) => enabled = _asynchronous;
    public void StartOperation(IBindCtx? context)
    {
        Paste paste;
        lock (_operationGate)
        {
            paste = _operation ??= new(begin);
            _operations++;
            paste.Readers++;
        }
        bool opened;
        try { opened = paste.Download.Value != null; }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ObjectDisposedException) { opened = false; }
        lock (_operationGate)
        {
            if (paste == _operation && opened)
            {
                paste.Readers--;
                return;
            }
            if (paste == _operation && --_operations == 0) _operation = null;
        }
        EndRead(paste, false, false);
        throw new COMException("The clipboard file offer is no longer available.", ReadFailed);
    }

    public void InOperation(out bool pending)
    {
        lock (_operationGate) pending = _operation != null;
    }

    public void EndOperation(int result, IBindCtx? context, uint effects)
    {
        Paste paste;
        lock (_operationGate)
        {
            if (_operation == null) return;
            paste = _operation;
            paste.Failed |= result < 0;
            if (--_operations != 0) return;
            _operation = null;
            if (paste.Readers != 0) return;
        }
        paste.Finish();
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
            var current = CurrentOperation();
            var operation = new Lazy<Paste?>(() => current ?? CurrentOperation());
            medium.tymed = TYMED.TYMED_ISTREAM;
            medium.unionmember = Marshal.GetComInterfaceForObject(
                new RemoteFileStream(this, index, offer.Entries[index], operation), typeof(IStream));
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

    private Paste? CurrentOperation()
    {
        lock (_operationGate) return _operation;
    }

    // Synchronous consumers have no EndOperation. Reuse one grant across FileContents
    // and clones until all ranges have been read or the consumer abandons the copy.
    private Paste BeginRead(Paste? operation)
    {
        lock (_operationGate)
        {
            if (operation != null && operation != _operation) throw new COMException(null, ReadFailed);
            var paste = operation ?? (_sync ??= new(begin));
            paste.Readers++;
            return paste;
        }
    }

    private void EndRead(Paste paste, bool success, bool complete)
    {
        lock (_operationGate)
        {
            paste.Failed |= !success;
            paste.Complete |= complete;
            if (--paste.Readers != 0 || paste == _operation) return;
            if (paste == _sync)
            {
                if (!paste.Failed && !paste.Complete)
                {
                    paste.Idle ??= new Timer(_ => Expire(paste));
                    paste.IdleSince = Environment.TickCount64;
                    paste.Idle.Change(SyncIdleMs, Timeout.Infinite);
                    return;
                }
                _sync = null;
            }
        }
        paste.Finish();
    }

    private void Expire(Paste paste)
    {
        lock (_operationGate)
        {
            if (_sync != paste || paste.Readers != 0) return;
            long elapsed = Environment.TickCount64 - paste.IdleSince;
            if (elapsed < SyncIdleMs)
            {
                paste.Idle!.Change(SyncIdleMs - elapsed, Timeout.Infinite);
                return;
            }
            _sync = null;
            paste.Failed = true;
        }
        paste.Finish();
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
    private sealed class RemoteFileStream(WindowsVirtualClipboard owner, int index, FileBatchItem entry,
        Lazy<Paste?> operation) : IStream
    {
        private bool _emptyRead;
        private long _position;
        private long _rangeStart;
        private ReadOnlyMemory<byte> _range;

        public void Read(byte[] buffer, int count, IntPtr read)
        {
            if (count < 0 || count > buffer.Length) throw new COMException(null, InvalidFormat);
            int requested = (int)Math.Min(count, Math.Max(0, entry.Size - _position));
            if (requested == 0 && (entry.Size != 0 || count == 0 || _emptyRead))
            {
                if (read != IntPtr.Zero) Marshal.WriteInt32(read, 0);
                return;
            }
            long start = _position;
            var paste = owner.BeginRead(operation.Value);
            bool success = false, complete = false;
            try
            {
                var download = paste.Download.Value ??
                    throw new IOException("The clipboard file offer is no longer available.");
                int bytes = 0;
                while (bytes < requested)
                {
                    if (_position < _rangeStart || _position - _rangeStart >= _range.Length)
                    {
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
                complete = download.ReportRead(index, start, bytes);
                if (bytes == 0) _emptyRead = true;
                success = true;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ObjectDisposedException)
            {
                throw new COMException(ex.Message, ReadFailed);
            }
            finally
            {
                owner.EndRead(paste, success, complete);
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
            // The last Read can cover the whole selection before the destination accepts it.
            var paste = count > 0 && (_position < entry.Size || entry.Size == 0 && !_emptyRead)
                ? owner.BeginRead(operation.Value) : null;
            bool success = false;
            try
            {
                while (done < count)
                {
                    int bytes = 0, saved = 0;
                    Read(buffer, (int)Math.Min(count - done, buffer.Length), (IntPtr)(&bytes));
                    if (bytes == 0) break;
                    target.Write(buffer, bytes, (IntPtr)(&saved));
                    if (saved != bytes) throw new COMException("Incomplete clipboard file write.", ReadFailed);
                    done += bytes;
                }
                success = true;
            }
            finally
            {
                if (paste != null) owner.EndRead(paste, success, false);
            }
            if (read != IntPtr.Zero) Marshal.WriteInt64(read, done);
            if (written != IntPtr.Zero) Marshal.WriteInt64(written, done);
        }

        public void Stat(out STATSTG stat, int flags) =>
            stat = new() { cbSize = entry.Size, type = 2, pwcsName = (flags & 1) == 0 ? entry.RelPath : null! };
        public void Clone(out IStream stream) =>
            stream = new RemoteFileStream(owner, index, entry, operation)
            {
                _emptyRead = _emptyRead, _position = _position, _rangeStart = _rangeStart, _range = _range
            };
        public void Write(byte[] buffer, int count, IntPtr written) => throw new COMException(null, Unsupported);
        public void SetSize(long size) => throw new COMException(null, Unsupported);
        public void Commit(int flags) { }
        public void Revert() => throw new COMException(null, Unsupported);
        public void LockRegion(long offset, long count, int type) => throw new COMException(null, Unsupported);
        public void UnlockRegion(long offset, long count, int type) => throw new COMException(null, Unsupported);
    }

    private static short Register(string name) => unchecked((short)WindowsClipboardHelper.RegisterClipboardFormatW(name));
    // These imports use the same managed COM types as the virtual file data object.
    [DllImport("ole32.dll")] private static extern int OleSetClipboard([MarshalAs(UnmanagedType.Interface)] IDataObject? data);
    [DllImport("ole32.dll")] private static extern int OleIsCurrentClipboard([MarshalAs(UnmanagedType.Interface)] IDataObject data);
    [DllImport("ole32.dll")] private static extern void ReleaseStgMedium(ref STGMEDIUM medium);
    [DllImport("shell32.dll")] private static extern int SHCreateStdEnumFmtEtc(uint count, [In] FORMATETC[] formats, out IEnumFORMATETC enumerator);
}
