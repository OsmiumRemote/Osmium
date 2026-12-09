using Osmium.Core.Network;
using Osmium.Core.Services;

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
        coordinator.HostClipboardContentOfferChanged += HostClipboardContentOfferChanged;
        coordinator.HostClipboardContentTransferChanged += HostClipboardContentTransferChanged;
        coordinator.HostClipboardContentTransferProgress += HostClipboardContentTransferProgress;
        coordinator.HostClipboardFileStateChanged += HostClipboardFileStateChanged;
    }

    private void DetachHostClipboardStatus()
    {
        var coordinator = App.Engine.Coordinator;
        coordinator.HostClipboardContentOfferChanged -= HostClipboardContentOfferChanged;
        coordinator.HostClipboardContentTransferChanged -= HostClipboardContentTransferChanged;
        coordinator.HostClipboardContentTransferProgress -= HostClipboardContentTransferProgress;
        coordinator.HostClipboardFileStateChanged -= HostClipboardFileStateChanged;
    }

    private void HostClipboardContentOfferChanged(ClipboardContentOffer? offer, ClipboardContentState state) =>
        QueueHostClipboardStatus(() => HostClipboardStatus.UpdateContentOffer(offer, state));

    private void HostClipboardContentTransferChanged(bool outgoing, ClipboardContentState state) =>
        QueueHostClipboardStatus(() => HostClipboardStatus.UpdateContentTransfer(outgoing, state));

    private void HostClipboardContentTransferProgress(bool outgoing, long transferred, long total) =>
        QueueHostClipboardStatus(() => HostClipboardStatus.UpdateContentProgress(outgoing, transferred, total));

    private void HostClipboardFileStateChanged(bool outgoing, ClipboardFileState state, string summary, long transferred, long total) =>
        QueueHostClipboardStatus(() => HostClipboardStatus.UpdateFileTransfer(outgoing, state, summary, transferred, total));

    private void QueueHostClipboardStatus(Action update)
    {
        var coordinator = App.Engine.Coordinator;
        if (coordinator.ActiveHostSessionInfo is not { } session) return;
        DispatcherQueue.TryEnqueue(() =>
        {
            SyncHostClipboardSession();
            if (ReferenceEquals(session, _clipboardStatusSession)) update();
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
