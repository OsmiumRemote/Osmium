using System.Collections.ObjectModel;
using System.ComponentModel;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Navigation;
using Osmium.App.Services;
using Osmium.Core.Network;
using Windows.ApplicationModel.DataTransfer;

namespace Osmium.App.Views;

public sealed partial class FileTransferPage : Page
{
    private readonly DispatcherQueueTimer _timer;
    private readonly ObservableCollection<FileTransferJobRow> _rows = [];
    private readonly Dictionary<long, FileTransferJobRow> _jobRows = new();
    private CancellationTokenSource? _pageLifetime;
    private RemoteSessionWindow? _session;
    private FileWorkspace? _workspace;
    private FileWorkspaceQueue? _queue;
    private WorkspaceFolder? _remote;
    private string _deviceId = "";
    private string _deviceName = "";
    private string _localPath = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
    private string _remoteRelative = "";
    private int _offset;
    private bool _loadingRemote;
    private bool _attemptedInitial;
    private bool _readingFiles;
    private bool _readingLocal;
    private int _localReadVersion;
    private string? _remoteError;
    private string? _notice;
    private long _lastCompletedId;

    public FileTransferPage()
    {
        InitializeComponent();
        PageTitle.Text = T("文件传输", "File transfer");
        LocalTitle.Text = T("本机", "This computer");
        EnableButton.Content = T("开启文件传输", "Enable transfer");
        ChooseFiles.Content = T("选文件上传", "Choose files");
        QueueTitle.Text = T("传输队列", "Transfer queue");
        ParallelismLabel.Text = T("并发", "Concurrent");
        Label(CancelAll, T("取消全部传输", "Cancel all transfers"));
        Label(ClearFinished, T("清除已结束的任务", "Clear finished transfers"));
        EmptyQueue.Text = T("暂无传输任务", "No transfers");
        Label(BackButton, T("返回设备", "Back to device"));
        Label(LocalUp, T("本机上级目录", "Local parent folder"));
        Label(LocalFolder, T("选择本机目录", "Choose local folder"));
        Label(RemoteUp, T("远端上级目录", "Remote parent folder"));
        Label(RemoteRefresh, T("刷新远端目录", "Refresh remote folder"));
        Label(RemoteFolder, T("新建远端文件夹", "New remote folder"));
        Label(PreviousButton, T("上一页", "Previous page"));
        Label(NextButton, T("下一页", "Next page"));
        Label(Parallelism, T("同时传输文件数", "Concurrent files"));
        Parallelism.ItemsSource = Enumerable.Range(1, FileWorkspace.MaxParallelFiles).ToArray();
        Parallelism.SelectedItem = Math.Clamp(App.Engine.SettingsService.Settings.ParallelFileTransfers,
            1, FileWorkspace.MaxParallelFiles);
        BrowserTabs.ItemsSource = new[] { T("本机", "Local"), T("远端", "Remote") };
        BrowserTabs.SelectedIndex = 0;
        FileJobs.ItemsSource = _rows;

        _timer = DispatcherQueue.CreateTimer();
        _timer.Interval = TimeSpan.FromMilliseconds(300);
        _timer.Tick += (_, _) => Refresh();
    }

    protected override void OnNavigatedTo(NavigationEventArgs e)
    {
        base.OnNavigatedTo(e);
        _deviceId = (string)e.Parameter;
        _deviceName = App.Engine.AccountService.FindPeerDevice(_deviceId)?.DeviceName ?? _deviceId;
        RemoteTitle.Text = T($"远端 · {_deviceName}", $"Remote · {_deviceName}");
        ToolTipService.SetToolTip(RemoteTitle, _deviceName);
        _pageLifetime = new CancellationTokenSource();
        if (!Directory.Exists(_localPath)) _localPath = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        _ = ReadLocalAsync(_localPath);
        Refresh();
        _timer.Start();
    }

    protected override void OnNavigatedFrom(NavigationEventArgs e)
    {
        base.OnNavigatedFrom(e);
        _timer.Stop();
        _pageLifetime?.Cancel();
        _pageLifetime?.Dispose();
        _pageLifetime = null;
    }

    internal static string T(string chinese, string english) =>
        LocalizationService.ActiveLanguage is "zh-CN" or "zh-Hans" ? chinese : english;

    private static void Label(FrameworkElement control, string name)
    {
        AutomationProperties.SetName(control, name);
        ToolTipService.SetToolTip(control, name);
    }

    private void FolderPanes_SizeChanged(object sender, SizeChangedEventArgs e) => SetBrowserLayout();

    private void BrowserTab_Changed(object sender, SelectionChangedEventArgs e) => SetBrowserLayout();

    private void SetBrowserLayout()
    {
        if (RemotePane == null || FolderPanes.ActualWidth <= 0) return;
        bool compact = FolderPanes.ActualWidth < 620;
        bool showRemote = BrowserTabs.SelectedIndex == 1;
        BrowserTabs.Visibility = compact ? Visibility.Visible : Visibility.Collapsed;
        RemotePaneColumn.Width = compact ? new GridLength(0) : new GridLength(1, GridUnitType.Star);
        Grid.SetColumn(RemotePane, compact ? 0 : 1);
        LocalPane.Visibility = compact && showRemote ? Visibility.Collapsed : Visibility.Visible;
        RemotePane.Visibility = compact && !showRemote ? Visibility.Collapsed : Visibility.Visible;
    }

    private void Refresh()
    {
        var session = App.CurrentApp?.GetRemoteWindows().FirstOrDefault(window =>
            window.MappingDeviceId == _deviceId && window.TransferSessionReady);
        var workspace = session?.TransferWorkspace;
        if (!ReferenceEquals(_workspace, workspace))
        {
            _workspace = workspace;
            if (session?.TransferQueue is { } queue)
            {
                _queue = queue;
                _jobRows.Clear();
                _rows.Clear();
                _lastCompletedId = 0;
            }
            _remote = null;
            _remoteRelative = "";
            _offset = 0;
            _attemptedInitial = false;
            _remoteError = null;
            _notice = null;
            PresentRemote();
        }
        _session = session;
        if (CanUseWorkspace && !_attemptedInitial && !_loadingRemote)
        {
            _attemptedInitial = true;
            _ = ReadRemoteAsync("", 0);
        }
        if (!CanUseWorkspace) _attemptedInitial = false;

        RefreshQueue();
        RefreshControls();
    }

    private bool CanUseWorkspace => _workspace != null &&
        _session is { IsDirectTransferRoute: true, WorkspaceFileTransferEnabled: true };

    private bool CanUpload => CanUseWorkspace && !_loadingRemote && _remote?.CanUpload == true;
    private bool CanDownload => CanUseWorkspace && !_loadingRemote && _remote?.CanDownload == true;

    private void RefreshControls()
    {
        if (ConnectionText == null) return;
        string status = _session == null
            ? T("请先进入该设备的远程控制会话。", "Connect to this device to transfer files.")
            : !_session.IsDirectTransferRoute
                ? T("等待 P2P 直连。", "Waiting for a direct P2P connection.")
                : _workspace == null
                    ? T("文件传输需要加密会话。", "File transfer requires an encrypted session.")
                    : !_session.WorkspaceFileTransferEnabled
                        ? T("请开启本次会话的文件传输。", "Enable file transfer for this session.")
                        : _remoteError ?? (_loadingRemote
                            ? T("正在读取远端目录…", "Reading the remote folder…")
                            : T($"{_deviceName} · P2P 直连", $"{_deviceName} · Direct connection"));
        ConnectionText.Text = _notice ?? status;
        EnableButton.Visibility = _workspace != null && _session is
            { WorkspaceFileTransferEnabled: false, IsDirectTransferRoute: true } ? Visibility.Visible : Visibility.Collapsed;
        int localSelected = LocalFiles.SelectedItems.Count;
        int remoteSelected = RemoteFiles.SelectedItems.OfType<FileTransferEntryRow>().Count(row => !row.Entry.Directory);
        UploadSelected.Content = localSelected == 0 ? T("上传所选", "Upload selected")
            : T($"上传所选 ({localSelected})", $"Upload selected ({localSelected})");
        DownloadSelected.Content = remoteSelected == 0 ? T("下载所选", "Download selected")
            : T($"下载所选 ({remoteSelected})", $"Download selected ({remoteSelected})");
        UploadSelected.IsEnabled = CanUpload && !_readingFiles && !_readingLocal && localSelected > 0;
        DownloadSelected.IsEnabled = CanDownload && !_readingLocal && remoteSelected > 0;
        ChooseFiles.IsEnabled = CanUpload && !_readingFiles;
        LocalUp.IsEnabled = !_readingLocal && Path.GetDirectoryName(_localPath) != null;
        RemoteUp.IsEnabled = CanUseWorkspace && !_loadingRemote && _remoteRelative.Length > 0;
        RemoteRefresh.IsEnabled = CanUseWorkspace && !_loadingRemote;
        RemoteFolder.IsEnabled = CanUpload;
        PreviousButton.IsEnabled = CanUseWorkspace && !_loadingRemote && _offset > 0;
        NextButton.IsEnabled = CanUseWorkspace && !_loadingRemote && _remote?.Next != null;
        RemotePaging.Visibility = _offset > 0 || _remote?.Next != null ? Visibility.Visible : Visibility.Collapsed;
        DropLabel.Text = _readingFiles ? T("正在读取待上传文件…", "Reading files to upload…")
            : T("拖放文件或文件夹", "Drop files or folders");
        DropPath.Text = _remote is { } folder ? T($"保存到 {folder.Path}", $"Save to {folder.Path}")
            : T("连接后选择远端接收目录", "Choose the remote destination after connecting");
        ToolTipService.SetToolTip(DropPath, _remote?.Path);
        LocalEmpty.Text = _readingLocal ? T("正在读取目录…", "Reading folder…")
            : T("此目录为空", "This folder is empty");
        LocalEmpty.Visibility = _readingLocal || LocalFiles.Items.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        RemoteEmpty.Text = _loadingRemote ? T("正在读取远端…", "Reading remote folder…")
            : _remote == null ? T("等待远端连接", "Waiting for the remote device")
            : T("此目录为空", "This folder is empty");
        RemoteEmpty.Visibility = _loadingRemote || RemoteFiles.Items.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private async Task ReadLocalAsync(string path)
    {
        if (_pageLifetime is not { } lifetime) return;
        var token = lifetime.Token;
        var version = ++_localReadVersion;
        _readingLocal = true;
        RefreshControls();
        try
        {
            var entries = await Task.Run(() => new DirectoryInfo(path).EnumerateFileSystemInfos()
                .Where(item => FileWorkspace.IsPortableName(item.Name) &&
                    (item.Attributes & (FileAttributes.ReparsePoint | FileAttributes.Device)) == 0)
                .Select(item =>
                {
                    token.ThrowIfCancellationRequested();
                    return new WorkspaceEntry(item.Name, item is DirectoryInfo, item is FileInfo file ? file.Length : 0,
                        new DateTimeOffset(item.LastWriteTimeUtc).ToUnixTimeMilliseconds());
                })
                .OrderByDescending(item => item.Directory).ThenBy(item => item.Name, StringComparer.CurrentCultureIgnoreCase)
                .Select(item => new FileTransferEntryRow(item)).ToArray(), token);
            if (token.IsCancellationRequested || version != _localReadVersion) return;
            _notice = null;
            _localPath = path;
            LocalPath.Text = path;
            ToolTipService.SetToolTip(LocalPath, path);
            LocalFiles.ItemsSource = entries;
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
        {
            if (!token.IsCancellationRequested && version == _localReadVersion)
                _notice = T("无法读取这个本机目录。", "The local folder could not be read.");
        }
        finally
        {
            if (version == _localReadVersion)
            {
                _readingLocal = false;
                if (!token.IsCancellationRequested) RefreshControls();
            }
        }
    }

    private async Task ReadRemoteAsync(string relative, int offset)
    {
        if (_workspace is not { } workspace || _loadingRemote ||
            _pageLifetime is not { } lifetime || !CanUseWorkspace) return;
        var token = lifetime.Token;
        _loadingRemote = true;
        _notice = null;
        _remoteError = null;
        RefreshControls();
        try
        {
            var folder = await workspace.ListRemoteAsync(relative, offset, token);
            if (token.IsCancellationRequested || !ReferenceEquals(workspace, _workspace)) return;
            _remote = folder;
            _remoteRelative = relative;
            _offset = offset;
            PresentRemote();
        }
        catch (OperationCanceledException) { }
        catch (FileWorkspaceException ex)
        {
            if (!token.IsCancellationRequested)
            {
                _remoteError = ErrorText(ex.Code);
                if (ex.Code is "denied" or "unsupported")
                {
                    _remote = null;
                    PresentRemote();
                }
            }
        }
        finally
        {
            _loadingRemote = false;
            if (!token.IsCancellationRequested) RefreshControls();
        }
    }

    private void PresentRemote()
    {
        RemotePath.Text = _remote?.Path ?? "—";
        ToolTipService.SetToolTip(RemotePath, _remote?.Path);
        RemoteFiles.ItemsSource = _remote?.Entries.Select(entry => new FileTransferEntryRow(entry)).ToArray();
    }

    private async void Enable_Click(object sender, RoutedEventArgs e)
    {
        _session?.EnableWorkspaceFileTransfer();
        await Task.Delay(300);
        if (_pageLifetime != null) Refresh();
    }

    private void Back_Click(object sender, RoutedEventArgs e) =>
        App.MainWindowInstance?.NavigateToPeerFromFileTransfer(_deviceId);

    private async void LocalUp_Click(object sender, RoutedEventArgs e)
    {
        if (Path.GetDirectoryName(_localPath) is { } parent) await ReadLocalAsync(parent);
    }

    private async void LocalFolder_Click(object sender, RoutedEventArgs e)
    {
        if (App.MainWindowInstance is not { } window) return;
        var picker = new Microsoft.Windows.Storage.Pickers.FolderPicker(window.AppWindow.Id);
        try
        {
            var folder = await picker.PickSingleFolderAsync();
            if (folder != null && _pageLifetime != null) await ReadLocalAsync(folder.Path);
        }
        catch (Exception)
        {
            _notice = T("无法打开目录选择器。", "Unable to open the folder picker.");
            RefreshControls();
        }
    }

    private async void LocalFiles_DoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        if (!_readingLocal && LocalFiles.SelectedItem is FileTransferEntryRow { Entry.Directory: true } row)
            await ReadLocalAsync(Path.Combine(_localPath, row.Name));
    }

    private async void RemoteFiles_DoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        if (RemoteFiles.SelectedItem is FileTransferEntryRow { Entry.Directory: true } row)
            await ReadRemoteAsync(WithinRemote(row.Name), 0);
    }

    private async void RemoteUp_Click(object sender, RoutedEventArgs e)
    {
        int slash = _remoteRelative.LastIndexOf('/');
        await ReadRemoteAsync(slash < 0 ? "" : _remoteRelative[..slash], 0);
    }

    private async void RemoteRefresh_Click(object sender, RoutedEventArgs e) =>
        await ReadRemoteAsync(_remoteRelative, _offset);

    private async void Previous_Click(object sender, RoutedEventArgs e) =>
        await ReadRemoteAsync(_remoteRelative, Math.Max(0, _offset - 24));

    private async void Next_Click(object sender, RoutedEventArgs e)
    {
        if (_remote?.Next is { } next) await ReadRemoteAsync(_remoteRelative, next);
    }

    private async void RemoteFolder_Click(object sender, RoutedEventArgs e)
    {
        if (!CanUpload || _workspace is not { } workspace || XamlRoot == null || _pageLifetime == null) return;
        var token = _pageLifetime.Token;
        string parent = _remoteRelative;
        var name = new TextBox { Header = T("文件夹名称", "Folder name"), MaxLength = 255 };
        var dialog = new ContentDialog
        {
            Title = T("新建远端文件夹", "New remote folder"),
            Content = name,
            XamlRoot = XamlRoot,
            PrimaryButtonText = T("新建", "Create"),
            CloseButtonText = T("取消", "Cancel"),
            IsPrimaryButtonEnabled = false
        };
        name.TextChanged += (_, _) => dialog.IsPrimaryButtonEnabled = FileWorkspace.IsPortableName(name.Text.Trim());
        if (await dialog.ShowAsync() != ContentDialogResult.Primary || token.IsCancellationRequested) return;
        try
        {
            await workspace.CreateRemoteFolderAsync(JoinRemote(parent, name.Text.Trim()), token);
            await ReadRemoteAsync(parent, 0);
        }
        catch (OperationCanceledException) { }
        catch (FileWorkspaceException ex) { _notice = ErrorText(ex.Code); RefreshControls(); }
    }

    private void Selection_Changed(object sender, SelectionChangedEventArgs e) => RefreshControls();

    private async void UploadSelected_Click(object sender, RoutedEventArgs e) =>
        await EnqueueUploadsAsync(LocalFiles.SelectedItems.OfType<FileTransferEntryRow>()
            .Select(row => Path.Combine(_localPath, row.Name)).ToArray());

    private void DownloadSelected_Click(object sender, RoutedEventArgs e)
    {
        if (!CanDownload || _readingLocal || _queue == null || _remote == null) return;
        var files = RemoteFiles.SelectedItems.OfType<FileTransferEntryRow>().Where(row => !row.Entry.Directory)
            .Select(row => (row.Name, WithinRemote(row.Name), _localPath, Path.Combine(_localPath, row.Name),
                row.Entry.Size)).ToArray();
        _queue.Enqueue(false, files);
        RefreshQueue();
    }

    private void Remote_DragOver(object sender, DragEventArgs e)
    {
        bool allowed = CanUpload && !_readingFiles && e.DataView.Contains(StandardDataFormats.StorageItems);
        e.AcceptedOperation = allowed ? DataPackageOperation.Copy : DataPackageOperation.None;
        DropHighlight.Visibility = allowed ? Visibility.Visible : Visibility.Collapsed;
        if (allowed && _remote != null)
            e.DragUIOverride.Caption = T($"上传到 {_remote.Path}", $"Upload to {_remote.Path}");
        e.Handled = true;
    }

    private void Remote_DragLeave(object sender, DragEventArgs e) => DropHighlight.Visibility = Visibility.Collapsed;

    private async void Remote_Drop(object sender, DragEventArgs e)
    {
        DropHighlight.Visibility = Visibility.Collapsed;
        if (!CanUpload || !e.DataView.Contains(StandardDataFormats.StorageItems)) return;
        e.Handled = true;
        var deferral = e.GetDeferral();
        string relative = _remoteRelative;
        string? path = _remote?.Path;
        try
        {
            var items = await e.DataView.GetStorageItemsAsync();
            await EnqueueUploadsAsync(items.Select(item => item.Path).ToArray(), relative, path);
        }
        catch (Exception)
        {
            _notice = T("无法读取拖入的文件。", "Unable to read the dropped files.");
            RefreshControls();
        }
        finally { deferral.Complete(); }
    }

    private async void ChooseFiles_Click(object sender, RoutedEventArgs e)
    {
        if (!CanUpload || App.MainWindowInstance is not { } window) return;
        string relative = _remoteRelative;
        string? path = _remote?.Path;
        try
        {
            var picker = new Microsoft.Windows.Storage.Pickers.FileOpenPicker(window.AppWindow.Id);
            picker.FileTypeFilter.Add("*");
            var files = await picker.PickMultipleFilesAsync();
            if (files != null) await EnqueueUploadsAsync(files.Select(file => file.Path).ToArray(), relative, path);
        }
        catch (Exception)
        {
            _notice = T("无法打开文件选择器。", "Unable to open the file picker.");
            RefreshControls();
        }
    }

    private async Task EnqueueUploadsAsync(string[] paths, string? relative = null, string? absolute = null)
    {
        if (!CanUpload || _readingFiles || paths.Length == 0 || _queue is not { } queue || _pageLifetime == null) return;
        var token = _pageLifetime.Token;
        relative ??= _remoteRelative;
        absolute ??= _remote!.Path;
        _readingFiles = true;
        _notice = null;
        RefreshControls();
        try
        {
            var files = await Task.Run(() => CollectFiles(paths, relative, absolute, token), token);
            if (token.IsCancellationRequested || !ReferenceEquals(queue, _queue)) return;
            if (files.Count == 0)
                _notice = T("所选内容里没有可上传的文件。", "No transferable files were selected.");
            else
                queue.Enqueue(true, files);
            RefreshQueue();
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
        {
            _notice = T("无法读取所选文件或目录。", "Unable to read the selected files or folders.");
        }
        finally
        {
            _readingFiles = false;
            if (!token.IsCancellationRequested) RefreshControls();
        }
    }

    private static List<(string Name, string Source, string Target, string DisplayTarget, long Size)> CollectFiles(
        string[] paths, string relative, string absolute, CancellationToken token)
    {
        var result = new List<(string, string, string, string, long)>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var pending = new Stack<(string Source, string Parent)>();
        foreach (var path in paths.Reverse())
            if (!string.IsNullOrWhiteSpace(path)) pending.Push((path, relative));

        char separator = absolute.Contains('\\') ? '\\' : '/';
        while (pending.TryPop(out var item))
        {
            token.ThrowIfCancellationRequested();
            var source = Path.GetFullPath(item.Source);
            var name = Path.GetFileName(source.TrimEnd(Path.DirectorySeparatorChar));
            if (!FileWorkspace.IsPortableName(name) || !seen.Add(source)) continue;
            var attributes = File.GetAttributes(source);
            if ((attributes & (FileAttributes.ReparsePoint | FileAttributes.Device)) != 0) continue;
            string target = JoinRemote(item.Parent, name);
            if ((attributes & FileAttributes.Directory) != 0)
            {
                foreach (var child in Directory.EnumerateFileSystemEntries(source))
                    pending.Push((child, target));
                continue;
            }
            string suffix = relative.Length == 0 ? target : target[(relative.Length + 1)..];
            string displayPath = absolute.TrimEnd('/', '\\') + separator + suffix.Replace('/', separator);
            result.Add((name, source, target, displayPath, new FileInfo(source).Length));
        }
        return result;
    }

    private string WithinRemote(string name) => JoinRemote(_remoteRelative, name);
    private static string JoinRemote(string directory, string name) => directory.Length == 0 ? name : $"{directory}/{name}";

    private void Parallelism_Changed(object sender, SelectionChangedEventArgs e)
    {
        if (Parallelism.SelectedItem is not int value) return;
        _queue?.SetParallelism(value);
        var settings = App.Engine.SettingsService.Settings;
        if (settings.ParallelFileTransfers == value) return;
        settings.ParallelFileTransfers = value;
        App.Engine.SettingsService.SaveSettings();
    }

    private void CancelAll_Click(object sender, RoutedEventArgs e) { _queue?.Cancel(); RefreshQueue(); }
    private void ClearFinished_Click(object sender, RoutedEventArgs e) { _queue?.ClearFinished(); RefreshQueue(); }

    private void CancelJob_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button { Tag: long id }) _queue?.Cancel(id);
        RefreshQueue();
    }

    private void RefreshQueue()
    {
        var items = _queue?.Snapshot() ?? [];
        var ids = items.Select(job => job.Id).ToHashSet();
        foreach (var expired in _jobRows.Keys.Where(id => !ids.Contains(id)).ToArray())
        {
            _rows.Remove(_jobRows[expired]);
            _jobRows.Remove(expired);
        }
        foreach (var job in items)
        {
            if (_jobRows.TryGetValue(job.Id, out var row))
                row.Update(job);
            else
            {
                _jobRows[job.Id] = row = new FileTransferJobRow(job);
                _rows.Add(row);
            }
        }

        var batch = items.Length == 0 ? [] : items.Where(job => job.Batch == items[^1].Batch).ToArray();
        int done = batch.Count(job => job.State == FileJobState.Completed);
        int failed = batch.Count(job => job.State == FileJobState.Failed);
        int cancelled = batch.Count(job => job.State == FileJobState.Cancelled);
        bool active = batch.Any(job => job.Active);
        decimal total = batch.Sum(job => (decimal)job.Size);
        decimal sent = batch.Sum(job => (decimal)job.Bytes);
        double percentage = Percentage(sent, total, batch.Length > 0 && done == batch.Length);
        string counts = T($"已完成 {done}/{batch.Length} 个", $"{done}/{batch.Length} completed");
        if (failed > 0) counts += T($" · {failed} 个失败", $" · {failed} failed");
        if (cancelled > 0) counts += T($" · {cancelled} 个已取消", $" · {cancelled} cancelled");
        var remaining = batch.Where(job => job.Active).Sum(job => (double)Math.Max(0, job.Size - job.Bytes));
        TotalProgress.Value = percentage;
        TotalPercent.Text = $"{percentage:0.00}%";
        TotalStats.Text = $"{counts}  ·  {SpeedAndTime(batch.Sum(job => job.Speed), remaining)}";
        bool hasJobs = items.Length > 0;
        QueueRow.Height = hasJobs ? new GridLength(0.85, GridUnitType.Star) : GridLength.Auto;
        QueueRow.MinHeight = hasJobs ? 132 : 0;
        BatchSummary.Visibility = hasJobs ? Visibility.Visible : Visibility.Collapsed;
        EmptyQueue.Visibility = hasJobs ? Visibility.Collapsed : Visibility.Visible;
        FileJobs.Visibility = hasJobs ? Visibility.Visible : Visibility.Collapsed;
        CancelAll.IsEnabled = active;
        ClearFinished.IsEnabled = !active && items.Any(job => !job.Active);

        if (!active && !_loadingRemote && CanUseWorkspace && _pageLifetime != null)
        {
            var saved = items.Where(job => job.Id > _lastCompletedId && job.State == FileJobState.Completed).ToArray();
            if (saved.Length == 0) return;
            _lastCompletedId = saved.Max(job => job.Id);
            if (saved.Any(job => !job.Upload) && !_readingLocal && LocalFiles.SelectedItems.Count == 0)
                _ = ReadLocalAsync(_localPath);
            if (saved.Any(job => job.Upload) && RemoteFiles.SelectedItems.Count == 0)
                _ = ReadRemoteAsync(_remoteRelative, _offset);
        }
    }

    internal static double Percentage(decimal bytes, decimal total, bool complete) =>
        complete ? 100 : total <= 0 ? 0 : Math.Clamp((double)(100 * bytes / total), 0, 99.99);

    internal static string SpeedAndTime(double speed, double remaining)
    {
        var eta = remaining > 0 && speed >= 1
            ? TimeSpan.FromSeconds(Math.Min(remaining / speed, TimeSpan.FromDays(365).TotalSeconds)) : (TimeSpan?)null;
        string time = eta is not { } duration ? "—"
            : duration.TotalDays >= 1 ? T($"{Math.Ceiling(duration.TotalDays)} 天", $"{Math.Ceiling(duration.TotalDays)} days")
            : duration.TotalHours >= 1 ? duration.ToString(@"hh\:mm\:ss")
            : duration.ToString(@"mm\:ss");
        return $"{speed / 1_000_000:0.00} MB/s  ·  {T("剩余约", "ETA")} {time}";
    }

    internal static string DisplaySize(long size) => size >= 1_000_000_000_000 ? $"{size / 1e12:0.00} TB"
        : size >= 1_000_000_000 ? $"{size / 1e9:0.00} GB"
        : size >= 1_000_000 ? $"{size / 1e6:0.00} MB"
        : size >= 1000 ? $"{size / 1000.0:0.00} KB" : $"{size} B";

    internal static string Status(FileJobSnapshot job) => job.State switch
    {
        FileJobState.Queued => T("排队中", "Queued"),
        FileJobState.Transferring when job.Bytes == job.Size => T("等待保存确认", "Waiting for save confirmation"),
        FileJobState.Transferring => T("传输中", "Transferring"),
        FileJobState.Completed => T("已保存", "Saved"),
        FileJobState.Cancelled => T("已取消", "Cancelled"),
        _ => ErrorText(job.Error)
    };

    private static string ErrorText(string? code) => code switch
    {
        "direct" => T("P2P 直连已断开。", "The direct P2P link disconnected."),
        "unsupported" => T("请将远端 Osmium 更新到支持此页面的版本。", "Update Osmium on the remote device to use this page."),
        "denied" => T("远端文件传输权限或方向受限。", "The file transfer permission or direction is restricted."),
        "target" => T("无法访问目标路径。", "Unable to access the destination path."),
        "source" or "changed" => T("源文件已变更或不可读。", "The source file changed or could not be read."),
        "size" => T("远端拒绝了该文件大小。", "The remote device rejected this file size."),
        "busy" => T("远端文件队列已满。", "The remote transfer queue is full."),
        "timeout" => T("等待远端应答超时。", "The remote device did not respond in time."),
        _ => T("传输中断或文件未能保存。", "The transfer stopped or the file could not be saved.")
    };
}

public sealed record FileTransferEntryRow(WorkspaceEntry Entry)
{
    public string Glyph => Entry.Directory ? "\uE8B7" : "\uE8A5";
    public string Name => Entry.Name;
    public string Size => Entry.Directory ? "—" : FileTransferPage.DisplaySize(Entry.Size);
    public string Modified => DateTimeOffset.FromUnixTimeMilliseconds(Entry.Modified).ToLocalTime().ToString("g");
}

public sealed class FileTransferJobRow : INotifyPropertyChanged
{
    public long Id => Current.Id;
    private FileJobSnapshot Current { get; set; }

    internal FileTransferJobRow(FileJobSnapshot job) => Current = job;
    public string Title => (Current.Upload ? "↑ " : "↓ ") + Current.Name;
    public string Paths => $"{Current.Source}  →  {Current.Destination}";
    public double Percent => FileTransferPage.Percentage(Current.Bytes, Current.Size, Current.State == FileJobState.Completed);
    public string PercentText => $"{Percent:0.00}%";
    public string CancelLabel => FileTransferPage.T("取消", "Cancel");
    public Visibility CancelVisibility => Current.Active ? Visibility.Visible : Visibility.Collapsed;
    public string Metrics => $"{FileTransferPage.Status(Current)}  ·  " +
        $"{FileTransferPage.DisplaySize(Current.Bytes)} / {FileTransferPage.DisplaySize(Current.Size)}  ·  {FileTransferPage.SpeedAndTime(Current.Speed, Current.Size - Current.Bytes)}";

    public event PropertyChangedEventHandler? PropertyChanged;

    internal void Update(FileJobSnapshot next)
    {
        if (next == Current) return;
        Current = next;
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Paths)));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Percent)));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(PercentText)));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Metrics)));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(CancelVisibility)));
    }
}
