using System.Runtime.InteropServices;
using Microsoft.UI.Xaml;
using Osmium.App.Services;
using Osmium.Core.Interop;
using Osmium.Core.Models;
using Osmium.Core.Network;
using Osmium.Core.Services;

namespace Osmium.App.Views;

public sealed partial class RemoteSessionWindow : Window
{
    private const uint WmClipboardUpdate = 0x031D;

    private OsmiumAuxDataDelegate? _auxDataDel;
    private AuxTransferChannel? _auxChannel;
    private PortMappingClient? _portMapping;
    private ShellAssistanceWindow? _shellAssistance;
    private FileWorkspace? _fileWorkspace;
    private FileWorkspaceQueue? _workspaceQueue;
    private int _uploadRoute;
    internal string MappingDeviceId => _launchArgs.TargetDeviceId;
    internal string MappingDeviceName => string.IsNullOrEmpty(_launchArgs.TargetDeviceName)
        ? _launchArgs.HostName
        : _launchArgs.TargetDeviceName;
    internal bool TransferSessionReady => !_isClosed && !_remoteSessionEnded && _clientHandle != IntPtr.Zero;
    internal PortMappingClient? PortMapping => TransferSessionReady && !_launchArgs.IsLan ? _portMapping : null;
    private PortMappingClient? ShellMapping => TransferSessionReady ? _portMapping : null;
    internal bool IsDirectTransferRoute => TransferSessionReady && Volatile.Read(ref _uploadRoute) is >= 1 and <= 3;
    internal bool WorkspaceFileTransferEnabled => _fileTransferEnabled;
    internal FileWorkspace? TransferWorkspace => TransferSessionReady ? _fileWorkspace : null;
    internal FileWorkspaceQueue? TransferQueue => TransferSessionReady ? _workspaceQueue : null;
    private bool _clipboardListenerRegistered;

    private volatile bool _sharedClipboardEnabled;
    private volatile bool _fileTransferEnabled;
    private volatile bool _hostAllowsFileTransfer = true;
    private volatile bool _hasHostFilePolicy;

    private WindowsClipboardSync? _clipboardSync;
    private long _clipboardSequenceOnDeactivation = -1;
    private string _latestTransferStatusText = string.Empty;
    private AuxFeatureConfig? _lastSentFeatureConfig;

    private void InitializeClipboardAndTransferDefaults()
    {
        var s = App.Engine.SettingsService.Settings;
        _sharedClipboardEnabled = _savedProfile?.SharedClipboard ?? s.EnableSharedClipboard;
        _fileTransferEnabled = _savedProfile?.FileTransfer ?? s.EnableFileTransfer;

        SharedClipboardMenuItem.IsChecked = _sharedClipboardEnabled;
        FileTransferMenuItem.IsChecked = _fileTransferEnabled;
        ClipboardStatus.RequestContent = revision =>
        {
            bool accepted = Volatile.Read(ref _clipboardSync)?.RequestContent(revision) == true;
            ReceiveClipboardContentMenuItem.Visibility = Visibility.Collapsed;
            return accepted;
        };
        UpdateTransferStatusHintUi();
    }

    private void AttachClipboardListener()
    {
        if (_hwnd == IntPtr.Zero || _clipboardListenerRegistered) return;
        try
        {
            _clipboardListenerRegistered = AddClipboardFormatListener(_hwnd);
        }
        catch
        {
            _clipboardListenerRegistered = false;
        }
    }

    private void DetachClipboardListener()
    {
        if (_hwnd == IntPtr.Zero || !_clipboardListenerRegistered) return;
        try
        {
            RemoveClipboardFormatListener(_hwnd);
        }
        catch
        {
        }

        _clipboardListenerRegistered = false;
    }

    private void SetupAuxTransferChannel()
    {
        DisposeAuxTransferChannel();
        _hasHostFilePolicy = false;
        _hostAllowsFileTransfer = true;
        _lastSentFeatureConfig = null;
        RememberClipboardOnDeactivation();
        Volatile.Write(ref _uploadRoute, _launchArgs.TransportRoute);
        _ = Task.Run(() => WindowsClipboardHelper.CleanupOldStagingDirs(TimeSpan.FromHours(6)));

        var channel = new AuxTransferChannel(
            isController: true,
            sendRaw: (data, len) =>
            {
                IntPtr h = Volatile.Read(ref _clientHandle);
                if (h == IntPtr.Zero || _isClosed || _remoteSessionEnded) return false;
                return NativeMethods.Osmium_ClientSendAuxData(h, data, len) != 0;
            },
            log: App.Engine.Logging,
            reliableUnderlyingTransport: _launchArgs.TransportRoute == 4 || _launchArgs.KcpEnabled);

        _auxDataDel = (dataPtr, length) =>
        {
            if (dataPtr == IntPtr.Zero || length <= 0 || _isClosed || _remoteSessionEnded) return;
            var ch = Volatile.Read(ref _auxChannel);
            if (ch == null) return;
            byte[] copy = new byte[length];
            Marshal.Copy(dataPtr, copy, 0, length);
            ch.HandleIncomingPacket(copy);
        };
        if (_launchArgs.IsLan)
        {
            channel.ValidateIncomingTransfer = (_, _) => AuxTransferRejectReason.Disabled;
            _portMapping = new PortMappingClient(channel);
            Volatile.Write(ref _auxChannel, channel);
            return;
        }

        channel.GetIncomingClipboardSequence = GetControllerClipboardSequenceForIncoming;
        channel.ValidateIncomingTransfer = (type, totalBytes) =>
        {
            if (type == AuxTransferType.DesktopWallpaper)
            {
                return totalBytes is > 0 and <= DeviceWallpaperStore.MaxWallpaperBytes
                    ? AuxTransferRejectReason.None
                    : AuxTransferRejectReason.TooLarge;
            }

            var s = App.Engine.SettingsService.Settings;
            if (type is AuxTransferType.ClipboardText or AuxTransferType.ClipboardHtml)
            {
                if (!_sharedClipboardEnabled) return AuxTransferRejectReason.Disabled;
                long maxClip = (long)Math.Clamp(s.SharedClipboardMaxSizeMb, 1, 64) * 1024 * 1024 + 65536;
                return totalBytes <= maxClip ? AuxTransferRejectReason.None : AuxTransferRejectReason.TooLarge;
            }

            if (type == AuxTransferType.ClipboardImage)
            {
                if (!_sharedClipboardEnabled || !s.SharedClipboardSyncImages)
                    return AuxTransferRejectReason.Disabled;
                long maxClip = (long)Math.Clamp(s.SharedClipboardMaxSizeMb, 1, 64) * 1024 * 1024 + 65536;
                return totalBytes <= maxClip ? AuxTransferRejectReason.None : AuxTransferRejectReason.TooLarge;
            }

            if (type != AuxTransferType.FileBatch) return AuxTransferRejectReason.Disabled;
            if (!_fileTransferEnabled) return AuxTransferRejectReason.Disabled;

            if (s.FileTransferDirection != FileTransferDirection.Bidirectional &&
                s.FileTransferDirection != FileTransferDirection.HostToControllerOnly)
            {
                return AuxTransferRejectReason.DirectionNotAllowed;
            }

            long maxBytes = (long)Math.Clamp(s.FileTransferMaxSizeMb, 1, 4096) * 1024 * 1024 + 4L * 1024 * 1024;
            return totalBytes <= maxBytes ? AuxTransferRejectReason.None : AuxTransferRejectReason.TooLarge;
        };

        var clipboard = new WindowsClipboardSync(channel,
            isActive: () => !_isClosed && !_remoteSessionEnded && _clientHandle != IntPtr.Zero,
            canShare: () => _sharedClipboardEnabled,
            imagesEnabled: () => App.Engine.SettingsService.Settings.SharedClipboardSyncImages,
            maxBytes: () => (long)Math.Clamp(App.Engine.SettingsService.Settings.SharedClipboardMaxSizeMb, 1, 64) * 1024 * 1024,
            canWatch: () => IsSessionWindowForeground(out _),
            offerLifetime: () => TimeSpan.FromMinutes(App.Engine.SettingsService.Settings.ClipboardOfferLifetimeMinutes));

        clipboard.ContentOfferChanged += (offer, state) => DispatcherQueue.TryEnqueue(() =>
        {
            if (_isClosed || _remoteSessionEnded || !_sharedClipboardEnabled ||
                !ReferenceEquals(Volatile.Read(ref _clipboardSync), clipboard)) return;
            ClipboardStatus.UpdateContentOffer(offer, state);
            ReceiveClipboardContentMenuItem.Visibility = ClipboardStatus.HasOffer
                ? Visibility.Visible
                : Visibility.Collapsed;
        });
        clipboard.ContentTransferChanged += (outgoing, state) => DispatcherQueue.TryEnqueue(() =>
        {
            if (_isClosed || _remoteSessionEnded || !_sharedClipboardEnabled ||
                !ReferenceEquals(Volatile.Read(ref _clipboardSync), clipboard)) return;
            ClipboardStatus.UpdateContentTransfer(outgoing, state);
        });
        clipboard.ContentTransferProgress += (outgoing, transferred, total) => DispatcherQueue.TryEnqueue(() =>
        {
            if (_isClosed || _remoteSessionEnded || !_sharedClipboardEnabled ||
                !ReferenceEquals(Volatile.Read(ref _clipboardSync), clipboard)) return;
            ClipboardStatus.UpdateContentProgress(outgoing, transferred, total);
        });
        clipboard.Bind();

        channel.DesktopWallpaperReceived += wallpaperBytes =>
        {
            if (_isClosed || _remoteSessionEnded) return;
            string targetId = _launchArgs.TargetDeviceId;
            if (string.IsNullOrWhiteSpace(targetId) || wallpaperBytes == null || wallpaperBytes.Length == 0) return;

            _ = Task.Run(() =>
            {
                string? savedPath = App.Engine.DeviceWallpapers.SaveWallpaper(targetId, wallpaperBytes);
                if (!string.IsNullOrEmpty(savedPath))
                {
                    App.Engine.Logging.Info(
                        $"Client cached remote desktop wallpaper for {targetId} ({wallpaperBytes.Length} bytes)");
                }
            });
        };

        channel.HostFileTransferPolicyReceived += hostAllows =>
        {
            bool prev = _hostAllowsFileTransfer;
            bool hadBefore = _hasHostFilePolicy;
            _hostAllowsFileTransfer = hostAllows;
            _hasHostFilePolicy = true;

            DispatcherQueue.TryEnqueue(() =>
            {
                if (_isClosed) return;
                UpdateTransferStatusHintUi();
                if (hostAllows && _fileTransferEnabled && (!hadBefore || !prev))
                    clipboard.Check(refreshFiles: true);
                if (!hostAllows && _fileTransferEnabled && (!hadBefore || prev))
                {
                    ClipboardStatus.ClearFiles();
                    ShowTopToast(LocalizationService.GetString("Session_ToastHostFileTransferDisabled"));
                }
            });
        };

        channel.AttachWindowsFileClipboard(
            () => CanSendFilesToHostNow()
                ? (long)Math.Clamp(App.Engine.SettingsService.Settings.FileTransferMaxSizeMb, 1, 4096) * 1024 * 1024
                : 0,
            clipboard.RecordRemoteWrite,
            action => App.CurrentApp?.DispatchClipboardAsync(action) ?? Task.FromResult(false),
            offerLifetime: () => TimeSpan.FromMinutes(App.Engine.SettingsService.Settings.ClipboardOfferLifetimeMinutes));
        channel.ClipboardFileStateChanged += (outgoing, state, summary, transferred, total) => DispatcherQueue.TryEnqueue(() =>
        {
            if (_isClosed || _remoteSessionEnded || !_fileTransferEnabled ||
                (_hasHostFilePolicy && !_hostAllowsFileTransfer) ||
                !ReferenceEquals(Volatile.Read(ref _auxChannel), channel)) return;
            ClipboardStatus.UpdateFileTransfer(outgoing, state, summary, transferred, total);
        });

        channel.TransferProgressChanged += OnAuxTransferProgressChanged;

        if (_launchArgs.Encrypted)
        {
            _portMapping = new PortMappingClient(channel);
            _fileWorkspace = new FileWorkspace(channel, () => IsDirectTransferRoute,
                () => _fileTransferEnabled && _hostAllowsFileTransfer &&
                    App.Engine.SettingsService.Settings.FileTransferDirection != FileTransferDirection.ControllerToHostOnly,
                () => _fileTransferEnabled && _hostAllowsFileTransfer &&
                    App.Engine.SettingsService.Settings.FileTransferDirection != FileTransferDirection.HostToControllerOnly);
            _workspaceQueue = new FileWorkspaceQueue(_fileWorkspace,
                App.Engine.SettingsService.Settings.ParallelFileTransfers);
        }
        Volatile.Write(ref _clipboardSync, clipboard);
        Volatile.Write(ref _auxChannel, channel);
    }

    private void StartAuxTransferAfterSessionReady()
    {
        SendAuxFeatureConfig();

        if (_sharedClipboardEnabled || _fileTransferEnabled)
        {
            Volatile.Read(ref _clipboardSync)?.Check();
        }
    }

    private void DisposeAuxTransferChannel()
    {
        var shell = Interlocked.Exchange(ref _shellAssistance, null);
        if (shell != null)
        {
            if (DispatcherQueue.HasThreadAccess) shell.Close();
            else DispatcherQueue.TryEnqueue(shell.Close);
        }
        Interlocked.Exchange(ref _portMapping, null)?.Dispose();
        Interlocked.Exchange(ref _workspaceQueue, null)?.Dispose();
        Interlocked.Exchange(ref _fileWorkspace, null)?.Dispose();
        Interlocked.Exchange(ref _clipboardSync, null)?.Stop();
        var ch = Interlocked.Exchange(ref _auxChannel, null);
        if (ch != null)
        {
            ch.TransferProgressChanged -= OnAuxTransferProgressChanged;
            ch.Dispose();
            if (DispatcherQueue.HasThreadAccess)
            {
                ResetClipboardStatus();
            }
            else
            {
                DispatcherQueue.TryEnqueue(() =>
                {
                    if (Volatile.Read(ref _auxChannel) == null) ResetClipboardStatus();
                });
            }
        }
    }

    private void ResetClipboardStatus()
    {
        ClipboardStatus.Reset();
        ReceiveClipboardContentMenuItem.Visibility = Visibility.Collapsed;
    }

    private void ReceiveClipboardContentMenuItem_Click(object sender, RoutedEventArgs e) =>
        ClipboardStatus.ReceiveContent();

    private void OpenShellAssistance_Click(object sender, RoutedEventArgs args)
    {
        if (ShellMapping is not { } mapping) return;
        if (_shellAssistance is { } open)
        {
            open.Activate();
            return;
        }
        var window = new ShellAssistanceWindow(mapping, _launchArgs.TargetDeviceId);
        _shellAssistance = window;
        window.Closed += (_, _) => Interlocked.CompareExchange(ref _shellAssistance, null, window);
        window.Activate();
    }

    private void SendAuxFeatureConfig(bool force = true)
    {
        var ch = Volatile.Read(ref _auxChannel);
        if (ch == null || _isClosed || _remoteSessionEnded) return;

        var s = App.Engine.SettingsService.Settings;
        var cfg = new AuxFeatureConfig(
            SharedClipboardEnabled: _sharedClipboardEnabled,
            FileTransferEnabled: _fileTransferEnabled,
            FileTransferDirection: s.FileTransferDirection,
            MaxFileTransferMb: Math.Clamp(s.FileTransferMaxSizeMb, 1, 4096),
            MaxClipboardMb: Math.Clamp(s.SharedClipboardMaxSizeMb, 1, 64));

        if (!force && Equals(_lastSentFeatureConfig, cfg)) return;
        _lastSentFeatureConfig = cfg;
        ch.SendFeatureConfig(cfg);
    }

    private void SharedClipboardMenuItem_Click(object sender, RoutedEventArgs e)
    {
        if (_isUpdatingUi) return;
        _sharedClipboardEnabled = SharedClipboardMenuItem.IsChecked;

        var s = App.Engine.SettingsService.Settings;
        s.EnableSharedClipboard = _sharedClipboardEnabled;
        SaveSessionProfile();

        SendAuxFeatureConfig();
        UpdateTransferStatusHintUi();

        if (_sharedClipboardEnabled)
        {
            ShowTopToast(LocalizationService.GetString("Session_ToastSharedClipboardOn"));
            Volatile.Read(ref _clipboardSync)?.Check(refresh: true);
        }
        else
        {
            ShowTopToast(LocalizationService.GetString("Session_ToastSharedClipboardOff"));
            Volatile.Read(ref _clipboardSync)?.Check(refresh: true);
            ClipboardStatus.ClearContent();
            ReceiveClipboardContentMenuItem.Visibility = Visibility.Collapsed;
        }
    }

    private void FileTransferMenuItem_Click(object sender, RoutedEventArgs e)
    {
        if (_isUpdatingUi) return;
        _fileTransferEnabled = FileTransferMenuItem.IsChecked;

        var s = App.Engine.SettingsService.Settings;
        s.EnableFileTransfer = _fileTransferEnabled;
        SaveSessionProfile();

        SendAuxFeatureConfig();
        UpdateTransferStatusHintUi();

        if (_fileTransferEnabled)
        {
            if (_hasHostFilePolicy && !_hostAllowsFileTransfer)
            {
                ShowTopToast(LocalizationService.GetString("Session_ToastHostFileTransferDisabled"));
            }
            else
            {
                ShowTopToast(LocalizationService.GetString("Session_ToastFileTransferOn"));
                Volatile.Read(ref _clipboardSync)?.Check(refreshFiles: true);
            }
        }
        else
        {
            ClipboardStatus.ClearFiles();
            var channel = Volatile.Read(ref _auxChannel);
            channel?.CancelAllFileTransfers();
            Volatile.Read(ref _clipboardSync)?.Check(refreshFiles: true);
            _latestTransferStatusText = string.Empty;
            UpdateTransferStatusHintUi();
            ShowTopToast(LocalizationService.GetString("Session_ToastFileTransferOff"));
        }
    }

    private void OnLocalClipboardUpdated()
    {
        if (_isClosed || _remoteSessionEnded) return;
        if (!_sharedClipboardEnabled && !_fileTransferEnabled) return;
        Volatile.Read(ref _clipboardSync)?.Check();
    }

    internal bool OwnsClipboardWindow(IntPtr window) => _hwnd != IntPtr.Zero &&
        (window == _hwnd || GetAncestor(window, GaRoot) == _hwnd || GetAncestor(window, GaRootOwner) == _hwnd);

    private void RememberClipboardOnDeactivation() =>
        Volatile.Write(ref _clipboardSequenceOnDeactivation, WindowsClipboardHelper.GetSequenceNumber());

    private uint? GetControllerClipboardSequenceForIncoming()
    {
        uint sequence = WindowsClipboardHelper.GetSequenceNumber();
        if (IsSessionWindowForeground(out _) ||
            sequence == Volatile.Read(ref _clipboardSequenceOnDeactivation) ||
            Volatile.Read(ref _clipboardSync)?.IsOwnWrite(sequence) == true)
            return sequence;

        return null;
    }

    private void OnSessionWindowActivatedForClipboard()
    {
        if (_isClosed || _remoteSessionEnded || _launchArgs.IsLan) return;

        SendAuxFeatureConfig(force: false);


        if (_sharedClipboardEnabled || _fileTransferEnabled)
        {
            Volatile.Read(ref _clipboardSync)?.Check();
        }
    }

    private bool CanSendFilesToHostNow()
    {
        if (_isClosed || _remoteSessionEnded || !_fileTransferEnabled ||
            !_hasHostFilePolicy || !_hostAllowsFileTransfer) return false;
        var dir = App.Engine.SettingsService.Settings.FileTransferDirection;
        return dir == FileTransferDirection.Bidirectional || dir == FileTransferDirection.ControllerToHostOnly;
    }

    internal void EnableWorkspaceFileTransfer()
    {
        if (_fileTransferEnabled || TransferWorkspace == null) return;
        _fileTransferEnabled = true;
        FileTransferMenuItem.IsChecked = true;
        SendAuxFeatureConfig();
        UpdateTransferStatusHintUi();
    }

    private void OnAuxTransferProgressChanged(AuxTransferProgress p)
    {
        if (_isClosed || _remoteSessionEnded) return;

        DispatcherQueue.TryEnqueue(() =>
        {
            if (_isClosed || _remoteSessionEnded) return;

            if (p.TransferType is AuxTransferType.ClipboardText or AuxTransferType.ClipboardImage or AuxTransferType.ClipboardHtml)
            {
                if (p.State == AuxTransferState.Rejected && p.RejectReason == AuxTransferRejectReason.TooLarge)
                {
                    int maxMb = Math.Clamp(App.Engine.SettingsService.Settings.SharedClipboardMaxSizeMb, 1, 64);
                    ShowTopToast(LocalizationService.Format("Session_ToastClipboardTooLargeFmt", maxMb));
                }

                return;
            }

            if (p.TransferType != AuxTransferType.FileBatch || !_fileTransferEnabled) return;

            int pct = p.TotalBytes > 0
                ? Math.Clamp((int)Math.Round(p.TransferredBytes * 100.0 / p.TotalBytes), 0, 100)
                : 100;
            string name = string.IsNullOrWhiteSpace(p.SummaryName) ? $"{p.ItemCount}" : p.SummaryName;

            switch (p.State)
            {
                case AuxTransferState.Started:
                case AuxTransferState.Progress:
                    string status = p.IsOutgoing
                        ? LocalizationService.Format("Session_FileSendingFmt", name, pct)
                        : LocalizationService.Format("Session_FileReceivingFmt", name, pct);
                    if (status == _latestTransferStatusText) return;
                    _latestTransferStatusText = status;
                    ShowTopToast(status, persistent: true);
                    break;

                case AuxTransferState.Completed:
                    _latestTransferStatusText = string.Empty;
                    ShowTopToast(p.IsOutgoing
                        ? LocalizationService.Format("Session_FileSentFmt", p.ItemCount)
                        : LocalizationService.Format(p.PasteReplayed
                            ? "Session_FileReceivedFmt"
                            : "Session_FileReceivedReadyFmt", p.ItemCount));
                    break;

                case AuxTransferState.Rejected:
                    ClearFileTransferStatus();
                    if (p.RejectReason == AuxTransferRejectReason.TooLarge)
                    {
                        int maxMb = Math.Clamp(App.Engine.SettingsService.Settings.FileTransferMaxSizeMb, 1, 4096);
                        ShowTopToast(LocalizationService.Format("Session_ToastFileTooLargeFmt", maxMb));
                    }
                    else if (p.RejectReason == AuxTransferRejectReason.Disabled)
                    {
                        ShowTopToast(LocalizationService.GetString("Session_ToastHostFileTransferDisabled"));
                    }
                    else if (p.RejectReason == AuxTransferRejectReason.DirectionNotAllowed)
                    {
                        ShowTopToast(LocalizationService.GetString("Session_ToastFileDirectionBlocked"));
                    }

                    break;

                case AuxTransferState.Failed:
                    _latestTransferStatusText = string.Empty;
                    ShowTopToast(LocalizationService.GetString("Session_ToastFileTransferFailed"));
                    break;

                case AuxTransferState.Cancelled:
                    ClearFileTransferStatus();
                    break;
            }

            UpdateTransferStatusHintUi();
        });
    }

    private void ClearFileTransferStatus()
    {
        if (_latestTransferStatusText.Length > 0 && TopToastText.Text == _latestTransferStatusText)
            HideTopToastAnimated();
        _latestTransferStatusText = string.Empty;
    }

    private void UpdateTransferStatusHintUi()
    {
        if (TransferStatusMenuItem == null) return;

        if (!string.IsNullOrEmpty(_latestTransferStatusText))
        {
            TransferStatusMenuItem.Text = _latestTransferStatusText;
            TransferStatusMenuItem.Visibility = Visibility.Visible;
        }
        else if (_fileTransferEnabled && _hasHostFilePolicy && !_hostAllowsFileTransfer)
        {
            TransferStatusMenuItem.Text = LocalizationService.GetString("Session_ToastHostFileTransferDisabled");
            TransferStatusMenuItem.Visibility = Visibility.Visible;
        }
        else
        {
            TransferStatusMenuItem.Text = string.Empty;
            TransferStatusMenuItem.Visibility = Visibility.Collapsed;
        }
    }
}
