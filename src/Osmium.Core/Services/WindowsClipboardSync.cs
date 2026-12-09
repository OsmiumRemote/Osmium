using Osmium.Core.Network;

namespace Osmium.Core.Services;

public enum ClipboardContentState { Downloading, Completed, Cancelled, Unavailable }

internal enum ClipboardWriteResult { Unavailable, Written, Duplicate, TooLarge }

public sealed class WindowsClipboardSync(
    AuxTransferChannel channel, Func<bool> isActive, Func<bool> canShare, Func<bool> imagesEnabled, Func<long> maxBytes,
    Func<bool>? canWatch = null)
{
    internal const int MaxContentBytes = 64 * 1024 * 1024;
    private const int MiB = 1024 * 1024;
    private const int MaxAttempts = 3;

    private readonly object _gate = new();
    private uint? _scheduledSequence;
    private bool _scheduledWithSharing;
    private int _generation;
    private volatile bool _stopped;
    private long _remoteWriteSequence = -1;

    internal int AutoLimitMb => (int)Math.Clamp(maxBytes() / MiB, 1, 64);
    private long InlineLimit => (long)Math.Min(AutoLimitMb, channel.PeerClipboardAutoLimitMb) * MiB;
    private bool CanShareContent => !_stopped && isActive() && canShare();

    public void Bind() => channel.AttachWindowsClipboardContent(this);

    public void RecordRemoteWrite(uint sequence) => Volatile.Write(ref _remoteWriteSequence, sequence);

    public bool IsOwnWrite(uint sequence) => sequence == Volatile.Read(ref _remoteWriteSequence);

    public void Check(bool refresh = false, bool refreshFiles = false)
    {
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
            _stopped = true;
            Interlocked.Increment(ref _generation);
        }
    }

    private async Task SyncAsync(int generation, uint sequence, bool hasFiles)
    {
        bool IsCurrent() => generation == Volatile.Read(ref _generation) && !_stopped && isActive() &&
            WindowsClipboardHelper.GetSequenceNumber() == sequence;
        bool MaySend() => IsCurrent() && canShare();

        try
        {
            for (int attempt = 1; attempt < MaxAttempts && !channel.ClipboardCapabilitiesKnown; attempt++)
            {
                if (!IsCurrent()) return;
                await Task.Delay(100 * attempt).ConfigureAwait(false);
            }

            if (hasFiles)
            {
                for (int attempt = 1; attempt <= MaxAttempts && IsCurrent(); attempt++)
                {
                    if (await channel.PublishWindowsFileClipboardAsync(IsCurrent).ConfigureAwait(false)) return;
                    if (attempt < MaxAttempts) await Task.Delay(150 * attempt).ConfigureAwait(false);
                }
                return;
            }

            channel.WithdrawWindowsFileClipboard(IsCurrent);
            if (!MaySend() || !channel.PeerSupportsRawClipboard) return;

            byte[]? packet = null;
            for (int attempt = 1; attempt <= MaxAttempts && MaySend(); attempt++)
            {
                var source = WindowsClipboardHelper.ReadRawClipboard(sequence, imagesEnabled(), out bool tooLarge);
                int? size = source == null ? null : ClipboardRaw.GetBodySize(source.Formats);
                if (tooLarge || source != null && (size == null || size > InlineLimit))
                {
                    if (MaySend()) channel.ReportClipboard(new ClipboardUpdate.TooLarge(true));
                    return;
                }
                if (source != null && size is int bodySize)
                {
                    byte[] metadata = ClipboardRaw.EncodeManifest(source.Formats);
                    if (metadata.Length > ClipboardRaw.MaxMetadataBytes) return;
                    packet = WindowsClipboardHelper.ReadRawClipboardPacket(source, metadata, bodySize, sequence);
                    if (packet != null) break;
                }
                if (attempt < MaxAttempts) await Task.Delay(60 * attempt).ConfigureAwait(false);
            }

            if (packet == null || !MaySend()) return;
            Task<ClipboardContentState> pending;
            lock (_gate)
            {
                if (!MaySend()) return;
                Report(true, ClipboardContentState.Downloading);
                pending = channel.SendClipboardAsync(packet, MaySend);
            }
            var result = await pending.ConfigureAwait(false);
            if (MaySend()) Report(true, result);
        }
        catch (ObjectDisposedException)
        {
            // The session can close during a native read or AUX delivery.
        }
    }

    internal AuxTransferRejectReason ValidateIncoming(long bytes)
    {
        if (!CanShareContent || !channel.PeerSupportsRawClipboard) return AuxTransferRejectReason.Disabled;
        if (bytes <= ClipboardRaw.MinPacketHeaderBytes + 1) return AuxTransferRejectReason.IoError;
        if (bytes <= InlineLimit + ClipboardRaw.MaxPacketHeaderBytes) return AuxTransferRejectReason.None;

        channel.ReportClipboard(new ClipboardUpdate.TooLarge(false));
        return AuxTransferRejectReason.TooLarge;
    }

    internal ClipboardWriteResult WriteContent(byte[] payload, uint? expectedSequence)
    {
        if (!CanShareContent || expectedSequence is not uint sequence || payload.Length < ClipboardRaw.StampBytes ||
            !channel.IsFromClipboardPeer(payload.AsSpan(0, ClipboardRaw.StampBytes)) ||
            ClipboardRaw.ReadPacket(payload) is not { } bundle) return ClipboardWriteResult.Unavailable;
        if (bundle.Body.Length > InlineLimit) return ClipboardWriteResult.TooLarge;
        if (WindowsClipboardHelper.IsCurrentClipboardCopy(bundle.Stamp.Span)) return ClipboardWriteResult.Duplicate;
        if (!WindowsClipboardHelper.WriteRawClipboard(bundle, sequence, imagesEnabled(), RecordRemoteWrite, out bool duplicate))
            return ClipboardWriteResult.Unavailable;
        return duplicate ? ClipboardWriteResult.Duplicate : ClipboardWriteResult.Written;
    }

    internal void OnIncomingStarted() => Report(false, ClipboardContentState.Downloading);

    internal void OnIncomingFinished(bool written, bool superseded = false) =>
        Report(false, written ? ClipboardContentState.Completed :
            superseded ? ClipboardContentState.Cancelled : ClipboardContentState.Unavailable);

    private void Report(bool outgoing, ClipboardContentState state) =>
        channel.ReportClipboard(new ClipboardUpdate.Content(outgoing, state));
}