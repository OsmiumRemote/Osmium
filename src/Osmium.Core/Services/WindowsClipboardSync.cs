using System.Buffers.Binary;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using Osmium.Core.Network;

namespace Osmium.Core.Services;

public sealed record ClipboardContentOffer(uint Revision, AuxTransferType Type, long Size)
{
    internal ClipboardRawFormat[]? RawManifest { get; init; }
}

public enum ClipboardContentState { Available, Downloading, Completed, Expired, Cancelled, Unavailable }

public sealed class WindowsClipboardSync(
    AuxTransferChannel channel, Func<bool> isActive, Func<bool> canShare, Func<bool> imagesEnabled, Func<long> maxBytes,
    Func<bool>? canWatch = null, Func<TimeSpan>? offerLifetime = null)
{
    internal const int MaxContentBytes = 64 * 1024 * 1024;
    private const int MiB = 1024 * 1024;
    private const int MaxAttempts = 3;
    private const int RequestStartTimeoutMs = 12000;
    private const int HeaderSize = 9;

    private enum MessageKind : byte { Withdraw = 7, Unavailable, RawOffer = 12, RawRequest }

    private sealed record LocalOffer(uint Revision, uint Sequence, long ExpiresAt, ClipboardRawSource RawSource,
        byte[] Metadata, int BodySize)
    {
        public bool WasRequested { get; set; }
    }

    private sealed class ContentRequest(ClipboardContentOffer offer, uint id, uint sequence)
    {
        public ClipboardContentOffer Offer { get; } = offer;
        public uint Id { get; } = id;
        public uint Sequence { get; } = sequence;
        public long StartDeadline { get; } = Environment.TickCount64 + RequestStartTimeoutMs;
        public uint TransferId { get; set; }
    }

    private readonly object _gate = new();
    private uint _lastServedRequest;
    private int _activeServes;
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

    internal int AutoLimitMb => (int)Math.Clamp(maxBytes() / MiB, 0, 64);
    private long InlineLimit => (long)Math.Min(AutoLimitMb, channel.PeerClipboardAutoLimitMb) * MiB;
    private long ExpiresAt => Environment.TickCount64 +
        (long)(offerLifetime?.Invoke() ?? TimeSpan.FromMinutes(10)).TotalMilliseconds;
    private bool CanShareContent => !_stopped && isActive() && canShare();

    public void RecordRemoteWrite(uint sequence) => Volatile.Write(ref _remoteWriteSequence, sequence);
    public bool IsOwnWrite(uint sequence) => sequence == Volatile.Read(ref _remoteWriteSequence);

    public void Bind()
    {
        channel.AttachWindowsClipboardContent(this);
        _watch = new Timer(_ => ExpireOffers(), null, 1000, 1000);
    }

    internal bool WriteContent(AuxTransferType type, byte[] payload, uint? expectedSequence)
    {
        if (expectedSequence is not uint sequence) return false;
        switch (type)
        {
            case AuxTransferType.ClipboardRaw:
                return CanShareContent && ClipboardRaw.ReadPacket(payload) is { } bundle && bundle.Body.Length <= InlineLimit &&
                    WindowsClipboardHelper.WriteRawClipboard(bundle, sequence, imagesEnabled(), RecordRemoteWrite);
            case AuxTransferType.ClipboardText:
                var text = Encoding.UTF8.GetString(payload);
                return CanShareContent && WindowsClipboardHelper.TrySetText(text, RecordRemoteWrite, sequence);
            case AuxTransferType.ClipboardHtml:
                return JsonSerializer.Deserialize(payload, ClipboardWireJsonContext.Default.StringArray) is [string plain, string html] &&
                    CanShareContent && WindowsClipboardHelper.TrySetHtml(plain, html, RecordRemoteWrite, sequence);
            default:
                return false;
        }
    }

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
            if (!CanSendSnapshot() || !channel.ClipboardCapabilitiesKnown) return;

            if (channel.PeerSupportsRawClipboard)
            {
                ClipboardRawSource? raw = null;
                for (int attempt = 1; attempt <= MaxAttempts && CanSendSnapshot(); attempt++)
                {
                    raw = WindowsClipboardHelper.ReadRawClipboard(sequence, imagesEnabled());
                    if (raw != null) break;
                    if (attempt < MaxAttempts) await Task.Delay(60 * attempt).ConfigureAwait(false);
                }
                if (raw != null && CanSendSnapshot())
                    await SendRawCopyAsync(raw, sequence, CanSendSnapshot).ConfigureAwait(false);
                else if (CanSendSnapshot() && (WindowsClipboardHelper.HasUnicodeText() || WindowsClipboardHelper.HasHtml() ||
                    imagesEnabled() && WindowsClipboardHelper.HasDibImage()))
                    TransferStateChanged(true, ClipboardContentState.Unavailable);
                if (IsCurrent() && WindowsClipboardHelper.GetSequenceNumber() != sequence) Check();
                return;
            }

            bool hasText = WindowsClipboardHelper.HasUnicodeText();
            bool hasHtml = channel.PeerSupportsClipboardHtml && WindowsClipboardHelper.HasHtml();
            var type = hasHtml ? AuxTransferType.ClipboardHtml : AuxTransferType.ClipboardText;
            if (!hasHtml && !hasText)
            {
                if (imagesEnabled() && WindowsClipboardHelper.HasDibImage())
                    TransferStateChanged(true, ClipboardContentState.Unavailable);
                return;
            }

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

            if (payload is { Length: 0 }) return;
            if (payload is { Length: > MaxContentBytes })
            {
                TransferStateChanged(true, ClipboardContentState.Unavailable);
                return;
            }

            if (payload == null || payload.Length > InlineLimit)
            {
                if (payload != null)
                    channel.ReportClipboardTooLarge(type, payload.Length);
                else
                    channel.LogClipboardFailure("could not read the selected format");
                return;
            }

            await SendAutomaticAsync(type, payload, CanSendSnapshot, MaxAttempts).ConfigureAwait(false);
        }
        catch (ObjectDisposedException)
        {
            // The session can close during a read or transfer.
        }
    }

    private async Task SendRawCopyAsync(ClipboardRawSource raw, uint sequence, Func<bool> maySend)
    {
        byte[] metadata = ClipboardRaw.EncodeManifest(raw.Formats);
        if (metadata.Length > ClipboardRaw.MaxMetadataBytes || ClipboardRaw.GetBodySize(raw.Formats) is not int bodySize)
        {
            if (maySend()) TransferStateChanged(true, ClipboardContentState.Unavailable);
            return;
        }

        if (bodySize > InlineLimit)
        {
            await PublishOfferAsync(raw, metadata, bodySize, sequence, maySend).ConfigureAwait(false);
            return;
        }

        var packet = WindowsClipboardHelper.ReadRawClipboardPacket(raw, metadata, bodySize, sequence);
        if (!maySend()) return;
        if (packet == null)
        {
            TransferStateChanged(true, ClipboardContentState.Unavailable);
            return;
        }

        // AUX already retransmits packets. A native rejection must not send another automatic body.
        await SendAutomaticAsync(AuxTransferType.ClipboardRaw, packet, maySend, 1).ConfigureAwait(false);
    }

    private async Task SendAutomaticAsync(AuxTransferType type, byte[] payload, Func<bool> maySend, int attempts)
    {
        TransferStateChanged(true, ClipboardContentState.Downloading);
        Volatile.Write(ref _visibleOutgoingRequestId, 0);
        OnOutgoingProgress(0, 0, payload.LongLength);
        for (int attempt = 1; attempt <= attempts; attempt++)
        {
            Task<ClipboardContentState> pending;
            lock (_gate)
            {
                if (!maySend()) return;
                pending = channel.SendClipboardAsync(type, payload, maySend);
            }
            var result = await pending.ConfigureAwait(false);
            if (result != ClipboardContentState.Unavailable || attempt == attempts)
            {
                if (maySend()) TransferStateChanged(true, result);
                return;
            }
            await Task.Delay(150 * attempt).ConfigureAwait(false);
        }
    }

    private static byte[]? ReadPayload(AuxTransferType type, bool hasText)
    {
        string plain = string.Empty;
        if (hasText && !WindowsClipboardHelper.TryReadText(out plain, 2 * MaxContentBytes + sizeof(char))) return null;
        if (type == AuxTransferType.ClipboardText)
            return hasText ? Encoding.UTF8.GetBytes(plain) : null;
        return WindowsClipboardHelper.TryReadHtml(MaxContentBytes, out string html)
            ? JsonSerializer.SerializeToUtf8Bytes([plain, html], ClipboardWireJsonContext.Default.StringArray)
            : null;
    }

    private async Task PublishOfferAsync(ClipboardRawSource raw, byte[] metadata, int bodySize, uint sequence,
        Func<bool> mayPublish)
    {
        LocalOffer offer;
        lock (_gate)
        {
            if (!mayPublish()) return;
            if (_localOffer?.Sequence == sequence)
                return;
            uint revision = NextId(ref _localRevision);
            offer = new LocalOffer(revision, sequence, ExpiresAt, raw, metadata, bodySize);
            _localOffer = offer;
        }

        bool sent = await channel.SendFileClipboardOfferAsync(
            Encode(MessageKind.RawOffer, offer.Revision, 0, metadata),
            () => CanShareContent && ReferenceEquals(Volatile.Read(ref _localOffer), offer)).ConfigureAwait(false);
        if (sent)
        {
            lock (_gate)
                if (ReferenceEquals(_localOffer, offer) && !offer.WasRequested)
                    TransferStateChanged(true, ClipboardContentState.Available);
            return;
        }

        lock (_gate)
        {
            if (_localOffer != offer) return;
            _localOffer = null;
            TransferStateChanged(true, ClipboardContentState.Unavailable);
        }
    }

    internal static bool IsContentControl(byte kind) => kind is (byte)MessageKind.RawOffer or (byte)MessageKind.RawRequest
        or (byte)MessageKind.Withdraw or (byte)MessageKind.Unavailable;

    internal static bool IsContentOffer(byte kind) => kind == (byte)MessageKind.RawOffer;

    internal bool HandleContentControl(byte[] message, out bool changedOffer)
    {
        changedOffer = false;
        if (_stopped || !channel.PeerSupportsRawClipboard ||
            message.Length is < HeaderSize or > HeaderSize + ClipboardRaw.MaxMetadataBytes) return false;
        var kind = (MessageKind)message[0];
        bool carriesMetadata = kind == MessageKind.RawOffer;
        uint revision = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(1));
        uint request = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(5));
        if (revision == 0 || !carriesMetadata && message.Length != HeaderSize) return false;

        switch (kind)
        {
            case MessageKind.RawOffer when request == 0 &&
                ClipboardRaw.ReadManifest(message.AsMemory(HeaderSize)) is { } manifest &&
                ClipboardRaw.GetBodySize(manifest) is int bodySize:
                changedOffer = AcceptOffer(new ClipboardContentOffer(revision, AuxTransferType.ClipboardRaw, bodySize)
                {
                    RawManifest = manifest
                });
                return true;
            case MessageKind.RawRequest when request != 0:
                _ = Task.Run(() => ServeRequestAsync(revision, request));
                return true;
            case MessageKind.Withdraw when request == 0:
                changedOffer = WithdrawOffer(revision);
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

    private bool AcceptOffer(ClipboardContentOffer offer)
    {
        lock (_gate)
        {
            if (unchecked((int)(offer.Revision - _remoteRevision)) <= 0) return false;
            _remoteRevision = offer.Revision;
            _remoteOffer = CanShareContent ? offer : null;
            _remoteExpiresAt = ExpiresAt;
            if (_request == null && _remoteOffer != null)
                OfferChanged(offer, ClipboardContentState.Available);
            return true;
        }
    }

    private bool WithdrawOffer(uint revision)
    {
        lock (_gate)
        {
            if (unchecked((int)(revision - _remoteRevision)) < 0) return false;
            var withdrawn = _remoteOffer;
            _remoteRevision = revision;
            _remoteOffer = null;
            if (withdrawn != null && _request?.Offer != withdrawn)
                OfferChanged(withdrawn, ClipboardContentState.Expired);
            return true;
        }
    }

    public bool RequestContent(uint revision)
    {
        lock (_gate)
        {
            if (!CanShareContent || !channel.PeerSupportsRawClipboard || _request != null ||
                Environment.TickCount64 >= _remoteExpiresAt || _remoteOffer is not { } offer ||
                offer.Revision != revision) return false;

            uint id = NextId(ref _nextRequest);
            var request = new ContentRequest(offer, id, WindowsClipboardHelper.GetSequenceNumber());
            _request = request;
            OfferChanged(offer, ClipboardContentState.Downloading);
            if (channel.SendFileClipboardMessage(Encode(MessageKind.RawRequest, offer.Revision, id))) return true;
            if (_request == request) FinishRequest(request, succeeded: false);
            return false;
        }
    }

    private async Task ServeRequestAsync(uint revision, uint request)
    {
        LocalOffer? offer;
        lock (_gate)
        {
            if (_stopped || _lastServedRequest != 0 && unchecked((int)(request - _lastServedRequest)) <= 0) return;
            offer = _localOffer;
            if (!CanShareContent || offer?.Revision != revision || Environment.TickCount64 >= offer.ExpiresAt ||
                offer.Sequence != WindowsClipboardHelper.GetSequenceNumber() || _activeServes >= 4)
            {
                channel.SendFileClipboardMessage(Encode(MessageKind.Unavailable, revision, request));
                return;
            }
            _lastServedRequest = request;
            _activeServes++;
            offer.WasRequested = true;
        }

        bool delivered = false;
        try
        {
            if (!imagesEnabled() && offer.RawSource.Formats.Any(format => ClipboardRaw.IsImage(format.Id))) return;
            byte[]? payload = WindowsClipboardHelper.ReadRawClipboardPacket(offer.RawSource, offer.Metadata,
                offer.BodySize, offer.Sequence);
            if (payload == null ||
                WindowsClipboardHelper.GetSequenceNumber() != offer.Sequence)
                return;

            if (ReferenceEquals(Volatile.Read(ref _localOffer), offer))
            {
                TransferStateChanged(true, ClipboardContentState.Downloading);
                Volatile.Write(ref _visibleOutgoingRequestId, request);
                OnOutgoingProgress(request, 0, payload.LongLength);
            }
            var result = await channel.SendClipboardAsync(AuxTransferType.ClipboardRaw, payload, () => CanShareContent, request)
                .ConfigureAwait(false);
            delivered = result != ClipboardContentState.Unavailable;
            if (delivered && ReferenceEquals(Volatile.Read(ref _localOffer), offer))
                TransferStateChanged(true, result);
        }
        catch (ObjectDisposedException)
        {
        }
        finally
        {
            lock (_gate) _activeServes--;
            if (!delivered && !_stopped)
            {
                if (ReferenceEquals(Volatile.Read(ref _localOffer), offer))
                    TransferStateChanged(true, ClipboardContentState.Unavailable);
                channel.SendFileClipboardMessage(Encode(MessageKind.Unavailable, revision, request));
            }
        }
    }

    internal AuxTransferRejectReason ValidateIncoming(AuxTransferType type, long bytes, bool isDemand, uint requestId, uint transferId)
    {
        bool raw = type == AuxTransferType.ClipboardRaw;
        if (!CanShareContent || type == AuxTransferType.ClipboardImage ||
            (raw ? !channel.PeerSupportsRawClipboard : isDemand || channel.PeerSupportsRawClipboard))
            return AuxTransferRejectReason.Disabled;
        if (!isDemand)
        {
            long limit = InlineLimit + (raw ? ClipboardRaw.MaxPacketHeaderBytes : 0);
            long minimum = raw ? ClipboardRaw.LengthFieldBytes + 1 : 0;
            return bytes > minimum && bytes <= limit ? AuxTransferRejectReason.None : AuxTransferRejectReason.TooLarge;
        }
        if (requestId == 0) return AuxTransferRejectReason.Disabled;
        lock (_gate)
        {
            if (_request is not { } request || request.Id != requestId ||
                request.Offer.Type != type || request.TransferId != 0 && request.TransferId != transferId)
                return AuxTransferRejectReason.Cancelled;
            long headerBytes = bytes - request.Offer.Size;
            if (headerBytes is <= ClipboardRaw.LengthFieldBytes or > ClipboardRaw.MaxPacketHeaderBytes)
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
            return type == AuxTransferType.ClipboardRaw && request.Offer.RawManifest is { } expected &&
                ClipboardRaw.ReadPacket(payload) is { } bundle && expected.AsSpan().SequenceEqual(bundle.Formats) &&
                WindowsClipboardHelper.WriteRawClipboard(bundle, request.Sequence, imagesEnabled(), RecordRemoteWrite);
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
                if (_activeServes == 0)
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

    private void OfferChanged(ClipboardContentOffer? offer, ClipboardContentState state) =>
        channel.ReportClipboard(new ClipboardUpdate.Offer(offer, state));

    private void TransferStateChanged(bool outgoing, ClipboardContentState state) =>
        channel.ReportClipboard(new ClipboardUpdate.Content(outgoing, state));

    private void OnProgress(bool outgoing, long transferred, long total, bool start = false)
    {
        if (start) TransferStateChanged(outgoing, ClipboardContentState.Downloading);
        channel.ReportClipboard(new ClipboardUpdate.Progress(outgoing, transferred, total));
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

[JsonSerializable(typeof(string[]))]
internal partial class ClipboardWireJsonContext : JsonSerializerContext;
