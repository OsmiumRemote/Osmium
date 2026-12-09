using Osmium.Core.Network;

namespace Osmium.App;

public sealed partial class MainWindow
{
    private HostSessionActiveInfo? _clipboardStatusSession;

    private void InitializeHostClipboardStatus()
    {
        var coordinator = App.Engine.Coordinator;
        HostClipboardStatus.IsHost = true;
        HostClipboardStatus.RequestContent = revision =>
            _clipboardStatusSession != null &&
            ReferenceEquals(_clipboardStatusSession, coordinator.ActiveHostSessionInfo) &&
            coordinator.RequestHostClipboardContent(revision);
        coordinator.HostClipboardChanged += OnHostClipboardChanged;
    }

    private void DetachHostClipboardStatus() =>
        App.Engine.Coordinator.HostClipboardChanged -= OnHostClipboardChanged;

    private void OnHostClipboardChanged(ClipboardUpdate update)
    {
        var coordinator = App.Engine.Coordinator;
        if (coordinator.ActiveHostSessionInfo is not { } session) return;
        DispatcherQueue.TryEnqueue(() =>
        {
            SyncHostClipboardSession();
            if (ReferenceEquals(session, _clipboardStatusSession)) HostClipboardStatus.Apply(update);
        });
    }

    private void SyncHostClipboardSession()
    {
        var session = App.Engine.Coordinator.ActiveHostSessionInfo;
        if (ReferenceEquals(session, _clipboardStatusSession)) return;
        _clipboardStatusSession = session;
        HostClipboardStatus.Reset();
    }
}
