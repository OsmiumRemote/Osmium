using Microsoft.UI.Xaml;
using Microsoft.Windows.AppLifecycle;
using Osmium.App.Services;
using Osmium.App.Views;
using Osmium.Core.Models;
using Osmium.Core.Services;

namespace Osmium.App;

public partial class App : Application
{
    public static App? CurrentApp
    {
        get;
        private set;
    }

    public static EngineService Engine
    {
        get;
        private set;
    } = null!;

    public static MainWindow? MainWindowInstance
    {
        get;
        private set;
    }

    // Several remote windows can be open at once (issue #28): one per controlled device.
    private readonly Dictionary<string, RemoteSessionWindow> _remoteWindows = new(StringComparer.Ordinal);
    private readonly HashSet<RemoteSessionWindow> _connectionWindows = [];
    private readonly object _remoteWindowsLock = new();

    public bool IsRemoteControlInProgress =>
        (Engine?.Coordinator.IsAnyRemoteSessionActive ?? false) || HasRemoteWindows;

    private bool HasRemoteWindows
    {
        get
        {
            lock (_remoteWindowsLock) return _remoteWindows.Count > 0 || _connectionWindows.Count > 0;
        }
    }

    internal RemoteSessionWindow[] GetRemoteWindows()
    {
        lock (_remoteWindowsLock) return _remoteWindows.Values.ToArray();
    }

    // A signed-in observer sees the same busy flag. Only our live session knows its mode.
    internal static string? LocalSessionBadge(AccountDeviceDto peer)
    {
        if (CurrentApp is not { } app || !peer.IsOnline) return null;
        string target = DeviceIdentity.NormalizeDeviceId(peer.DeviceId);
        if (target.Length == 0 || target == Engine.SettingsService.Identity.DeviceId) return null;
        if (!string.IsNullOrWhiteSpace(peer.ControllerDeviceId) &&
            DeviceIdentity.NormalizeDeviceId(peer.ControllerDeviceId) != Engine.SettingsService.Identity.DeviceId)
            return null;

        lock (app._remoteWindowsLock)
        {
            foreach (var (sessionId, window) in app._remoteWindows)
            {
                if (!string.IsNullOrEmpty(peer.ActiveSessionId) && sessionId != peer.ActiveSessionId) continue;
                if (window.SessionBadgeFor(target) is { } badge) return badge;
            }
        }
        return null;
    }

    internal static string DeviceStatusKey(AccountDeviceDto peer) =>
        LocalSessionBadge(peer) ?? (peer.IsBeingControlled ? "Status_Streaming" :
            peer.IsOnline ? "Status_Online" : "Status_Offline");

    internal bool IsRemoteClipboardWindow(IntPtr window) =>
        window != IntPtr.Zero && GetRemoteWindows().Any(session => session.OwnsClipboardWindow(window));

    internal Task<bool> DispatchClipboardAsync(Func<bool> action)
    {
        var queue = MainWindowInstance?.DispatcherQueue;
        if (queue == null) return Task.FromResult(false);
        if (queue.HasThreadAccess) return Task.FromResult(action());
        var result = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        if (!queue.TryEnqueue(() =>
        {
            try { result.SetResult(action()); }
            catch (Exception ex) { result.SetException(ex); }
        })) result.SetResult(false);
        return result.Task;
    }

    private void CloseAllRemoteWindows()
    {
        RemoteSessionWindow[] windows;
        lock (_remoteWindowsLock)
        {
            windows = _remoteWindows.Values.Concat(_connectionWindows).ToArray();
            _remoteWindows.Clear();
            _connectionWindows.Clear();
        }

        foreach (var window in windows)
        {
            try
            {
                window.Close();
            }
            catch
            {
            }
        }
    }

    public App()
    {
        CurrentApp = this;
        InitializeComponent();
        UnhandledException += OnAppUnhandledException;
        Engine = new EngineService();
        LocalizationService.Initialize(Engine.SettingsService.Settings.Language, Engine.SettingsService.DataDirectory);
        try
        {
            if (StartupWindowsUpdate.HasSignedUpdater) Engine.Signaling.RemoteUpdateRequested = QueueRemoteUpdate;
            if (StartupWindowsUpdate.StartupFailure is { } failure)
                Engine.Logging.Warn($"Startup update skipped: {failure}");
            Engine.Initialize(LocalizationService.GetString("Set_KeepAwake"));
        }
        catch (Exception ex)
        {
            Engine.Logging.Error($"Engine initialization exception: {ex}");
        }

        Engine.Coordinator.IsRemoteClipboardWindow = IsRemoteClipboardWindow;
        Engine.Coordinator.OnClipboardThread = DispatchClipboardAsync;
        Engine.Coordinator.Localizer = (key, args) => LocalizationService.Format(key, args);
        Engine.AccountService.Localizer = (key, args) => LocalizationService.Format(key, args);

        if (Engine.SettingsService.Settings.UiTheme == AppThemePreference.Light)
            RequestedTheme = ApplicationTheme.Light;
        else if (Engine.SettingsService.Settings.UiTheme == AppThemePreference.Dark)
            RequestedTheme = ApplicationTheme.Dark;

        try
        {
            var appInstance = AppInstance.GetCurrent();
            appInstance.Activated += App_Activated;
        }
        catch
        {
        }
    }

    private void App_Activated(object? sender, AppActivationArguments e)
    {
        MainWindowInstance?.DispatcherQueue?.TryEnqueue(() =>
        {
            MainWindowInstance?.RestoreFromTray();
        });
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        Helpers.StartupHelper.SyncExecutablePathIfEnabled();
        var window = new MainWindow();
        MainWindowInstance = window;
        InitializeMessageCenter(window);
        InitializeBossKey(MainWindowInstance);
        Engine.Coordinator.LaunchRemoteSessionAsync = LaunchRemoteSessionWindowAsync;
        Engine.Coordinator.SolveRemoteCaptchaAsync = SolveRemoteCaptchaOnUiAsync;
        Engine.AccountService.SolveReadCaptchaAsync = SolveRemoteCaptchaOnUiAsync;
        Engine.Coordinator.RemoteSessionStateChanged += OnUpdateSessionStateChanged;
        bool signedInAtLaunch = Engine.AccountService.IsLoggedIn;
        _ = Engine.AccountService.InitializeOnStartupAsync();
        MainWindowInstance.Activated += (_, args) =>
        {
            TryShowUpdateAnnouncement();
            if (args.WindowActivationState != WindowActivationState.Deactivated)
                _ = MessageCenter?.RefreshAsync();
        };
        MainWindowInstance.Closed += (_, _) =>
        {
            Engine.Coordinator.RemoteSessionStateChanged -= OnUpdateSessionStateChanged;
            StopUpdateAnnouncements();
            StopMessageCenter(window);
            CloseAllRemoteWindows();

            Engine.Dispose();
        };

        var s = Engine.SettingsService.Settings;
        if (Program.LaunchedAtStartup && (s.CloseToTray || s.HideToTrayOnMinimize))
        {
            MainWindowInstance.HideToTray();
        }
        else
        {
            if (s.ShowLaunchAnimation && !signedInAtLaunch)
            {
                MainWindowInstance.ShowLaunchSplash();
            }
            MainWindowInstance.Activate();
        }

        _ = InputDriverSetup.InstallMissingOnLaunchAsync();
        if (!Program.StartupUpdateChecked) _ = CheckForUpdateAsync();
    }

    private Task<bool> SolveRemoteCaptchaOnUiAsync(AccountChallengeInfo challenge)
    {
        var tcs = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        var queue = MainWindowInstance?.DispatcherQueue;
        if (queue == null)
        {
            tcs.TrySetResult(false);
            return tcs.Task;
        }

        queue.TryEnqueue(async () =>
        {
            try
            {
                var res = await CloudCaptchaWindow.ShowChallengeAsync<object>(Engine.AccountService, challenge);
                tcs.TrySetResult(res is { Ok: true });
            }
            catch
            {
                tcs.TrySetResult(false);
            }
        });

        return tcs.Task;
    }

    private void OnAppUnhandledException(object sender, Microsoft.UI.Xaml.UnhandledExceptionEventArgs e)
    {
        e.Handled = true;
        Program.ReportFatalError("WinUI.UnhandledException", e.Exception, showDialog: true,
            startup: MainWindowInstance == null);
        Environment.Exit(-1);
    }
}
