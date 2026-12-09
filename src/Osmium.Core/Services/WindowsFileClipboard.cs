using System.Buffers.Binary;
using Osmium.Core.Network;

namespace Osmium.Core.Services;

internal sealed class WindowsFileClipboard : IDisposable
{
    internal const int MessageSize = 9;
    private const int RangeRequestSize = 29;
    private const int PasteIdleMs = 120000;
    private const int MaxConcurrentRanges = 8;

    private enum MessageKind : byte { Offer = 1, Withdraw, Request, Unavailable, RangeRequest = 9, RangeData, RangeClose }

    private sealed record Selection(uint Revision, uint Sequence, long ExpiresAt, List<string> Paths,
        AuxTransferChannel.FileBatchBuildResult Batch);

    private sealed class VirtualOffer(uint revision, ClipboardFileOffer files)
    {
        public uint Revision { get; } = revision;
        public ClipboardFileOffer Files { get; } = files;
        public WindowsVirtualClipboard? Clipboard { get; set; }
    }

    private sealed record SourcePaste(uint Revision, string Summary, long TotalBytes, AuxTransferChannel.FileBatchReadStream Stream)
    {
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

    private sealed record PendingRange(TargetPaste Paste, int Length)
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
    private readonly Func<long> _outgoingLimit;
    private readonly Func<TimeSpan> _offerLifetime;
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
    private readonly Queue<uint> _batchRequests = new();
    private Selection? _selection;
    private VirtualOffer? _virtualOffer;
    private uint _revision;
    private uint _remoteRevision;
    private uint _nextRequest;
    private uint? _expiredSelection;
    private int _outgoingRanges;
    private bool _selectionSent;
    private volatile bool _disposed;

    internal WindowsFileClipboard(AuxTransferChannel channel, Func<long> outgoingLimit, Action<uint> clipboardWritten,
        LoggingService? log, Func<Func<bool>, Task<bool>>? onClipboardThread, Func<TimeSpan>? offerLifetime)
    {
        _channel = channel;
        _outgoingLimit = outgoingLimit;
        _offerLifetime = offerLifetime ?? (() => TimeSpan.FromMinutes(10));
        _clipboardWritten = clipboardWritten;
        _log = log;
        _onClipboardThread = onClipboardThread;
        _timer = new Timer(ReapExpired, null, 1000, 1000);
    }

    internal bool CanPublishNative => _onClipboardThread != null;
    internal bool CanPublish => !_disposed && _outgoingLimit() > 0;

    internal async Task<bool> PublishSelectionAsync(Func<bool> keepSending)
    {
        long limit = _outgoingLimit();
        if (_disposed || limit <= 0 || !keepSending()) return true;
        if (!_channel.PeerCanReceiveDemandClipboard) return false;

        uint sequence = WindowsClipboardHelper.GetSequenceNumber();
        lock (_gate)
        {
            if (_expiredSelection == sequence || _selectionSent && _selection?.Sequence == sequence) return true;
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
                _channel.RaiseClipboardFileState(true, ClipboardFileState.Unavailable, retired.Batch.SummaryName);
            }
            DisposeSelection();
            revision = ++_revision;
        }
        if (retiredRevision is uint withdrawn) Send(MessageKind.Withdraw, withdrawn);

        var batch = _channel.PrepareClipboardFileManifest(paths, limit);
        if (batch?.Stream == null)
        {
            lock (_gate)
            {
                if (_revision == revision)
                    _channel.RaiseClipboardFileState(true, ClipboardFileState.Unavailable, Path.GetFileName(paths.FirstOrDefault()) ?? "");
            }
            return false;
        }

        lock (_gate)
        {
            if (!CanSendFiles(batch.TotalFileBytes) || !keepSending() || _revision != revision ||
                WindowsClipboardHelper.GetSequenceNumber() != readSequence)
            {
                batch.Stream.Dispose();
                return true;
            }
            long lifetime = (long)Math.Clamp(_offerLifetime().TotalMilliseconds, 60000, 3600000);
            _selection = selection = new Selection(revision, readSequence, Environment.TickCount64 + lifetime, paths, batch);
        }

        bool SelectionIsCurrent() => keepSending() && CanSendFiles(batch.TotalFileBytes) &&
            ReferenceEquals(Volatile.Read(ref _selection), selection) &&
            WindowsClipboardHelper.GetSequenceNumber() == selection.Sequence;

        bool sent = await _channel.SendFileClipboardOfferAsync(
            Encode(MessageKind.Offer, revision, payload: batch.Stream.Manifest),
            SelectionIsCurrent).ConfigureAwait(false);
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
                    batch.SummaryName, totalBytes: batch.TotalFileBytes);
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
            summary = _selection.Batch.SummaryName;
            DisposeSelection();
            revision = ++_revision;
        }
        Send(MessageKind.Withdraw, revision);
        _channel.RaiseClipboardFileState(true, ClipboardFileState.Unavailable, summary);
    }

    private void DisposeSelection()
    {
        _selection?.Batch.Stream?.Dispose();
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
            case MessageKind.Offer when message.Length > MessageSize && request == 0 && _channel.PeerSupportsClipboardFileRanges:
                return PublishVirtualOfferAsync(revision, message.AsSpan(MessageSize), expectedSequence);
            case MessageKind.Withdraw when message.Length == MessageSize && request == 0:
                ClearVirtualOffer(revision);
                break;
            case MessageKind.Request when message.Length == MessageSize && request != 0:
                _ = ServeFileBatchRequestAsync(revision, request);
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
                        range.Response.TrySetResult(message.Length == MessageSize + range.Length ? message : null);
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

    private Task<bool> PublishVirtualOfferAsync(uint revision, ReadOnlySpan<byte> manifest, uint? expectedSequence)
    {
        if (ClipboardFileOffer.Read(manifest) is not { } files || _onClipboardThread == null) return Task.FromResult(false);
        return _onClipboardThread(() =>
        {
            lock (_gate)
            {
                if (_disposed || !CanReceiveFiles(files.TotalBytes)) return false;
                if (unchecked((int)(revision - _remoteRevision)) <= 0) return true;
                if (expectedSequence is not uint expected || WindowsClipboardHelper.GetSequenceNumber() != expected) return true;

                var offer = new VirtualOffer(revision, files);
                var clipboard = new WindowsVirtualClipboard(files, () => BeginDemand(offer), success =>
                {
                    if (!_disposed)
                        _channel.RaiseClipboardFileState(false, success ? ClipboardFileState.Completed : ClipboardFileState.Failed,
                            files.Summary);
                });
                if (!clipboard.Publish()) return false;
                offer.Clipboard = clipboard;
                _virtualOffer = offer;
                _remoteRevision = revision;
                _clipboardWritten(WindowsClipboardHelper.GetSequenceNumber());
                _channel.RaiseClipboardFileState(false, ClipboardFileState.Available, files.Summary, totalBytes: files.TotalBytes);
                return true;
            }
        });
    }

    private ClipboardPasteDownload? BeginDemand(VirtualOffer offer)
    {
        TargetPaste paste;
        lock (_gate)
        {
            if (_disposed || !CanReceiveFiles(offer.Files.TotalBytes) || _targets.Count >= MaxConcurrentRanges * 4 ||
                _virtualOffer != offer || offer.Clipboard?.IsCurrent != true) return null;
            paste = new TargetPaste(offer.Revision, NextRequest(), offer.Files.Summary, offer.Files.TotalBytes);
            _targets.Add(paste.Id, paste);
        }
        _channel.RaiseClipboardFileState(false, ClipboardFileState.Downloading, paste.Summary, totalBytes: paste.TotalBytes);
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
        var range = new PendingRange(paste, count);
        lock (_gate)
        {
            if (_disposed || !CanReceiveFiles(paste.TotalBytes) || !_targets.ContainsKey(paste.Id))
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
        AuxTransferChannel.FileBatchReadStream? reader = null;
        SourcePaste? paste = null;
        bool started = false;
        if (entryIndex >= 0 && offset >= 0 && count is > 0 and <= ClipboardPasteDownload.RangeSize && pasteId != 0)
        {
            lock (_gate)
            {
                if (CanPublish && _outgoingRanges < MaxConcurrentRanges && !_closedSources.Contains((revision, pasteId)))
                {
                    if (!_sources.TryGetValue(pasteId, out paste) && _sources.Count < MaxConcurrentRanges * 4 &&
                        CurrentSelection(revision) is { Batch: { Stream: { } stream } batch } &&
                        stream.ContainsRange(entryIndex, offset, count))
                    {
                        _sources.Add(pasteId, paste = new SourcePaste(revision, batch.SummaryName, batch.TotalFileBytes, stream.Fork()));
                        started = true;
                    }
                    if (paste?.Revision == revision && CanSendFiles(paste.TotalBytes) && paste.Stream.ContainsRange(entryIndex, offset, count))
                    {
                        paste.LastReadAt = Environment.TickCount64;
                        paste.PendingRanges++;
                        _outgoingRanges++;
                        reader = paste.Stream.Fork();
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
                Array.Resize(ref response, MessageSize + count);
                await Task.Run(() => reader.ReadRange(entryIndex, offset, response.AsSpan(MessageSize))).ConfigureAwait(false);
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
                response, () => !success || CanSendFiles(paste!.TotalBytes)).ConfigureAwait(false);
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
                        else if (paste.Progress.Add(entryIndex, offset, count, paste.TotalBytes) && !paste.Closed)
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
        paste.Stream.Dispose();
        // Close carries no paste result. Successful range acknowledgments establish only byte delivery.
        var state = paste.Progress.Bytes == paste.TotalBytes ? ClipboardFileState.Transferred : ClipboardFileState.Released;
        if (!paste.ReportedTransfer)
            _channel.RaiseClipboardFileState(true, state, paste.Summary, paste.Progress.Bytes, paste.TotalBytes);
    }

    private Selection? CurrentSelection(uint revision) =>
        _selection is { } selection && selection.Revision == revision &&
        CanSendFiles(selection.Batch.TotalFileBytes) && IsSelectionValid(selection)
            ? selection : null;

    private bool IsSelectionValid(Selection selection) =>
        Environment.TickCount64 < selection.ExpiresAt && selection.Sequence == WindowsClipboardHelper.GetSequenceNumber();

    private async Task ServeFileBatchRequestAsync(uint revision, uint request)
    {
        Selection? selection;
        AuxTransferChannel.FileBatchBuildResult? prepared = null;
        lock (_gate)
        {
            if (_batchRequests.Contains(request)) return;
            _batchRequests.Enqueue(request);
            if (_batchRequests.Count > 64) _batchRequests.Dequeue();
            selection = CanPublish ? CurrentSelection(revision) : null;
            if (selection?.Batch.Stream is { } stream) prepared = selection.Batch with { Stream = stream.Fork() };
        }
        try
        {
            if (selection == null || prepared == null ||
                !await _channel.StartSendFilesAsync(selection.Paths, _outgoingLimit(), request,
                    () => CanSendFiles(prepared.TotalFileBytes), () => CanSendFiles(prepared.TotalFileBytes),
                    prepared: prepared).ConfigureAwait(false))
                Send(MessageKind.Unavailable, revision, request);
        }
        finally
        {
            prepared?.Stream?.Dispose();
        }
    }

    internal void ReceiveFiles(IReadOnlyList<string> roots, uint? expectedSequence)
    {
        lock (_gate)
        {
            if (!_disposed && CanReceiveFiles() && expectedSequence is uint expected)
                WindowsClipboardHelper.TrySetDropFiles(roots, _clipboardWritten, expected);
        }
    }

    private bool CanReceiveFiles(long totalBytes = 0) =>
        _channel.ValidateIncomingTransfer?.Invoke(AuxTransferType.FileBatch, totalBytes) == AuxTransferRejectReason.None;

    private bool CanSendFiles(long totalBytes)
    {
        long limit = _outgoingLimit();
        return !_disposed && limit > 0 && totalBytes <= limit;
    }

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
        _ = _onClipboardThread?.Invoke(() => { clipboard.ClearIfCurrent(); return true; });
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
            if (_selection is { } selection && (!CanSendFiles(selection.Batch.TotalFileBytes) || !IsSelectionValid(selection)))
            {
                if (now >= selection.ExpiresAt) _expiredSelection = selection.Sequence;
                summary = selection.Batch.SummaryName;
                DisposeSelection();
                withdrawn = ++_revision;
            }
            foreach (var entry in _sources.ToArray())
            {
                if (CanSendFiles(entry.Value.TotalBytes) && (entry.Value.PendingRanges > 0 || now - entry.Value.LastReadAt < PasteIdleMs)) continue;
                FinishSource(entry.Key, entry.Value);
            }
            expired = _targets.Values.Where(paste => !CanReceiveFiles(paste.TotalBytes) || now - paste.LastReadAt >= PasteIdleMs).ToArray();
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
            foreach (var source in _sources.Values) source.Stream.Dispose();
            _sources.Clear();
            foreach (var range in _ranges.Values) range.Response.TrySetResult(null);
            _ranges.Clear();
            _targets.Clear();
            clipboard = _virtualOffer?.Clipboard;
            _virtualOffer = null;
        }
        if (clipboard != null) _ = _onClipboardThread?.Invoke(() => { clipboard.ClearIfCurrent(); return true; });
    }
}
