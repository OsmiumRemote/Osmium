using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Osmium.Core.Network;
using Osmium.Core.Services;
using static Osmium.App.Services.LocalizationService;

namespace Osmium.App.Controls;

public sealed partial class SessionClipboardStatus : UserControl
{
    private ClipboardUpdate? _current;

    internal bool IsHost { get; set; }

    public SessionClipboardStatus() => InitializeComponent();

    internal void Apply(ClipboardUpdate update)
    {
        if (update is ClipboardUpdate.File { State: ClipboardFileState.Unavailable or ClipboardFileState.Released } file)
        {
            var state = file.State == ClipboardFileState.Unavailable
                ? ClipboardFileState.Available : ClipboardFileState.Downloading;
            if (_current is ClipboardUpdate.File current && current.State == state &&
                current.Outgoing == file.Outgoing && current.Name == file.Name &&
                (file.Total == current.Total || (file.State == ClipboardFileState.Unavailable && file.Total == 0)))
            {
                Reset();
            }
            return;
        }
        _current = update;
        Render();
    }

    internal void Reset()
    {
        _current = null;
        Render();
    }

    internal void Render()
    {
        string text = _current switch
        {
            ClipboardUpdate.TooLarge => GetString("Session_ClipboardTooLarge"),
            ClipboardUpdate.Content { State: ClipboardContentState.Completed } content => Format(
                content.Outgoing ? "Session_ClipboardSyncedTo" : "Session_ClipboardSyncedFrom", Peer),
            ClipboardUpdate.Content { State: ClipboardContentState.Downloading } content =>
                WithDirection(GetString("Session_ClipboardSyncing"), content.Outgoing),
            ClipboardUpdate.Content => GetString("Session_ClipboardSyncFailed"),
            ClipboardUpdate.File file => FormatFile(file),
            _ => string.Empty,
        };
        if (StatusText.Text != text) StatusText.Text = text;
        Visibility = text.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }

    private string FormatFile(ClipboardUpdate.File file)
    {
        string label = GetString(file.State switch
        {
            ClipboardFileState.Available => file.Outgoing
                ? "Session_ClipboardFileAwaitingPaste" : "Session_ClipboardFileReady",
            ClipboardFileState.Downloading => "Session_ClipboardFileSyncing",
            ClipboardFileState.Transferred => "Session_ClipboardFileTransferred",
            ClipboardFileState.Completed => "Session_ClipboardFileSynced",
            _ => "Session_ClipboardFileSyncFailed",
        });
        if (file.State != ClipboardFileState.Failed) label = WithDirection(label, file.Outgoing);
        if (file.Total > 0 && file.State != ClipboardFileState.Available)
        {
            label = Format("Session_ClipboardProgressFmt", label, $"{file.Bytes:N0} B", $"{file.Total:N0} B");
        }
        return string.IsNullOrWhiteSpace(file.Name) ? label : Format("Session_ClipboardStatusFmt", label, file.Name);
    }

    private string Peer => GetString(IsHost ? "Session_ClipboardController" : "Session_ClipboardHost");

    private string WithDirection(string label, bool outgoing) =>
        Format("Session_ClipboardStatusFmt", label,
            Format(outgoing ? "Session_ClipboardSending" : "Session_ClipboardReceiving", Peer));
}
