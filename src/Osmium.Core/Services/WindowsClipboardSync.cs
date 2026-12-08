using System.Text;
using System.Text.Json;
using Osmium.Core.Network;

namespace Osmium.Core.Services;

public sealed class WindowsClipboardSync(
    AuxTransferChannel channel, Func<bool> isActive, Func<bool> canShare, Func<bool> imagesEnabled, Func<long> maxBytes,
    Func<bool>? canWatch = null)
{
    private const int MaxAttempts = 3;
    private const int MaxRawImageBytes = 64 * 1024 * 1024;

    private static readonly object CopyRouteGate = new();
    private static (uint Sequence, object Owner)? _copyRoute;
    private readonly object _owner = new();
    private readonly object _gate = new();
    private uint? _scheduledSequence;
    private bool _scheduledWithSharing;
    private int _generation;
    private bool _stopped;
    private long _remoteWriteSequence = -1;

    public void RecordRemoteWrite(uint sequence) => Volatile.Write(ref _remoteWriteSequence, sequence);
    public bool IsOwnWrite(uint sequence) => sequence == Volatile.Read(ref _remoteWriteSequence);

    public void Bind()
    {
        channel.WriteClipboardText = (text, sequence) =>
            WriteRemote(sequence, expected => WindowsClipboardHelper.TrySetText(text, RecordRemoteWrite, expected, resolveStale: true));
        channel.WriteClipboardHtml = (plain, html, sequence) =>
            WriteRemote(sequence, expected => WindowsClipboardHelper.TrySetHtml(plain, html, RecordRemoteWrite, expected, resolveStale: true));
        channel.WriteClipboardImage = (dib, sequence) => imagesEnabled() &&
            WriteRemote(sequence, expected => WindowsClipboardHelper.TrySetDib(dib, RecordRemoteWrite, expected, resolveStale: true));
    }

    private bool WriteRemote(uint? expected, Func<uint, bool> write) =>
        isActive() && canShare() && expected is uint sequence &&
        write(sequence);

    public void Check(bool refresh = false, bool refreshFiles = false)
    {
        if (!isActive() || canWatch?.Invoke() == false) return;
        lock (_gate)
        {
            uint sequence = WindowsClipboardHelper.GetSequenceNumber();
            if (_stopped || sequence == Volatile.Read(ref _remoteWriteSequence) ||
                WindowsClipboardHelper.HasRemoteOrigin()) return;

            bool hasFiles = WindowsClipboardHelper.HasFileClipboard();
            bool sharing = canShare();
            if (hasFiles ? channel.CanPublishWindowsFileClipboard : sharing)
            {
                lock (CopyRouteGate)
                {
                    if (_copyRoute is { } route && route.Sequence != sequence &&
                        unchecked((int)(sequence - route.Sequence)) <= 0) return;
                    if (_copyRoute?.Sequence != sequence) _copyRoute = (sequence, _owner);
                    if (_copyRoute?.Owner != _owner) return;
                }
            }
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
        bool IsCurrent() => generation == Volatile.Read(ref _generation) && isActive() &&
            sequence != Volatile.Read(ref _remoteWriteSequence);
        bool CanSendContent() => IsCurrent() && canShare();
        bool CanSendSnapshot() => CanSendContent() && WindowsClipboardHelper.GetSequenceNumber() == sequence;

        try
        {
            // The first clipboard change can arrive before the peer's feature configuration.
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
            if (!CanSendContent()) return;

            bool hasText = WindowsClipboardHelper.HasUnicodeText();
            bool hasHtml = channel.PeerSupportsClipboardHtml && WindowsClipboardHelper.HasHtml();
            var type = hasHtml ? AuxTransferType.ClipboardHtml : hasText ? AuxTransferType.ClipboardText
                : AuxTransferType.ClipboardImage;
            if (!hasHtml && !hasText && (!imagesEnabled() || !WindowsClipboardHelper.HasDibImage())) return;

            byte[]? payload = null;
            string? plain = null;
            for (int attempt = 1; attempt <= MaxAttempts; attempt++)
            {
                if (!CanSendContent() || WindowsClipboardHelper.GetSequenceNumber() != sequence)
                {
                    if (CanSendContent()) Check();
                    return;
                }

                if (hasText && WindowsClipboardHelper.TryReadText(out string text))
                    plain = text;

                if (hasHtml && (!hasText || plain != null) &&
                    WindowsClipboardHelper.TryReadHtml((int)maxBytes(), out string html))
                {
                    payload = JsonSerializer.SerializeToUtf8Bytes([plain ?? string.Empty, html],
                        ClipboardWireJsonContext.Default.StringArray);
                    if (payload.Length <= maxBytes()) break;
                    if (plain == null) break;
                }
                else if (!hasHtml && plain != null)
                {
                    break;
                }
                else if (type == AuxTransferType.ClipboardImage &&
                    WindowsClipboardHelper.TryReadDib(MaxRawImageBytes, out byte[] dib))
                {
                    payload = WindowsClipboardHelper.CompressDib(dib);
                    break;
                }

                if (attempt < MaxAttempts) await Task.Delay(60 * attempt).ConfigureAwait(false);
            }

            if ((payload == null || payload.Length > maxBytes()) && plain is { Length: > 0 })
            {
                type = AuxTransferType.ClipboardText;
                payload = Encoding.UTF8.GetBytes(plain);
            }

            if (!CanSendContent()) return;
            if (WindowsClipboardHelper.GetSequenceNumber() != sequence)
            {
                Check();
                return;
            }
            if (payload == null)
            {
                if (plain == null) channel.LogClipboardFailure("could not read the selected format");
                return;
            }
            if (payload.Length > maxBytes())
            {
                channel.ReportClipboardTooLarge(type, payload.Length);
                return;
            }

            for (int attempt = 1; attempt <= MaxAttempts; attempt++)
            {
                Task<bool> pending;
                lock (_gate)
                {
                    if (!CanSendSnapshot()) return;

                    // The clipboard lane cancels the previous transfer when submitting a new one.
                    // Serialize submissions so an older snapshot cannot replace a newer one.
                    pending = channel.SendClipboardAsync(type, payload, CanSendSnapshot);
                }

                if (await pending.ConfigureAwait(false)) return;
                if (attempt < MaxAttempts) await Task.Delay(150 * attempt).ConfigureAwait(false);
            }
            if (CanSendSnapshot()) channel.LogClipboardFailure("peer did not confirm delivery");
        }
        catch (ObjectDisposedException)
        {
            // The session can close while a clipboard read or transfer is in progress.
        }
    }
}
