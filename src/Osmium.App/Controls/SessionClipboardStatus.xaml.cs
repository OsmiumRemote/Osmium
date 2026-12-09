using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Osmium.App.Services;
using Osmium.Core.Network;
using Osmium.Core.Services;

namespace Osmium.App.Controls;

public sealed partial class SessionClipboardStatus : UserControl
{
    private const long ResultVisibilityMs = 4000;
    private const int ContentTrack = 0;
    private const int FileTrack = 1;
    private readonly Status[] _sending = new Status[2];
    private readonly Status[] _receiving = new Status[2];
    private readonly DispatcherTimer _resultTimer = new() { Interval = TimeSpan.FromSeconds(1) };
    private Status _sendingFileOffer;
    private Status _receivingFileOffer;
    private bool _sendingContentOffer;
    private uint? _availableRevision;
    private uint? _requestingRevision;

    private readonly record struct Status(
        string? Resource, bool InProgress, long ExpiresAt = 0, string? Summary = null,
        long Transferred = 0, long Total = 0);

    internal bool IsHost { get; set; }
    internal Func<uint, bool>? RequestContent { get; set; }
    internal bool HasOffer => _availableRevision.HasValue && !_requestingRevision.HasValue;

    public SessionClipboardStatus()
    {
        InitializeComponent();
        _resultTimer.Tick += (_, _) => ClearExpiredResults();
        Unloaded += (_, _) => _resultTimer.Stop();
        Render();
    }

    internal void Apply(ClipboardUpdate update)
    {
        switch (update)
        {
            case ClipboardUpdate.Offer offer:
                UpdateContentOffer(offer.Item, offer.State);
                break;
            case ClipboardUpdate.Content content:
                UpdateContentTransfer(content.Outgoing, content.State);
                break;
            case ClipboardUpdate.Progress progress:
                UpdateContentProgress(progress.Outgoing, progress.Bytes, progress.Total);
                break;
            case ClipboardUpdate.File file:
                UpdateFileTransfer(file.Outgoing, file.State, file.Name, file.Bytes, file.Total);
                break;
        }
    }

    private void UpdateContentOffer(ClipboardContentOffer? offer, ClipboardContentState state)
    {
        if (state == ClipboardContentState.Available)
        {
            _availableRevision = offer?.Revision;
            Render();
            return;
        }
        if (offer == null || offer.Revision == _availableRevision) _availableRevision = null;
        if (_requestingRevision.HasValue && offer?.Revision != _requestingRevision)
        {
            Render();
            return;
        }
        if (state != ClipboardContentState.Downloading)
        {
            _requestingRevision = null;
        }
        UpdateContentTransfer(false, state);
    }

    private void UpdateContentTransfer(bool outgoing, ClipboardContentState state)
    {
        Status[] track = outgoing ? _sending : _receiving;
        Status previous = track[ContentTrack];
        if (state == ClipboardContentState.Available && outgoing)
        {
            _sendingContentOffer = true;
            Render();
            return;
        }
        if (outgoing && (state == ClipboardContentState.Expired ||
            (!previous.InProgress && state is ClipboardContentState.Downloading or ClipboardContentState.Cancelled)))
        {
            _sendingContentOffer = false;
        }
        if (outgoing && state == ClipboardContentState.Expired && previous.InProgress)
        {
            Render();
            return;
        }
        string? resource = state switch
        {
            ClipboardContentState.Downloading => "Session_ClipboardSyncing",
            ClipboardContentState.Completed => ContentSyncedResource(outgoing),
            ClipboardContentState.Cancelled => "Session_ClipboardSyncCancelled",
            ClipboardContentState.Expired => "Session_ClipboardExpired",
            ClipboardContentState.Unavailable when previous.InProgress ||
                previous.Resource == "Session_ClipboardSyncFailed" => "Session_ClipboardSyncFailed",
            ClipboardContentState.Unavailable => "Session_ClipboardUnavailable",
            _ => null,
        };
        bool inProgress = state == ClipboardContentState.Downloading;
        bool keepProgress = previous.InProgress || (!inProgress && previous.Resource == resource);
        track[ContentTrack] = CreateStatus(resource, inProgress,
            transferred: keepProgress ? (state == ClipboardContentState.Completed ? previous.Total : previous.Transferred) : 0,
            total: keepProgress ? previous.Total : 0);
        Render();
    }

    private void UpdateContentProgress(bool outgoing, long transferred, long total)
    {
        Status[] track = outgoing ? _sending : _receiving;
        if (!track[ContentTrack].InProgress || total <= 0) return;
        track[ContentTrack] = track[ContentTrack] with
        {
            Transferred = Math.Clamp(transferred, 0, total),
            Total = total,
        };
        Render();
    }

    private void UpdateFileTransfer(bool outgoing, ClipboardFileState state, string summary, long transferred, long total)
    {
        Status[] track = outgoing ? _sending : _receiving;
        string? displayName = string.IsNullOrWhiteSpace(summary) ? null : summary;
        if (state == ClipboardFileState.Released)
        {
            if (track[FileTrack].InProgress) track[FileTrack] = default;
            Render();
            return;
        }
        if (state is ClipboardFileState.Available or ClipboardFileState.Unavailable)
        {
            Status offer = state == ClipboardFileState.Available
                ? new Status(FileReadyResource(outgoing, displayName != null), false, Summary: displayName, Total: total)
                : default;
            if (outgoing) _sendingFileOffer = offer;
            else _receivingFileOffer = offer;
            if (state == ClipboardFileState.Unavailable && track[FileTrack].Resource == null)
            {
                track[FileTrack] = CreateStatus("Session_ClipboardFileUnavailable", false);
            }
            Render();
            return;
        }

        string? resource = state switch
        {
            ClipboardFileState.Downloading => displayName == null
                ? "Session_ClipboardFileSyncing"
                : "Session_ClipboardNamedFileSyncingFmt",
            ClipboardFileState.Transferred => "Session_ClipboardFileTransferred",
            ClipboardFileState.Completed => "Session_ClipboardFileSynced",
            ClipboardFileState.Failed => "Session_ClipboardFileSyncFailed",
            _ => null,
        };
        bool inProgress = state == ClipboardFileState.Downloading;
        track[FileTrack] = CreateStatus(resource, inProgress,
            summary: inProgress ? displayName : null,
            transferred: Math.Clamp(transferred, 0, Math.Max(0, total)), total: total);
        Render();
    }

    private string ContentSyncedResource(bool outgoing) => (IsHost, outgoing) switch
    {
        (true, true) => "Session_ClipboardSyncedToController",
        (true, false) => "Session_ClipboardSyncedFromController",
        (false, true) => "Session_ClipboardSyncedToHost",
        _ => "Session_ClipboardSyncedFromHost",
    };

    private static string FileReadyResource(bool outgoing, bool hasName) => (outgoing, hasName) switch
    {
        (true, true) => "Session_ClipboardNamedFileAwaitingPasteFmt",
        (true, false) => "Session_ClipboardFileAwaitingPaste",
        (false, true) => "Session_ClipboardNamedFileReadyFmt",
        _ => "Session_ClipboardFileReady",
    };

    private Status CreateStatus(string? resource, bool inProgress, string? summary = null,
        long transferred = 0, long total = 0)
    {
        if (!inProgress && !_resultTimer.IsEnabled) _resultTimer.Start();
        return new Status(resource, inProgress, inProgress ? 0 : Environment.TickCount64 + ResultVisibilityMs,
            summary, transferred, total);
    }

    private void ClearExpiredResults()
    {
        long now = Environment.TickCount64;
        bool pending = RemoveExpiredResults(_sending, now) | RemoveExpiredResults(_receiving, now);
        if (!pending) _resultTimer.Stop();
        Render();
    }

    private static bool RemoveExpiredResults(Status[] states, long now)
    {
        bool pending = false;
        for (int i = 0; i < states.Length; i++)
        {
            if (states[i].ExpiresAt == 0) continue;
            if (states[i].ExpiresAt <= now) states[i] = default;
            else pending = true;
        }
        return pending;
    }

    internal void ClearContent()
    {
        _sending[ContentTrack] = default;
        _receiving[ContentTrack] = default;
        _sendingContentOffer = false;
        _availableRevision = null;
        _requestingRevision = null;
        Render();
    }

    internal void ClearFiles()
    {
        _sending[FileTrack] = default;
        _receiving[FileTrack] = default;
        _sendingFileOffer = default;
        _receivingFileOffer = default;
        Render();
    }

    internal void Reset()
    {
        Array.Clear(_sending);
        Array.Clear(_receiving);
        _sendingContentOffer = false;
        _sendingFileOffer = default;
        _receivingFileOffer = default;
        _availableRevision = null;
        _requestingRevision = null;
        _resultTimer.Stop();
        Render();
    }

    internal void Render()
    {
        Status sendContent = _sending[ContentTrack];
        Status receiveContent = _receiving[ContentTrack];
        Status sendFile = _sending[FileTrack];
        Status receiveFile = _receiving[FileTrack];
        RenderDirection(SendingStatus, sendContent.Resource != null || !_sendingContentOffer
            ? sendContent : new Status("Session_ClipboardAwaitingReceive", false), outgoing: true);
        RenderDirection(ReceivingStatus, receiveContent.Resource != null || !HasOffer
            ? receiveContent : new Status("Session_ClipboardReady", false), outgoing: false);
        RenderDirection(SendingFileStatus, sendFile.Resource != null ? sendFile : _sendingFileOffer, outgoing: true);
        RenderDirection(ReceivingFileStatus, receiveFile.Resource != null ? receiveFile : _receivingFileOffer, outgoing: false);
        ReceiveButton.Content = LocalizationService.GetString("Session_ClipboardReceiveAction");
        ReceiveButton.Visibility = HasOffer ? Visibility.Visible : Visibility.Collapsed;
        IsHitTestVisible = HasOffer;
        Visibility = HasOffer || SendingStatus.Visibility == Visibility.Visible ||
            ReceivingStatus.Visibility == Visibility.Visible || SendingFileStatus.Visibility == Visibility.Visible ||
            ReceivingFileStatus.Visibility == Visibility.Visible
            ? Visibility.Visible
            : Visibility.Collapsed;
    }

    private static void RenderDirection(TextBlock text, Status status, bool outgoing)
    {
        if (status.Resource == null)
        {
            text.Visibility = Visibility.Collapsed;
            text.Text = string.Empty;
            return;
        }
        string label = status.Summary == null
            ? LocalizationService.GetString(status.Resource)
            : LocalizationService.Format(status.Resource, status.Summary);
        string direction = LocalizationService.GetString(outgoing ? "Session_ClipboardSending" : "Session_ClipboardReceiving");
        if (status.Total > 0 && (status.InProgress || status.ExpiresAt != 0))
        {
            direction = LocalizationService.Format("Session_ClipboardProgressFmt", direction,
                FormatBytes(status.Transferred), FormatBytes(status.Total));
        }
        string message = LocalizationService.Format("Session_ClipboardStatusFmt", label, direction);
        if (text.Text != message) text.Text = message;
        text.Visibility = Visibility.Visible;
    }

    private static string FormatBytes(long bytes) => bytes switch
    {
        >= 1L << 30 => $"{bytes / (double)(1L << 30):0.##} GiB",
        >= 1L << 20 => $"{bytes / (double)(1L << 20):0.##} MiB",
        >= 1L << 10 => $"{bytes / (double)(1L << 10):0.##} KiB",
        _ => $"{bytes} B",
    };

    internal void ReceiveContent()
    {
        if (!HasOffer || _availableRevision is not uint revision) return;
        _availableRevision = null;
        _requestingRevision = revision;
        UpdateContentTransfer(false, ClipboardContentState.Downloading);
        if (RequestContent?.Invoke(revision) == true) return;
        _requestingRevision = null;
        UpdateContentTransfer(false, ClipboardContentState.Unavailable);
    }

    private void ReceiveButton_Click(object sender, RoutedEventArgs e) => ReceiveContent();
}
