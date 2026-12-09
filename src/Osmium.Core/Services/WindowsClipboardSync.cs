using System.Buffers.Binary;
using System.Text;
using System.Text.Json;
using Osmium.Core.Network;

namespace Osmium.Core.Services;

public sealed record ClipboardContentOffer(uint Revision, AuxTransferType Type, long Size);

public enum ClipboardContentState { Available, Downloading, Completed, Expired, Cancelled, Unavailable }

public sealed class WindowsClipboardSync(
    AuxTransferChannel channel, Func<bool> isActive, Func<bool> canShare, Func<bool> imagesEnabled, Func<long> maxBytes,
    Func<bool>? canWatch = null, Func<TimeSpan>? offerLifetime = null)
{
    internal const int MaxContentBytes = 64 * 1024 * 1024;
    private const int MiB = 1024 * 1024;
    internal const int MaxControlBytes = 128;
    private const int MaxAttempts = 3;
    private const int RequestStartTimeoutMs = 12000;
    private const int HeaderSize = 9;

    private enum MessageKind : byte { Offer = 5, Request, Withdraw, Unavailable }

    private sealed record LocalOffer(ClipboardContentOffer Info, uint Sequence, long ExpiresAt);

    private sealed class ContentRequest(ClipboardContentOffer offer, uint id, uint sequence)
    {
        public ClipboardContentOffer Offer { get; } = offer;
        public uint Id { get; } = id;
        public uint Sequence { get; } = sequence;
        public long StartDeadline { get; } = Environment.TickCount64 + RequestStartTimeoutMs;
        public uint TransferId { get; set; }
    }

    private readonly object _gate = new();
    private readonly HashSet<uint> _serving = [];
    private readonly Queue<uint> _servedRequests = new();
    private LocalOffer? _localOffer;
    private ClipboardContentOffer? _remoteOffer;
    private long _remoteExpiresAt;
    private ContentRequest? _request;
    private uint _localRevision;
    private uint _remoteRevision;
    private uint _nextRequest;
    private uint _visibleOutgoingRequestId;
    private Timer? _watch;
    private uint? _scheduledSequence;
    private bool _scheduledWithSharing;
    private int _generation;
    private volatile bool _stopped;
    private long _remoteWriteSequence = -1;

    public event Action<ClipboardContentOffer?, ClipboardContentState>? ContentOfferChanged;
    public event Action<bool, ClipboardContentState>? ContentTransferChanged;
    public event Action<bool, long, long>? ContentTransferProgress;

    internal int AutoLimitMb => (int)Math.Clamp(maxBytes() / MiB, 0, 64);
    private long ExpiresAt => Environment.TickCount64 +
        (long)(offerLifetime?.Invoke() ?? TimeSpan.FromMinutes(10)).TotalMilliseconds;
    private bool CanShareContent => !_stopped && isActive() && canShare();

    public void RecordRemoteWrite(uint sequence) => Volatile.Write(ref _remoteWriteSequence, sequence);
    public bool IsOwnWrite(uint sequence) => sequence == Volatile.Read(ref _remoteWriteSequence);

    public void Bind()
    {
        channel.WriteClipboardText = (text, sequence) =>
            WriteRemote(sequence, expected => WindowsClipboardHelper.TrySetText(text, RecordRemoteWrite, expected));
        channel.WriteClipboardHtml = (plain, html, sequence) =>
            WriteRemote(sequence, expected => WindowsClipboardHelper.TrySetHtml(plain, html, RecordRemoteWrite, expected));
        channel.WriteClipboardImage = (dib, sequence) => imagesEnabled() &&
            WriteRemote(sequence, expected => WindowsClipboardHelper.TrySetDib(dib, RecordRemoteWrite, expected));
        channel.AttachWindowsClipboardContent(this);
        _watch = new Timer(_ => ExpireOffers(), null, 1000, 1000);
    }

    private bool WriteRemote(uint? expected, Func<uint, bool> write) =>
        CanShareContent && expected is uint sequence && write(sequence);

    public void Check(bool refresh = false, bool refreshFiles = false)
    {
        ExpireOffers();
        if (_stopped || !isActive() || canWatch?.Invoke() == false) return;
        lock (_gate)
        {
            uint sequence = WindowsClipboardHelper.GetSequenceNumber();
            if (_stopped || IsOwnWrite(sequence) || WindowsClipboardHelper.HasRemoteOrigin()) return;

            bool hasFiles = WindowsClipboardHelper.HasFileClipboard();
            bool sharing = canShare();
            if (!refresh && !(refreshFiles && hasFiles) && _scheduledSequence == sequence &&
                _scheduledWithSharing == sharing) return;

            _scheduledSequence = sequence;
            _scheduledWithSharing = sharing;
            int generation = Interlocked.Increment(ref _generation);
            _ = Task.Run(() => SyncAsync(generation, sequence, hasFiles));
        }
    }

    public void Stop()
    {
        lock (_gate)
        {
            if (_stopped) return;
            _stopped = true;
            Interlocked.Increment(ref _generation);
            _watch?.Dispose();
            _watch = null;
            _localOffer = null;
            _remoteOffer = null;
            _request = null;
        }
    }

    private async Task SyncAsync(int generation, uint sequence, bool hasFiles)
    {
        bool IsCurrent() => generation == Volatile.Read(ref _generation) && !_stopped && isActive() &&
            !IsOwnWrite(sequence);
        bool CanSendSnapshot() => IsCurrent() && canShare() && WindowsClipboardHelper.GetSequenceNumber() == sequence;

        try
        {
            for (int attempt = 1; attempt < MaxAttempts && !channel.ClipboardCapabilitiesKnown; attempt++)
            {
                if (!IsCurrent()) return;
                await Task.Delay(100 * attempt).ConfigureAwait(false);
            }

            if (hasFiles)
            {
                for (int attempt = 1; attempt <= MaxAttempts; attempt++)
                {
                    if (!IsCurrent() || WindowsClipboardHelper.GetSequenceNumber() != sequence) return;
                    if (await channel.PublishWindowsFileClipboardAsync(IsCurrent).ConfigureAwait(false)) return;
                    if (attempt < MaxAttempts) await Task.Delay(150 * attempt).ConfigureAwait(false);
                }

                if (IsCurrent() && WindowsClipboardHelper.GetSequenceNumber() == sequence)
                    channel.LogClipboardFailure("file selection could not be read or sent");
                return;
            }

            if (!IsCurrent()) return;
            channel.WithdrawWindowsFileClipboard(IsCurrent);
            if (!CanSendSnapshot()) return;

            bool hasText = WindowsClipboardHelper.HasUnicodeText();
            bool hasHtml = channel.PeerSupportsClipboardHtml && WindowsClipboardHelper.HasHtml();
            var type = hasHtml ? AuxTransferType.ClipboardHtml : hasText ? AuxTransferType.ClipboardText
                : AuxTransferType.ClipboardImage;
            if (!hasHtml && !hasText && (!imagesEnabled() || !WindowsClipboardHelper.HasDibImage())) return;

            bool demand = channel.PeerSupportsClipboardContentDemand;
            byte[]? payload = null;
            for (int attempt = 1; attempt <= MaxAttempts; attempt++)
            {
                if (!CanSendSnapshot()) return;
                payload = ReadPayload(type, hasText);
                if (payload != null) break;
                if (attempt < MaxAttempts) await Task.Delay(60 * attempt).ConfigureAwait(false);
            }

            if (!CanSendSnapshot())
            {
                if (IsCurrent()) Check();
                return;
            }

            long autoLimit = (long)AutoLimitMb * MiB;
            autoLimit = Math.Min(autoLimit, (long)channel.PeerClipboardAutoLimitMb * MiB);
            if (payload is { Length: 0 }) return;
            if (payload is { Length: > MaxContentBytes })
            {
                TransferStateChanged(true, ClipboardContentState.Unavailable);
                return;
            }

            if (payload == null || payload.Length > autoLimit)
            {
                if (demand)
                {
                    long size = payload?.LongLength ?? -1;
                    payload = null;
                    await PublishOfferAsync(type, size, sequence, CanSendSnapshot).ConfigureAwait(false);
                }
                else if (payload != null)
                    channel.ReportClipboardTooLarge(type, payload.Length);
                else
                    channel.LogClipboardFailure("could not read the selected format");
                return;
            }

            TransferStateChanged(true, ClipboardContentState.Downloading);
            Volatile.Write(ref _visibleOutgoingRequestId, 0);
            OnOutgoingProgress(0, 0, payload.LongLength);
            for (int attempt = 1; attempt <= MaxAttempts; attempt++)
            {
                Task<ClipboardContentState> pending;
                lock (_gate)
                {
                    if (!CanSendSnapshot()) return;
                    pending = channel.SendClipboardAsync(type, payload, CanSendSnapshot);
                }
                var result = await pending.ConfigureAwait(false);
                if (result != ClipboardContentState.Unavailable)
                {
                    if (CanSendSnapshot()) TransferStateChanged(true, result);
                    return;
                }
                if (attempt < MaxAttempts) await Task.Delay(150 * attempt).ConfigureAwait(false);
            }
            if (CanSendSnapshot()) TransferStateChanged(true, ClipboardContentState.Unavailable);
        }
        catch (ObjectDisposedException)
        {
            // The session can close during a read or transfer.
        }
    }

    private static byte[]? ReadPayload(AuxTransferType type, bool hasText)
    {
        if (type == AuxTransferType.ClipboardImage)
            return WindowsClipboardHelper.TryReadDib(MaxContentBytes, out var dib)
                ? WindowsClipboardHelper.CompressDib(dib) : null;

        string plain = string.Empty;
        if (hasText && !WindowsClipboardHelper.TryReadText(out plain, 2 * MaxContentBytes + sizeof(char))) return null;
        if (type == AuxTransferType.ClipboardText)
            return hasText ? Encoding.UTF8.GetBytes(plain) : null;
        return WindowsClipboardHelper.TryReadHtml(MaxContentBytes, out string html)
            ? JsonSerializer.SerializeToUtf8Bytes([plain, html], ClipboardWireJsonContext.Default.StringArray)
            : null;
    }

    private async Task PublishOfferAsync(AuxTransferType type, long size, uint sequence, Func<bool> mayPublish)
    {
        LocalOffer offer;
        lock (_gate)
        {
            if (!mayPublish()) return;
            if (_localOffer is { } existing && existing.Sequence == sequence && existing.Info.Type == type)
                return;
            uint revision = NextId(ref _localRevision);
            offer = new LocalOffer(new ClipboardContentOffer(revision, type, size),
                sequence, ExpiresAt);
            _localOffer = offer;
        }

        string format = type switch
        {
            AuxTransferType.ClipboardText => "text",
            AuxTransferType.ClipboardHtml => "html",
            _ => "image"
        };
        byte[] metadata = Encoding.UTF8.GetBytes(FormattableString.Invariant(
            $"{{\"type\":\"{format}\",\"size\":{offer.Info.Size}}}"));
        bool sent = await channel.SendFileClipboardOfferAsync(
            Encode(MessageKind.Offer, offer.Info.Revision, 0, metadata),
            () => CanShareContent && ReferenceEquals(Volatile.Read(ref _localOffer), offer)).ConfigureAwait(false);
        if (sent)
        {
            if (ReferenceEquals(Volatile.Read(ref _localOffer), offer))
                TransferStateChanged(true, ClipboardContentState.Available);
            return;
        }

        lock (_gate)
        {
            if (_localOffer != offer) return;
            _localOffer = null;
        }
    }

    internal static bool IsContentControl(byte kind) => kind is >= (byte)MessageKind.Offer and <= (byte)MessageKind.Unavailable;

    internal static bool IsContentOffer(byte kind) => kind == (byte)MessageKind.Offer;

    internal bool HandleContentControl(byte[] message, out bool changedOffer)
    {
        changedOffer = false;
        if (_stopped || !channel.PeerSupportsClipboardContentDemand || message.Length < HeaderSize ||
            message.Length > MaxControlBytes) return false;
        var kind = (MessageKind)message[0];
        uint revision = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(1));
        uint request = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(5));
        if (revision == 0 || kind != MessageKind.Offer && message.Length != HeaderSize) return false;

        switch (kind)
        {
            case MessageKind.Offer when request == 0 && TryReadOffer(revision, message.AsMemory(HeaderSize)) is { } offer:
                lock (_gate)
                {
                    if (unchecked((int)(revision - _remoteRevision)) <= 0) return true;
                    _remoteRevision = revision;
                    changedOffer = true;
                    _remoteOffer = CanShareContent && (offer.Type != AuxTransferType.ClipboardImage || imagesEnabled())
                        ? offer : null;
                    _remoteExpiresAt = ExpiresAt;
                    if (_request == null)
                        OfferChanged(_remoteOffer, _remoteOffer != null ? ClipboardContentState.Available : ClipboardContentState.Unavailable);
                }
                return true;
            case MessageKind.Request when request != 0:
                _ = Task.Run(() => ServeRequestAsync(revision, request));
                return true;
            case MessageKind.Withdraw when request == 0:
                lock (_gate)
                {
                    if (unchecked((int)(revision - _remoteRevision)) < 0) return true;
                    _remoteRevision = revision;
                    changedOffer = true;
                    if (_remoteOffer is { } withdrawn)
                    {
                        _remoteOffer = null;
                        if (_request?.Offer != withdrawn)
                            OfferChanged(withdrawn, ClipboardContentState.Expired);
                    }
                }
                return true;
            case MessageKind.Unavailable when request != 0:
                lock (_gate)
                    if (_request is { } pending && pending.Id == request && pending.Offer.Revision == revision &&
                        pending.TransferId == 0)
                        FinishRequest(pending, succeeded: false);
                return true;
            default:
                return false;
        }
    }

    private static ClipboardContentOffer? TryReadOffer(uint revision, ReadOnlyMemory<byte> bytes)
    {
        try
        {
            using var json = JsonDocument.Parse(bytes);
            if (json.RootElement.ValueKind != JsonValueKind.Object ||
                !json.RootElement.TryGetProperty("type", out var type) || type.ValueKind != JsonValueKind.String ||
                !json.RootElement.TryGetProperty("size", out var size) || size.ValueKind != JsonValueKind.Number ||
                !size.TryGetInt64(out long length) || length != -1 && (length <= 0 || length > MaxContentBytes)) return null;

            return type.GetString() switch
            {
                "text" => new ClipboardContentOffer(revision, AuxTransferType.ClipboardText, length),
                "html" => new ClipboardContentOffer(revision, AuxTransferType.ClipboardHtml, length),
                "image" => new ClipboardContentOffer(revision, AuxTransferType.ClipboardImage, length),
                _ => null
            };
        }
        catch (JsonException)
        {
            return null;
        }
    }

    public bool RequestContent(uint revision)
    {
        lock (_gate)
        {
            if (!CanShareContent || _request != null || _remoteOffer is not { } offer ||
                offer.Revision != revision || Environment.TickCount64 >= _remoteExpiresAt ||
                offer.Type == AuxTransferType.ClipboardImage && !imagesEnabled()) return false;
            uint id = NextId(ref _nextRequest);
            _request = new ContentRequest(offer, id, WindowsClipboardHelper.GetSequenceNumber());
            OfferChanged(offer, ClipboardContentState.Downloading);
            TransferStateChanged(false, ClipboardContentState.Downloading);
            if (channel.SendFileClipboardMessage(Encode(MessageKind.Request, revision, id))) return true;
            FinishRequest(_request, succeeded: false);
            return false;
        }
    }

    private async Task ServeRequestAsync(uint revision, uint request)
    {
        LocalOffer? offer;
        lock (_gate)
        {
            if (_stopped || _servedRequests.Contains(request) || _serving.Contains(request)) return;
            offer = _localOffer;
            if (!CanShareContent || offer?.Info.Revision != revision || Environment.TickCount64 >= offer.ExpiresAt ||
                offer.Sequence != WindowsClipboardHelper.GetSequenceNumber() || _serving.Count != 0)
            {
                channel.SendFileClipboardMessage(Encode(MessageKind.Unavailable, revision, request));
                return;
            }
            _serving.Add(request);
        }

        bool delivered = false;
        try
        {
            if (offer.Info.Size > MaxContentBytes) return;
            byte[]? payload = ReadPayload(offer.Info.Type, WindowsClipboardHelper.HasUnicodeText());
            if (payload is not { Length: > 0 and <= MaxContentBytes } ||
                offer.Info.Size >= 0 && offer.Info.Size != payload.Length ||
                WindowsClipboardHelper.GetSequenceNumber() != offer.Sequence)
                return;

            if (ReferenceEquals(Volatile.Read(ref _localOffer), offer))
            {
                TransferStateChanged(true, ClipboardContentState.Downloading);
                Volatile.Write(ref _visibleOutgoingRequestId, request);
                OnOutgoingProgress(request, 0, payload.LongLength);
            }
            var result = await channel.SendClipboardAsync(offer.Info.Type, payload, () => CanShareContent, request)
                .ConfigureAwait(false);
            delivered = result != ClipboardContentState.Unavailable;
            if (ReferenceEquals(Volatile.Read(ref _localOffer), offer))
                TransferStateChanged(true, result);
        }
        catch (ObjectDisposedException)
        {
        }
        finally
        {
            lock (_gate)
            {
                _serving.Remove(request);
                _servedRequests.Enqueue(request);
                if (_servedRequests.Count > 64) _servedRequests.Dequeue();
            }
            if (!delivered && !_stopped)
                channel.SendFileClipboardMessage(Encode(MessageKind.Unavailable, revision, request));
        }
    }

    internal AuxTransferRejectReason ValidateIncoming(AuxTransferType type, long bytes, bool isDemand, uint requestId, uint transferId)
    {
        if (!CanShareContent || type == AuxTransferType.ClipboardImage && !imagesEnabled())
            return AuxTransferRejectReason.Disabled;
        if (!isDemand)
        {
            long limit = (long)Math.Min(AutoLimitMb, channel.PeerClipboardAutoLimitMb) * MiB;
            return bytes > 0 && bytes <= limit ? AuxTransferRejectReason.None : AuxTransferRejectReason.TooLarge;
        }
        if (!channel.PeerSupportsClipboardContentDemand || requestId == 0) return AuxTransferRejectReason.Disabled;
        lock (_gate)
        {
            if (_request is not { } request || request.Id != requestId ||
                request.Offer.Type != type || request.TransferId != 0 && request.TransferId != transferId)
                return AuxTransferRejectReason.Cancelled;
            if (bytes <= 0 || bytes > MaxContentBytes || request.Offer.Size >= 0 && request.Offer.Size != bytes)
                return AuxTransferRejectReason.TooLarge;
        }
        return AuxTransferRejectReason.None;
    }

    internal uint? AcceptRequestTransfer(uint requestId, uint transferId)
    {
        lock (_gate)
        {
            if (_request is not { } request || request.Id != requestId ||
                request.TransferId != 0 && request.TransferId != transferId ||
                !CanShareContent || Environment.TickCount64 >= request.StartDeadline ||
                WindowsClipboardHelper.GetSequenceNumber() != request.Sequence) return null;
            request.TransferId = transferId;
            return request.Sequence;
        }
    }

    internal bool WriteRequested(uint requestId, uint transferId, AuxTransferType type, byte[] payload)
    {
        lock (_gate)
        {
            if (_request is not { } request || request.Id != requestId ||
                request.TransferId != transferId || !CanShareContent) return false;
            uint expected = request.Sequence;
            return type switch
            {
                AuxTransferType.ClipboardText =>
                    WindowsClipboardHelper.TrySetText(Encoding.UTF8.GetString(payload), RecordRemoteWrite, expected),
                AuxTransferType.ClipboardHtml when
                    JsonSerializer.Deserialize(payload, ClipboardWireJsonContext.Default.StringArray) is [string plain, string html] =>
                    WindowsClipboardHelper.TrySetHtml(plain, html, RecordRemoteWrite, expected),
                AuxTransferType.ClipboardImage when imagesEnabled() &&
                    WindowsClipboardHelper.DecompressDib(payload, MaxContentBytes) is { Length: >= 40 } dib =>
                    WindowsClipboardHelper.TrySetDib(dib, RecordRemoteWrite, expected),
                _ => false
            };
        }
    }

    internal void OnIncomingProgress(uint requestId, long received, long total)
    {
        if ((Volatile.Read(ref _request)?.Id ?? 0) != requestId) return;
        OnProgress(false, received, total, start: requestId == 0 && received == 0);
    }

    internal void OnOutgoingProgress(uint requestId, long sent, long total)
    {
        if (Volatile.Read(ref _visibleOutgoingRequestId) == requestId) OnProgress(true, sent, total);
    }

    internal void OnIncomingFinished(uint requestId, uint transferId, bool succeeded, bool superseded = false)
    {
        if (requestId == 0)
        {
            if (Volatile.Read(ref _request) == null)
                TransferStateChanged(false, GetFinalState(succeeded, superseded));
            return;
        }
        lock (_gate)
            if (_request is { } request && request.Id == requestId && request.TransferId == transferId)
                FinishRequest(request, succeeded, superseded);
    }

    private static ClipboardContentState GetFinalState(bool succeeded, bool cancelled) => succeeded
        ? ClipboardContentState.Completed
        : cancelled ? ClipboardContentState.Cancelled : ClipboardContentState.Unavailable;

    private void FinishRequest(ContentRequest request, bool succeeded, bool cancelled = false)
    {
        _request = null;
        var state = GetFinalState(succeeded, cancelled);
        OfferChanged(request.Offer, state);
        TransferStateChanged(false, state);
        if (_remoteOffer != null && _remoteOffer != request.Offer && CanShareContent)
            OfferChanged(_remoteOffer, ClipboardContentState.Available);
    }

    private void ExpireOffers()
    {
        uint transferToCancel = 0;
        lock (_gate)
        {
            if (_stopped) return;
            bool enabled = CanShareContent;
            long now = Environment.TickCount64;
            if (_localOffer is { } local && (!enabled || now >= local.ExpiresAt ||
                WindowsClipboardHelper.GetSequenceNumber() != local.Sequence))
            {
                _localOffer = null;
                channel.SendFileClipboardMessage(Encode(MessageKind.Withdraw, NextId(ref _localRevision), 0));
                if (_serving.Count == 0)
                    TransferStateChanged(true, now >= local.ExpiresAt ? ClipboardContentState.Expired : ClipboardContentState.Cancelled);
            }
            if (_remoteOffer is { } remote && (!enabled || now >= _remoteExpiresAt))
            {
                _remoteOffer = null;
                if (_request?.Offer != remote)
                    OfferChanged(remote, enabled ? ClipboardContentState.Expired : ClipboardContentState.Cancelled);
            }
            if (_request is { } request && (!enabled || request.TransferId == 0 && now >= request.StartDeadline))
            {
                transferToCancel = request.TransferId;
                FinishRequest(request, succeeded: false, cancelled: !enabled);
            }
        }
        if (transferToCancel != 0) channel.CancelIncomingContent(transferToCancel);
    }

    private void OfferChanged(ClipboardContentOffer? offer, ClipboardContentState state)
    {
        try { ContentOfferChanged?.Invoke(offer, state); }
        catch { }
    }

    private void TransferStateChanged(bool outgoing, ClipboardContentState state)
    {
        try { ContentTransferChanged?.Invoke(outgoing, state); }
        catch { }
    }

    private void OnProgress(bool outgoing, long transferred, long total, bool start = false)
    {
        if (start) TransferStateChanged(outgoing, ClipboardContentState.Downloading);
        try { ContentTransferProgress?.Invoke(outgoing, transferred, total); }
        catch { }
    }

    private static uint NextId(ref uint value) => ++value != 0 ? value : ++value;

    private static byte[] Encode(MessageKind kind, uint revision, uint request, byte[]? data = null)
    {
        byte[] message = new byte[HeaderSize + (data?.Length ?? 0)];
        message[0] = (byte)kind;
        BinaryPrimitives.WriteUInt32LittleEndian(message.AsSpan(1), revision);
        BinaryPrimitives.WriteUInt32LittleEndian(message.AsSpan(5), request);
        data?.CopyTo(message, HeaderSize);
        return message;
    }
}