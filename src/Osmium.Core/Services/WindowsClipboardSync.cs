using Osmium.Core.Network;

namespace Osmium.Core.Services;

public enum ClipboardContentState { Downloading, Completed, Cancelled, Unavailable }

internal enum ClipboardWriteResult { Unavailable, Written, Superseded, TooLarge }

public sealed class WindowsClipboardSync(
    AuxTransferChannel channel, Func<bool> isActive, Func<bool> canShare, Func<bool> imagesEnabled, Func<long> maxBytes,
    Func<bool>? canWatch = null)
{
    internal const int MaxContentBytes = 64 * 1024 * 1024;
    private const int MiB = 1024 * 1024;
    private const int MaxAttempts = 3;

    private readonly object _gate = new();
    private uint? _scheduledSequence;
    private uint? _initialSequence;
    private bool _scheduledWithSharing;
    private int _generation;
    private volatile bool _stopped;
    private long _remoteWriteSequence = -1;

    internal int AutoLimitMb => (int)Math.Clamp(maxBytes() / MiB, 1, 64);
    private long InlineLimit => (long)Math.Min(AutoLimitMb, channel.PeerClipboardAutoLimitMb) * MiB;
    internal bool CanShareContent => !_stopped && isActive() && canShare();

    public void Bind(Func<Func<bool>, Task<bool>>? onClipboardThread = null)
    {
        _initialSequence = WindowsClipboardHelper.GetSequenceNumber();
        channel.AttachWindowsClipboard(this, onClipboardThread);
    }

    public void RecordRemoteWrite(uint sequence) => Volatile.Write(ref _remoteWriteSequence, sequence);

    public bool IsOwnWrite(uint sequence) => sequence == Volatile.Read(ref _remoteWriteSequence);

    public void Check(bool refresh = false, bool refreshFiles = false)
    {
        if (_stopped || !isActive() || !channel.HasClipboardPeer || canWatch?.Invoke() == false) return;
        lock (_gate)
        {
            uint sequence = WindowsClipboardHelper.GetSequenceNumber();
            if (_stopped || IsOwnWrite(sequence) || WindowsClipboardHelper.HasRemoteOrigin()) return;
            if (_initialSequence == sequence) return;
            _initialSequence = null;

            bool sharing = canShare();
            bool hasFiles = WindowsClipboardHelper.HasDropFiles();
            bool preferImage = hasFiles && sharing && channel.PeerSupportsRawClipboard && imagesEnabled() &&
                WindowsClipboardHelper.HasImageClipboardFormats();
            if (!refresh && !(refreshFiles && hasFiles) && _scheduledSequence == sequence &&
                _scheduledWithSharing == sharing) return;

            _scheduledSequence = sequence;
            _scheduledWithSharing = sharing;
            int generation = Interlocked.Increment(ref _generation);
            _ = Task.Run(() => SyncAsync(generation, sequence, hasFiles, preferImage));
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

    private async Task SyncAsync(int generation, uint sequence, bool hasFiles, bool preferImage)
    {
        bool IsCurrent() => generation == Volatile.Read(ref _generation) && !_stopped && isActive() &&
            WindowsClipboardHelper.GetSequenceNumber() == sequence;
        bool MaySend() => IsCurrent() && canShare();

        try
        {
            if (hasFiles && !preferImage)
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

            long startedAt = Environment.TickCount64;
            byte[]? packet = null;
            for (int attempt = 1; attempt <= MaxAttempts && MaySend(); attempt++)
            {
                packet = WindowsClipboardHelper.ReadRawClipboardPacket(sequence, imagesEnabled(), InlineLimit, out bool tooLarge, preferImage);
                if (tooLarge)
                {
                    if (MaySend())
                    {
                        channel.LogClipboardFailure($"clipboard representations exceeded {InlineLimit} bytes");
                        channel.ReportClipboard(new ClipboardUpdate.TooLarge(true));
                    }
                    return;
                }
                if (packet != null) break;
                if (attempt < MaxAttempts) await Task.Delay(60 * attempt).ConfigureAwait(false);
            }

            if (packet == null || !MaySend()) return;
            long readyAt = Environment.TickCount64;
            Task<ClipboardContentState> pending;
            lock (_gate)
            {
                if (!MaySend()) return;
                Report(true, ClipboardContentState.Downloading);
                pending = channel.SendClipboardAsync(packet, MaySend);
            }
            var result = await pending.ConfigureAwait(false);
            channel.LogSlowClipboardCopy(readyAt - startedAt, Environment.TickCount64 - readyAt, packet.Length, result);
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
        return WindowsClipboardHelper.WriteRawClipboard(bundle, sequence, imagesEnabled(), RecordRemoteWrite);
    }

    internal void OnIncomingStarted() => Report(false, ClipboardContentState.Downloading);

    internal void OnIncomingFinished(ClipboardWriteResult result)
    {
        if (result == ClipboardWriteResult.TooLarge)
            channel.ReportClipboard(new ClipboardUpdate.TooLarge(false));
        else
            Report(false, result switch
            {
                ClipboardWriteResult.Written => ClipboardContentState.Completed,
                ClipboardWriteResult.Superseded => ClipboardContentState.Cancelled,
                _ => ClipboardContentState.Unavailable
            });
    }

    private void Report(bool outgoing, ClipboardContentState state) =>
        channel.ReportClipboard(new ClipboardUpdate.Content(outgoing, state));
}