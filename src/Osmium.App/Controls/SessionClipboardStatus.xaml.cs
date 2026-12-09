using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Osmium.App.Services;
using Osmium.Core.Network;
using Osmium.Core.Services;

namespace Osmium.App.Controls;

public sealed partial class SessionClipboardStatus : UserControl
{
    private const long ResultVisibilityMs = 4000;
    private sealed class Row(TextBlock text, bool outgoing, bool file)
    {
        public TextBlock Text { get; } = text;
        public bool Outgoing { get; } = outgoing;
        public bool IsFile { get; } = file;
        public Status Transfer, Offer;
    }

    private readonly Row[] _rows;
    private readonly DispatcherTimer _resultTimer = new() { Interval = TimeSpan.FromSeconds(1) };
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
        _rows = [new(SendingStatus, true, false), new(ReceivingStatus, false, false),
                 new(SendingFileStatus, true, true), new(ReceivingFileStatus, false, true)];
        _resultTimer.Tick += (_, _) => Render();
        Loaded += (_, _) => Render();
        Unloaded += (_, _) => _resultTimer.Stop();
        Render();
    }

    private Row ContentRow(bool outgoing) => _rows[outgoing ? 0 : 1];
    private Row FileRow(bool outgoing) => _rows[outgoing ? 2 : 3];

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
                var row = ContentRow(progress.Outgoing);
                if (!row.Transfer.InProgress || progress.Total <= 0) return;
                row.Transfer = row.Transfer with
                {
                    Transferred = Math.Clamp(progress.Bytes, 0, progress.Total), Total = progress.Total
                };
                break;
            case ClipboardUpdate.File file:
                UpdateFileTransfer(file.Outgoing, file.State, file.Name, file.Bytes, file.Total);
                break;
        }
        Render();
    }

    private void UpdateContentOffer(ClipboardContentOffer? offer, ClipboardContentState state)
    {
        if (state == ClipboardContentState.Available)
        {
            _availableRevision = offer?.Revision;
            return;
        }
        if (offer == null || offer.Revision == _availableRevision) _availableRevision = null;
        if (_requestingRevision.HasValue && offer?.Revision != _requestingRevision)
        {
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
        var row = ContentRow(outgoing);
        Status previous = row.Transfer;
        if (state == ClipboardContentState.Available && outgoing)
        {
            row.Offer = new Status("Session_ClipboardAwaitingReceive", false);
            return;
        }
        if (outgoing && (state == ClipboardContentState.Expired ||
            (!previous.InProgress && state is ClipboardContentState.Downloading or ClipboardContentState.Cancelled)))
        {
            row.Offer = default;
        }
        if (outgoing && state == ClipboardContentState.Expired && previous.InProgress)
        {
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
        row.Transfer = CreateStatus(resource, inProgress,
            transferred: keepProgress ? (state == ClipboardContentState.Completed ? previous.Total : previous.Transferred) : 0,
            total: keepProgress ? previous.Total : 0);
    }

    private void UpdateFileTransfer(bool outgoing, ClipboardFileState state, string summary, long transferred, long total)
    {
        var row = FileRow(outgoing);
        string? displayName = string.IsNullOrWhiteSpace(summary) ? null : summary;
        if (state == ClipboardFileState.Released)
        {
            if (row.Transfer.InProgress) row.Transfer = default;
            return;
        }
        if (state is ClipboardFileState.Available or ClipboardFileState.Unavailable)
        {
            row.Offer = state == ClipboardFileState.Available
                ? new Status(FileReadyResource(outgoing, displayName != null), false, Summary: displayName, Total: total)
                : default;
            if (state == ClipboardFileState.Unavailable && row.Transfer.Resource == null)
            {
                row.Transfer = CreateStatus("Session_ClipboardFileUnavailable", false);
            }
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
        row.Transfer = CreateStatus(resource, inProgress,
            summary: inProgress ? displayName : null,
            transferred: Math.Clamp(transferred, 0, Math.Max(0, total)), total: total);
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

    private static Status CreateStatus(string? resource, bool inProgress, string? summary = null,
        long transferred = 0, long total = 0) =>
        new(resource, inProgress, inProgress ? 0 : Environment.TickCount64 + ResultVisibilityMs, summary, transferred, total);

    internal void ClearContent() => Clear(files: false);
    internal void ClearFiles() => Clear(files: true);
    internal void Reset() => Clear(files: null);

    private void Clear(bool? files)
    {
        foreach (var row in _rows)
        {
            if (files == null || row.IsFile == files) row.Transfer = row.Offer = default;
        }
        if (files != true) _availableRevision = _requestingRevision = null;
        Render();
    }

    internal void Render()
    {
        var now = Environment.TickCount64;
        bool visible = false, expires = false;
        ContentRow(false).Offer = HasOffer ? new Status("Session_ClipboardReady", false) : default;
        foreach (var row in _rows)
        {
            if (row.Transfer.ExpiresAt != 0)
            {
                if (row.Transfer.ExpiresAt <= now) row.Transfer = default;
                else expires = true;
            }
            var status = row.Transfer.Resource != null ? row.Transfer : row.Offer;
            RenderDirection(row.Text, status, row.Outgoing);
            visible |= status.Resource != null;
        }
        if (IsLoaded && expires && !_resultTimer.IsEnabled) _resultTimer.Start();
        else if (!expires && _resultTimer.IsEnabled) _resultTimer.Stop();
        ReceiveButton.Content = LocalizationService.GetString("Session_ClipboardReceiveAction");
        ReceiveButton.Visibility = HasOffer ? Visibility.Visible : Visibility.Collapsed;
        IsHitTestVisible = HasOffer;
        Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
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
        Render();
        if (RequestContent?.Invoke(revision) == true) return;
        _requestingRevision = null;
        UpdateContentTransfer(false, ClipboardContentState.Unavailable);
        Render();
    }

    private void ReceiveButton_Click(object sender, RoutedEventArgs e) => ReceiveContent();
}
