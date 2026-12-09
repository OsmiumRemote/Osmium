using System.Buffers.Binary;
using Osmium.Core.Network;

namespace Osmium.Core.Services;

internal sealed class WindowsFileClipboard : IDisposable
{
    internal const int MessageSize = 9;
    internal const int StampLength = 32;
    private const int RangeRequestSize = 29;
    private const int OpenPasteEntry = -1;
    private const byte PasteGranted = 1;
    private const int PasteIdleMs = 120000;
    private const int MaxConcurrentRanges = 8;

    private enum MessageKind : byte { Offer = 1, Withdraw, RangeRequest = 9, RangeData, RangeClose }

    private sealed record Selection(uint Revision, uint Sequence, ClipboardFileSource Source);

    private sealed class VirtualOffer(uint revision, byte[] stamp, ClipboardFileOffer files)
    {
        public uint Revision { get; } = revision;
        public byte[] Stamp { get; } = stamp;
        public ClipboardFileOffer Files { get; } = files;
        public WindowsVirtualClipboard? Clipboard { get; set; }
    }

    private sealed record SourcePaste(uint Revision, ClipboardFileSource Source)
    {
        public string Summary => Source.Offer.Summary;
        public long TotalBytes => Source.Offer.TotalBytes;
        public long LastReadAt { get; set; } = Environment.TickCount64;
        public int PendingRanges { get; set; }
        public bool Closed { get; set; }
        public bool ReportedTransfer { get; set; }
        public RangeProgress Progress { get; } = new();
    }

    private sealed record TargetPaste(uint Revision, uint Id, string Summary, long TotalBytes)
    {
        public long LastReadAt { get; set; } = Environment.TickCount64;
        public RangeProgress Progress { get; } = new();
    }

    private sealed record PendingRange(TargetPaste Paste, int Length, bool OpensPaste)
    {
        public TaskCompletionSource<byte[]?> Response { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
    }

    private sealed class RangeProgress
    {
        private const int MaxExtraRanges = 512;
        private readonly Dictionary<int, List<(long Start, long End)>> _files = [];
        private int _extraRanges;
        private long _lastReportAt = Environment.TickCount64;
        public long Bytes { get; private set; }

        public bool Add(int index, long start, int length, long totalBytes)
        {
            if (!_files.TryGetValue(index, out var ranges)) _files[index] = ranges = [];
            long end = start + length;
            int first = 0;
            while (first < ranges.Count && ranges[first].End < start) first++;
            int last = first;
            long previousBytes = 0;
            while (last < ranges.Count && ranges[last].Start <= end)
            {
                var range = ranges[last++];
                start = Math.Min(start, range.Start);
                end = Math.Max(end, range.End);
                previousBytes += range.End - range.Start;
            }

            // Bound bookkeeping for repeated, disjoint seeks. Contiguous reads still merge.
            if (first == last && ranges.Count > 0 && _extraRanges >= MaxExtraRanges) return false;
            long newBytes = end - start - previousBytes;
            if (newBytes <= 0) return false;
            int previousExtra = Math.Max(0, ranges.Count - 1);
            ranges.RemoveRange(first, last - first);
            ranges.Insert(first, (start, end));
            _extraRanges += ranges.Count - 1 - previousExtra;
            Bytes += newBytes;
            long now = Environment.TickCount64;
            if (Bytes < totalBytes && now - _lastReportAt < 200) return false;
            _lastReportAt = now;
            return true;
        }
    }

    private readonly AuxTransferChannel _channel;
    private readonly Func<bool> _canSend;
    private readonly Func<bool> _canReceive;
    private readonly Action<uint> _clipboardWritten;
    private readonly LoggingService? _log;
    private readonly Timer _timer;
    private readonly Func<Func<bool>, Task<bool>>? _onClipboardThread;
    private readonly object _gate = new();
    private readonly Dictionary<uint, SourcePaste> _sources = [];
    private readonly Dictionary<uint, TargetPaste> _targets = [];
    private readonly Dictionary<uint, PendingRange> _ranges = [];
    private readonly SemaphoreSlim _rangeSlots = new(MaxConcurrentRanges);
    private readonly Queue<(uint Revision, uint PasteId)> _closedSources = new();
    private Selection? _selection;
    private VirtualOffer? _virtualOffer;
    private uint _revision;
    private uint _remoteRevision;
    private uint _nextRequest;
    private int _outgoingRanges;
    private bool _selectionSent;
    private volatile bool _disposed;

    internal WindowsFileClipboard(AuxTransferChannel channel, Func<bool> canSend, Func<bool> canReceive,
        Action<uint> clipboardWritten, LoggingService? log, Func<Func<bool>, Task<bool>>? onClipboardThread)
    {
        _channel = channel;
        _canSend = canSend;
        _canReceive = canReceive;
        _clipboardWritten = clipboardWritten;
        _log = log;
        _onClipboardThread = onClipboardThread;
        _timer = new Timer(ReapExpired, null, 1000, 1000);
    }

    internal bool CanPublishNative => _onClipboardThread != null;
    internal bool CanPublish => !_disposed && _canSend();

    internal async Task<bool> PublishSelectionAsync(Func<bool> keepSending)
    {
        if (!CanPublish || !keepSending()) return true;
        if (!_channel.PeerSupportsClipboardFileRanges || !_channel.PeerCanReceiveDemandClipboard ||
            !_channel.HasClipboardPeer) return false;

        uint sequence = WindowsClipboardHelper.GetSequenceNumber();
        lock (_gate)
        {
            if (_selectionSent && _selection?.Sequence == sequence) return true;
        }

        if (!WindowsClipboardHelper.TryReadDropFiles(out var paths, out uint readSequence, localOnly: true)) return false;
        Selection selection;
        uint? retiredRevision = null;
        uint revision;
        lock (_gate)
        {
            if (!CanPublish || !keepSending() || WindowsClipboardHelper.GetSequenceNumber() != readSequence) return true;
            if (_selection?.Sequence == readSequence) return _selectionSent;
            if (_selection is { } retired)
            {
                retiredRevision = ++_revision;
                _channel.RaiseClipboardFileState(true, ClipboardFileState.Unavailable, retired.Source.Offer.Summary);
            }
            DisposeSelection();
            revision = ++_revision;
        }
        if (retiredRevision is uint withdrawn) Send(MessageKind.Withdraw, withdrawn);

        ClipboardFileSource source;
        try { source = ClipboardFileSource.Create(paths); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
        {
            _log?.Warn($"Clipboard selection could not be opened: {ex.GetType().Name}");
            lock (_gate)
            {
                if (_revision == revision)
                    _channel.RaiseClipboardFileState(true, ClipboardFileState.Unavailable, Path.GetFileName(paths.FirstOrDefault()) ?? "");
            }
            return false;
        }

        lock (_gate)
        {
            if (!CanPublish || !keepSending() || _revision != revision ||
                WindowsClipboardHelper.GetSequenceNumber() != readSequence)
            {
                source.Dispose();
                return true;
            }
            _selection = selection = new Selection(revision, readSequence, source);
        }

        bool SelectionIsCurrent() => keepSending() && CanPublish &&
            ReferenceEquals(Volatile.Read(ref _selection), selection) &&
            WindowsClipboardHelper.GetSequenceNumber() == selection.Sequence;

        byte[] message = Encode(MessageKind.Offer, revision,
            extraBytes: source.Manifest.Length, payload: ClipboardSessionIdentity.Stamp(readSequence));
        source.Manifest.CopyTo(message, MessageSize + StampLength);
        bool sent = await _channel.SendFileClipboardOfferAsync(
            message, SelectionIsCurrent).ConfigureAwait(false);
        uint? failedOfferWithdrawal = null;
        lock (_gate)
        {
            if (ReferenceEquals(_selection, selection))
            {
                if (sent) _selectionSent = true;
                else
                {
                    DisposeSelection();
                    failedOfferWithdrawal = ++_revision;
                }
                _channel.RaiseClipboardFileState(true, sent ? ClipboardFileState.Available : ClipboardFileState.Unavailable,
                    source.Offer.Summary, totalBytes: source.Offer.TotalBytes);
            }
        }
        if (failedOfferWithdrawal is uint failed) Send(MessageKind.Withdraw, failed);
        return sent;
    }

    internal void WithdrawSelection(Func<bool>? isCurrent = null)
    {
        uint revision;
        string summary;
        lock (_gate)
        {
            if (_disposed || isCurrent?.Invoke() == false) return;
            if (_selection == null)
            {
                // Invalidate a manifest still being opened for the previous clipboard.
                ++_revision;
                return;
            }
            summary = _selection.Source.Offer.Summary;
            DisposeSelection();
            revision = ++_revision;
        }
        Send(MessageKind.Withdraw, revision);
        _channel.RaiseClipboardFileState(true, ClipboardFileState.Unavailable, summary);
    }

    private void DisposeSelection()
    {
        _selection?.Source.Dispose();
        _selection = null;
        _selectionSent = false;
    }

    internal Task<bool> HandleMessageAsync(byte[] message, uint? expectedSequence)
    {
        if (_disposed || message.Length < MessageSize) return Task.FromResult(false);
        var kind = (MessageKind)message[0];
        uint revision = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(1));
        uint request = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(5));
        switch (kind)
        {
            case MessageKind.Offer when message.Length > MessageSize + StampLength && request == 0 &&
                _channel.PeerSupportsClipboardFileRanges:
                return PublishVirtualOfferAsync(revision, message.AsSpan(MessageSize), expectedSequence);
            case MessageKind.Withdraw when message.Length == MessageSize && request == 0:
                ClearVirtualOffer(revision);
                break;
            case MessageKind.RangeRequest when message.Length == RangeRequestSize && request != 0 &&
                _channel.PeerSupportsClipboardFileRanges:
                int entryIndex = BinaryPrimitives.ReadInt32LittleEndian(message.AsSpan(9));
                long offset = BinaryPrimitives.ReadInt64LittleEndian(message.AsSpan(13));
                int count = BinaryPrimitives.ReadInt32LittleEndian(message.AsSpan(21));
                uint pasteId = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(25));
                _ = ServeRangeAsync(revision, request, entryIndex, offset, count, pasteId);
                break;
            case MessageKind.RangeData when request != 0 && message.Length <= MessageSize + ClipboardPasteDownload.RangeSize &&
                _channel.PeerSupportsClipboardFileRanges:
                lock (_gate)
                {
                    if (_ranges.TryGetValue(request, out var range) && range.Paste.Revision == revision)
                    {
                        bool valid = message.Length == MessageSize + range.Length &&
                            (!range.OpensPaste || message[MessageSize] == PasteGranted);
                        range.Response.TrySetResult(valid ? message : null);
                    }
                }
                break;
            case MessageKind.RangeClose when message.Length == MessageSize && request != 0 && _channel.PeerSupportsClipboardFileRanges:
                CloseSource(revision, request);
                break;
            default:
                return Task.FromResult(false);
        }
        return Task.FromResult(true);
    }

    private Task<bool> PublishVirtualOfferAsync(uint revision, ReadOnlySpan<byte> payload, uint? expectedSequence)
    {
        byte[] stamp = payload[..StampLength].ToArray();
        if (!_channel.IsFromClipboardPeer(stamp) || ClipboardFileOffer.Read(payload[StampLength..]) is not { } files ||
            _onClipboardThread == null) return Task.FromResult(false);
        return _onClipboardThread(() => _channel.RunNativeFileClipboardWrite(() =>
        {
            lock (_gate)
            {
                if (_disposed || !_canReceive() || !_channel.IsFromClipboardPeer(stamp)) return false;
                if (unchecked((int)(revision - _remoteRevision)) <= 0) return true;
                if (WindowsClipboardHelper.IsCurrentClipboardCopy(stamp)) return true;
                if (expectedSequence is not uint expected || WindowsClipboardHelper.GetSequenceNumber() != expected) return true;

                var offer = new VirtualOffer(revision, stamp, files);
                var clipboard = new WindowsVirtualClipboard(files, stamp, () => BeginDemand(offer));
                if (!clipboard.Publish()) return false;
                offer.Clipboard = clipboard;
                _virtualOffer = offer;
                _remoteRevision = revision;
                _clipboardWritten(WindowsClipboardHelper.GetSequenceNumber());
                _channel.RaiseClipboardFileState(false, ClipboardFileState.Available, files.Summary, totalBytes: files.TotalBytes);
                return true;
            }
        }));
    }

    private ClipboardPasteDownload? BeginDemand(VirtualOffer offer)
    {
        TargetPaste paste;
        lock (_gate)
        {
            if (_disposed || !_canReceive() || !_channel.IsFromClipboardPeer(offer.Stamp) ||
                _targets.Count >= MaxConcurrentRanges * 4 ||
                _virtualOffer != offer || offer.Clipboard?.IsCurrent != true) return null;
            paste = new TargetPaste(offer.Revision, NextRequest(), offer.Files.Summary, offer.Files.TotalBytes);
            _targets.Add(paste.Id, paste);
        }
        _channel.RaiseClipboardFileState(false, ClipboardFileState.Downloading, paste.Summary, totalBytes: paste.TotalBytes);
        try
        {
            ReadRemoteRange(paste, OpenPasteEntry, 0, 0);
        }
        catch (IOException)
        {
            EndTarget(paste, false);
            return null;
        }
        return new ClipboardPasteDownload((index, offset, count) => ReadRemoteRange(paste, index, offset, count),
            success => EndTarget(paste, success), (index, offset, count) => ReportTargetBytes(paste, index, offset, count));
    }

    private uint NextRequest()
    {
        if (++_nextRequest == 0) ++_nextRequest;
        return _nextRequest;
    }

    private byte[] ReadRemoteRange(TargetPaste paste, int index, long offset, int count)
    {
        if (!_rangeSlots.Wait(TimeSpan.FromSeconds(30)))
            throw new IOException("The clipboard file transfer is busy.");
        try { return RequestRemoteRange(paste, index, offset, count); }
        finally { _rangeSlots.Release(); }
    }

    private byte[] RequestRemoteRange(TargetPaste paste, int index, long offset, int count)
    {
        uint request;
        bool opensPaste = index == OpenPasteEntry && count == 0;
        var range = new PendingRange(paste, opensPaste ? 1 : count, opensPaste);
        lock (_gate)
        {
            if (_disposed || !_canReceive() || !_targets.ContainsKey(paste.Id))
                throw new IOException("The clipboard file transfer has ended.");
            request = NextRequest();
            paste.LastReadAt = Environment.TickCount64;
            _ranges.Add(request, range);
        }
        try
        {
            var message = Encode(MessageKind.RangeRequest, paste.Revision, request, RangeRequestSize - MessageSize);
            BinaryPrimitives.WriteInt32LittleEndian(message.AsSpan(9), index);
            BinaryPrimitives.WriteInt64LittleEndian(message.AsSpan(13), offset);
            BinaryPrimitives.WriteInt32LittleEndian(message.AsSpan(21), count);
            BinaryPrimitives.WriteUInt32LittleEndian(message.AsSpan(25), paste.Id);
            if (!_channel.SendFileClipboardMessage(message) || !range.Response.Task.Wait(TimeSpan.FromSeconds(30)) ||
                range.Response.Task.Result is not { } response)
            {
                EndTarget(paste, false);
                throw new IOException("The clipboard source did not provide the requested bytes.");
            }
            return response;
        }
        finally
        {
            lock (_gate)
            {
                _ranges.Remove(request);
                paste.LastReadAt = Environment.TickCount64;
            }
        }
    }

    private void ReportTargetBytes(TargetPaste paste, int index, long offset, int count)
    {
        lock (_gate)
        {
            if (!_targets.ContainsKey(paste.Id) || !paste.Progress.Add(index, offset, count, paste.TotalBytes)) return;
            var state = paste.Progress.Bytes == paste.TotalBytes ? ClipboardFileState.Transferred : ClipboardFileState.Downloading;
            _channel.RaiseClipboardFileState(false, state, paste.Summary, paste.Progress.Bytes, paste.TotalBytes);
        }
    }

    private void EndTarget(TargetPaste paste, bool success, bool releaseIdle = false)
    {
        lock (_gate)
        {
            if (!_targets.Remove(paste.Id)) return;
            foreach (var range in _ranges.Values)
                if (ReferenceEquals(range.Paste, paste)) range.Response.TrySetResult(null);
            if (success || !releaseIdle || paste.Progress.Bytes != paste.TotalBytes)
                _channel.RaiseClipboardFileState(false, success ? ClipboardFileState.Completed : ClipboardFileState.Failed,
                    paste.Summary, paste.Progress.Bytes, paste.TotalBytes);
        }
        Send(MessageKind.RangeClose, paste.Revision, paste.Id);
    }

    private async Task ServeRangeAsync(uint revision, uint request, int entryIndex, long offset, int count, uint pasteId)
    {
        ClipboardFileSource? reader = null;
        SourcePaste? paste = null;
        bool started = false;
        bool opensPaste = entryIndex == OpenPasteEntry && offset == 0 && count == 0;
        bool dataRange = entryIndex >= 0 && offset >= 0 && count is > 0 and <= ClipboardPasteDownload.RangeSize;
        if ((opensPaste || dataRange) && pasteId != 0)
        {
            lock (_gate)
            {
                if (CanPublish && _outgoingRanges < MaxConcurrentRanges && !_closedSources.Contains((revision, pasteId)))
                {
                    if (!_sources.TryGetValue(pasteId, out paste) && opensPaste && _channel.HasClipboardPeer &&
                        _sources.Count < MaxConcurrentRanges * 4 && CurrentSelection(revision) is { Source: { } source })
                    {
                        _sources.Add(pasteId, paste = new SourcePaste(revision, source.Retain()));
                        started = true;
                    }
                    if (paste?.Revision == revision && (opensPaste || paste.Source.ContainsRange(entryIndex, offset, count)))
                    {
                        paste.LastReadAt = Environment.TickCount64;
                        paste.PendingRanges++;
                        _outgoingRanges++;
                        reader = paste.Source.Retain();
                    }
                }
            }
        }

        bool success = false;
        byte[] response = Encode(MessageKind.RangeData, revision, request);
        try
        {
            if (reader != null)
            {
                if (started)
                    _channel.RaiseClipboardFileState(true, ClipboardFileState.Downloading, paste!.Summary, totalBytes: paste.TotalBytes);
                Array.Resize(ref response, MessageSize + (opensPaste ? 1 : count));
                if (opensPaste) response[MessageSize] = PasteGranted;
                else await Task.Run(() => reader.ReadRange(entryIndex, offset, response.AsSpan(MessageSize))).ConfigureAwait(false);
                success = true;
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            _log?.Warn($"Clipboard file range could not be read: {ex.GetType().Name}");
            response = Encode(MessageKind.RangeData, revision, request);
        }

        bool sent = false;
        try
        {
            sent = await _channel.SendFileClipboardOfferAsync(
                response, () => !success || CanPublish).ConfigureAwait(false);
        }
        finally
        {
            if (reader != null)
            {
                reader.Dispose();
                lock (_gate)
                {
                    _outgoingRanges--;
                    paste!.PendingRanges--;
                    paste.LastReadAt = Environment.TickCount64;
                    if (_sources.TryGetValue(pasteId, out var current) && ReferenceEquals(current, paste))
                    {
                        if (!success || !sent)
                        {
                            if (!paste.Closed && !paste.ReportedTransfer)
                                _channel.RaiseClipboardFileState(true, ClipboardFileState.Failed,
                                    paste.Summary, paste.Progress.Bytes, paste.TotalBytes);
                        }
                        else if (!opensPaste && paste.Progress.Add(entryIndex, offset, count, paste.TotalBytes) && !paste.Closed)
                        {
                            paste.ReportedTransfer = paste.Progress.Bytes == paste.TotalBytes;
                            _channel.RaiseClipboardFileState(true,
                                paste.ReportedTransfer ? ClipboardFileState.Transferred : ClipboardFileState.Downloading,
                                paste.Summary, paste.Progress.Bytes, paste.TotalBytes);
                        }
                        if (paste.Closed && paste.PendingRanges == 0) FinishSource(pasteId, paste);
                    }
                }
            }
        }
    }

    private void CloseSource(uint revision, uint pasteId)
    {
        lock (_gate)
        {
            _closedSources.Enqueue((revision, pasteId));
            if (_closedSources.Count > MaxConcurrentRanges * 8) _closedSources.Dequeue();
            if (!_sources.TryGetValue(pasteId, out var paste) || paste.Revision != revision) return;
            paste.Closed = true;
            if (paste.PendingRanges == 0) FinishSource(pasteId, paste);
        }
    }

    private void FinishSource(uint pasteId, SourcePaste paste)
    {
        if (!_sources.Remove(pasteId)) return;
        paste.Source.Dispose();
        // Close carries no paste result. Successful range acknowledgments establish only byte delivery.
        var state = paste.TotalBytes > 0 && paste.Progress.Bytes == paste.TotalBytes
            ? ClipboardFileState.Transferred : ClipboardFileState.Released;
        if (!paste.ReportedTransfer)
            _channel.RaiseClipboardFileState(true, state, paste.Summary, paste.Progress.Bytes, paste.TotalBytes);
    }

    private Selection? CurrentSelection(uint revision) =>
        _selection is { } selection && selection.Revision == revision &&
        CanPublish && IsSelectionValid(selection)
            ? selection : null;

    private bool IsSelectionValid(Selection selection) => selection.Sequence == WindowsClipboardHelper.GetSequenceNumber();

    private void Send(MessageKind kind, uint revision, uint request = 0) =>
        _channel.SendFileClipboardMessage(Encode(kind, revision, request));

    private static byte[] Encode(MessageKind kind, uint revision, uint request = 0, int extraBytes = 0,
        ReadOnlySpan<byte> payload = default)
    {
        var message = new byte[MessageSize + payload.Length + extraBytes];
        message[0] = (byte)kind;
        BinaryPrimitives.WriteUInt32LittleEndian(message.AsSpan(1), revision);
        BinaryPrimitives.WriteUInt32LittleEndian(message.AsSpan(5), request);
        payload.CopyTo(message.AsSpan(MessageSize));
        return message;
    }

    private void ClearVirtualOffer(uint revision)
    {
        VirtualOffer? offer;
        lock (_gate)
        {
            if (_disposed || unchecked((int)(revision - _remoteRevision)) < 0) return;
            _remoteRevision = revision;
            offer = _virtualOffer;
            _virtualOffer = null;
        }
        if (offer?.Clipboard is not { } clipboard) return;
        ClearNativeClipboard(clipboard);
        _channel.RaiseClipboardFileState(false, ClipboardFileState.Unavailable, offer.Files.Summary);
    }

    private void ReapExpired(object? state)
    {
        uint withdrawn = 0;
        string? summary = null;
        TargetPaste[] expired;
        lock (_gate)
        {
            if (_disposed) return;
            long now = Environment.TickCount64;
            if (_selection is { } selection && (!CanPublish || !IsSelectionValid(selection)))
            {
                summary = selection.Source.Offer.Summary;
                DisposeSelection();
                withdrawn = ++_revision;
            }
            foreach (var entry in _sources.ToArray())
            {
                if (CanPublish && (entry.Value.PendingRanges > 0 || now - entry.Value.LastReadAt < PasteIdleMs)) continue;
                FinishSource(entry.Key, entry.Value);
            }
            expired = _targets.Values.Where(paste => !_canReceive() || now - paste.LastReadAt >= PasteIdleMs).ToArray();
        }
        if (withdrawn != 0)
        {
            Send(MessageKind.Withdraw, withdrawn);
            _channel.RaiseClipboardFileState(true, ClipboardFileState.Unavailable, summary ?? "");
        }
        foreach (var paste in expired) EndTarget(paste, false, releaseIdle: true);
    }

    public void Dispose()
    {
        WindowsVirtualClipboard? clipboard;
        lock (_gate)
        {
            if (_disposed) return;
            _disposed = true;
            _timer.Dispose();
            DisposeSelection();
            foreach (var source in _sources.Values) source.Source.Dispose();
            _sources.Clear();
            foreach (var range in _ranges.Values) range.Response.TrySetResult(null);
            _ranges.Clear();
            _targets.Clear();
            clipboard = _virtualOffer?.Clipboard;
            _virtualOffer = null;
        }
        if (clipboard != null) ClearNativeClipboard(clipboard);
    }

    private void ClearNativeClipboard(WindowsVirtualClipboard clipboard)
    {
        _ = _onClipboardThread?.Invoke(() => _channel.RunNativeFileClipboardWrite(() =>
        {
            clipboard.ClearIfCurrent();
            return true;
        }));
    }
}
