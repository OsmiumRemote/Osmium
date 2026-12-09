using System.Buffers.Binary;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using Osmium.Core.Network;

namespace Osmium.Core.Services;

public sealed record ClipboardContentOffer(uint Revision, AuxTransferType Type, long Size)
{
    internal ClipboardRawSelection? RawSelection { get; init; }
    internal uint? AutoSequenceAtOffer { get; init; }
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

    private sealed record LocalOffer(uint Revision, uint Sequence, long ExpiresAt, ClipboardRawSource RawSource)
    {
        public bool WasRequested { get; set; }
    }

    private sealed class ContentRequest(ClipboardContentOffer offer, uint id, uint sequence, bool automatic)
    {
        public ClipboardContentOffer Offer { get; } = offer;
        public uint Id { get; } = id;
        public uint Sequence { get; } = sequence;
        public bool Automatic { get; } = automatic;
        public long StartDeadline { get; } = Environment.TickCount64 + RequestStartTimeoutMs;
        public uint TransferId { get; set; }
    }

    private readonly object _gate = new();
    private uint _lastServedRequest;
    private int _activeServes;
    private (uint Original, uint Before, uint After)? _automaticWrite;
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
                    await PublishOfferAsync(raw, sequence, CanSendSnapshot).ConfigureAwait(false);
                else if (IsCurrent() && WindowsClipboardHelper.GetSequenceNumber() != sequence)
                    Check();
                else if (CanSendSnapshot() && (WindowsClipboardHelper.HasUnicodeText() || WindowsClipboardHelper.HasHtml() ||
                    imagesEnabled() && WindowsClipboardHelper.HasDibImage()))
                    TransferStateChanged(true, ClipboardContentState.Unavailable);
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
                if (payload != null)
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
        string plain = string.Empty;
        if (hasText && !WindowsClipboardHelper.TryReadText(out plain, 2 * MaxContentBytes + sizeof(char))) return null;
        if (type == AuxTransferType.ClipboardText)
            return hasText ? Encoding.UTF8.GetBytes(plain) : null;
        return WindowsClipboardHelper.TryReadHtml(MaxContentBytes, out string html)
            ? JsonSerializer.SerializeToUtf8Bytes([plain, html], ClipboardWireJsonContext.Default.StringArray)
            : null;
    }

    private async Task PublishOfferAsync(ClipboardRawSource raw, uint sequence, Func<bool> mayPublish)
    {
        LocalOffer offer;
        lock (_gate)
        {
            if (!mayPublish()) return;
            if (_localOffer?.Sequence == sequence)
                return;
            uint revision = NextId(ref _localRevision);
            offer = new LocalOffer(revision, sequence, ExpiresAt, raw);
            _localOffer = offer;
        }

        byte[] metadata = ClipboardRaw.EncodeManifest(raw.Formats);
        bool sent = metadata.Length <= ClipboardRaw.MaxMetadataBytes && await channel.SendFileClipboardOfferAsync(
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

    internal bool HandleContentControl(byte[] message, uint? sequenceAtOffer, out bool changedOffer)
    {
        changedOffer = false;
        if (_stopped || !channel.PeerSupportsRawClipboard ||
            message.Length is < HeaderSize or > HeaderSize + ClipboardRaw.MaxMetadataBytes) return false;
        var kind = (MessageKind)message[0];
        bool carriesMetadata = kind is MessageKind.RawOffer or MessageKind.RawRequest;
        uint revision = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(1));
        uint request = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(5));
        if (revision == 0 || !carriesMetadata && message.Length != HeaderSize) return false;

        switch (kind)
        {
            case MessageKind.RawOffer when request == 0 && ClipboardRaw.ReadManifest(message.AsMemory(HeaderSize)) is { } manifest:
                bool includeImages = imagesEnabled();
                var installedIds = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                int[] indexes = Enumerable.Range(0, manifest.Length)
                    .Where(index => WindowsClipboardHelper.SupportsRawClipboardFormat(manifest[index].Id, includeImages) &&
                        installedIds.Add(manifest[index].Id)).ToArray();
                var selection = ClipboardRaw.Select(manifest, indexes);
                var rawOffer = selection == null ? null : new ClipboardContentOffer(revision, AuxTransferType.ClipboardRaw, selection.Size)
                {
                    RawSelection = selection,
                    AutoSequenceAtOffer = sequenceAtOffer
                };
                changedOffer = AcceptOffer(revision, rawOffer);
                return true;
            case MessageKind.RawRequest when request != 0 && ClipboardRaw.ReadIndexes(message.AsMemory(HeaderSize)) is { } requestedIndexes:
                _ = Task.Run(() => ServeRequestAsync(revision, request, requestedIndexes));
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

    private bool AcceptOffer(uint revision, ClipboardContentOffer? offer)
    {
        ContentRequest? superseded;
        lock (_gate)
        {
            if (unchecked((int)(revision - _remoteRevision)) <= 0) return false;
            _remoteRevision = revision;
            _remoteOffer = CanShareContent ? offer : null;
            _remoteExpiresAt = ExpiresAt;
            superseded = SupersedeAutomaticRequest();
            if (_request == null) ShowOrRequestOffer();
        }
        if (superseded?.TransferId is > 0) channel.CancelIncomingContent(superseded.TransferId);
        return true;
    }

    private bool WithdrawOffer(uint revision)
    {
        ContentRequest? superseded;
        lock (_gate)
        {
            if (unchecked((int)(revision - _remoteRevision)) < 0) return false;
            var withdrawn = _remoteOffer;
            _remoteRevision = revision;
            _remoteOffer = null;
            superseded = SupersedeAutomaticRequest();
            if (withdrawn != null && _request?.Offer != withdrawn && superseded == null)
                OfferChanged(withdrawn, ClipboardContentState.Expired);
        }
        if (superseded?.TransferId is > 0) channel.CancelIncomingContent(superseded.TransferId);
        return true;
    }

    private ContentRequest? SupersedeAutomaticRequest()
    {
        if (_request is not { Automatic: true } automatic) return null;
        _request = null;
        OfferChanged(automatic.Offer, ClipboardContentState.Cancelled);
        return automatic;
    }

    private void ShowOrRequestOffer()
    {
        var offer = _remoteOffer;
        long inlineLimit = (long)Math.Min(AutoLimitMb, channel.PeerClipboardAutoLimitMb) * MiB;
        if (offer?.RawSelection != null && offer.Size <= inlineLimit && offer.AutoSequenceAtOffer is uint sequence)
        {
            uint current = WindowsClipboardHelper.GetSequenceNumber();
            bool stillCurrent = current == sequence || _automaticWrite is { } last && current == last.After &&
                (sequence == last.Before || sequence == last.Original);
            if (stillCurrent && RequestContentLocked(offer, current, automatic: true)) return;
        }
        OfferChanged(offer, offer == null ? ClipboardContentState.Unavailable : ClipboardContentState.Available);
    }

    public bool RequestContent(uint revision)
    {
        lock (_gate)
            return _remoteOffer is { } offer && offer.Revision == revision &&
                RequestContentLocked(offer, WindowsClipboardHelper.GetSequenceNumber());
    }

    private bool RequestContentLocked(ClipboardContentOffer offer, uint sequence, bool automatic = false)
    {
        if (!CanShareContent || !channel.PeerSupportsRawClipboard || _request != null ||
            Environment.TickCount64 >= _remoteExpiresAt || offer.RawSelection is not { } selection || !CanShareSelection(selection)) return false;
        uint id = NextId(ref _nextRequest);
        var request = new ContentRequest(offer, id, sequence, automatic);
        _request = request;
        OfferChanged(offer, ClipboardContentState.Downloading);
        byte[] message = Encode(MessageKind.RawRequest, offer.Revision, id,
            JsonSerializer.SerializeToUtf8Bytes(selection.Indexes, ClipboardWireJsonContext.Default.Int32Array));
        if (channel.SendFileClipboardMessage(message)) return true;
        if (_request == request) FinishRequest(request, succeeded: false);
        return false;
    }

    private bool CanShareSelection(ClipboardRawSelection selection) => imagesEnabled() ||
        !selection.Formats.Any(format => ClipboardRaw.IsImage(format.Id));

    private async Task ServeRequestAsync(uint revision, uint request, int[] rawIndexes)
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
            if (ClipboardRaw.Select(offer.RawSource.Formats, rawIndexes) is not { } selection ||
                !CanShareSelection(selection)) return;
            byte[]? payload = WindowsClipboardHelper.ReadRawClipboardBody(offer.RawSource, selection, offer.Sequence);
            if (payload is not { Length: > 0 and <= MaxContentBytes } ||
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
            (raw ? !isDemand || !channel.PeerSupportsRawClipboard : isDemand || channel.PeerSupportsRawClipboard))
            return AuxTransferRejectReason.Disabled;
        if (!isDemand)
        {
            long limit = (long)Math.Min(AutoLimitMb, channel.PeerClipboardAutoLimitMb) * MiB;
            return bytes > 0 && bytes <= limit ? AuxTransferRejectReason.None : AuxTransferRejectReason.TooLarge;
        }
        if (requestId == 0) return AuxTransferRejectReason.Disabled;
        lock (_gate)
        {
            if (_request is not { } request || request.Id != requestId ||
                request.Offer.Type != type || request.TransferId != 0 && request.TransferId != transferId)
                return AuxTransferRejectReason.Cancelled;
            if (request.Offer.RawSelection is { } selection && !CanShareSelection(selection))
                return AuxTransferRejectReason.Disabled;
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
            return type == AuxTransferType.ClipboardRaw && request.Offer.RawSelection is { } selection &&
                CanShareSelection(selection) && WindowsClipboardHelper.WriteRawClipboard(selection, payload,
                    request.Sequence, sequence =>
                    {
                        if (request.Automatic)
                        {
                            uint original = _automaticWrite is { } last && last.After == request.Sequence
                                ? last.Original : request.Sequence;
                            _automaticWrite = (original, request.Sequence, sequence);
                        }
                        RecordRemoteWrite(sequence);
                    });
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
            ShowOrRequestOffer();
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
[JsonSerializable(typeof(int[]))]
internal partial class ClipboardWireJsonContext : JsonSerializerContext;
