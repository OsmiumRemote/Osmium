using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using Osmium.Update;

namespace Osmium.Updater;

internal sealed class ServiceRestartException(Exception inner) : Exception(null, inner);

internal sealed class InstalledService : IDisposable
{
    private const string ServiceName = "OsmiumSvc";
    private const uint Stopped = 1;
    private const uint StartPending = 2;
    private const uint StopPending = 3;
    private const uint Running = 4;
    private readonly nint _service;
    private readonly string _root;

    private InstalledService(nint service, string root) => (_service, _root) = (service, root);

    internal static bool SessionActive()
    {
        nint desktop = OpenMutex(0x100000, false, @"Global\OsmiumDesktopUiActive");
        if (desktop != 0)
        {
            CloseHandle(desktop);
            return true;
        }
        if (Marshal.GetLastWin32Error() == 5) return true;
        nint handle = OpenEvent(0x100000, false, @"Global\OsmiumServiceHostStreaming");
        if (handle == 0) return Marshal.GetLastWin32Error() == 5;
        try { return WaitForSingleObject(handle, 0) == 0; }
        finally { CloseHandle(handle); }
    }

    internal static async Task WaitForIdleAsync(IProgress<UpdateProgress> progress, CancellationToken token)
    {
        while (SessionActive())
        {
            progress.Report(new(UpdateStage.Waiting, 0, 0));
            await Task.Delay(500, token);
        }
    }

    internal static InstalledService? Open(string root)
    {
        if (!WindowsUpdateLocation.OwnsSystemService(root)) return null;
        if (!UpdateTransaction.IsProtectedInstall(root) || !UpdateTransaction.IsElevated) throw new UnauthorizedAccessException();
        nint manager = OpenSCManager(null, null, 1);
        if (manager == 0) throw new Win32Exception();
        try
        {
            nint service = OpenService(manager, ServiceName, 0x34);
            if (service == 0) throw new Win32Exception();
            return new InstalledService(service, root);
        }
        finally { CloseServiceHandle(manager); }
    }

    internal async Task StopAsync(IProgress<UpdateProgress> progress, CancellationToken token)
    {
        await WaitForIdleAsync(progress, token);
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(token);
        deadline.CancelAfter(TimeSpan.FromSeconds(45));
        uint state = await StableStateAsync(deadline.Token);
        if (state == Stopped) return;
        if (state != Running) throw new InvalidOperationException();

        // This must survive both a stop before journal creation and a commit before restart.
        await ReleaseIndex.WriteAtomicAsync(WindowsUpdateLocation.ServiceRestartPath(_root), "1"u8.ToArray(), deadline.Token);
        if (!ControlService(_service, 1, out _)) throw new Win32Exception();
        await WaitForStateAsync(Stopped, deadline.Token);
    }

    internal async Task RestoreAsync()
    {
        string marker = WindowsUpdateLocation.ServiceRestartPath(_root);
        if (!File.Exists(marker) || UpdateTransaction.HasJournal(_root)) return;
        ReleaseIndex.RequirePlainPath(marker);
        try
        {
            using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(45));
            if (await StableStateAsync(deadline.Token) == Stopped &&
                !StartService(_service, 0, 0) && Marshal.GetLastWin32Error() != 1056) throw new Win32Exception();
            await WaitForStateAsync(Running, deadline.Token);
        }
        catch (Exception error) when (error is Win32Exception or OperationCanceledException)
        {
            throw new ServiceRestartException(error);
        }
        File.Delete(marker);
    }

    private async Task<uint> StableStateAsync(CancellationToken token)
    {
        uint state;
        while ((state = State()) is StartPending or StopPending) await Task.Delay(200, token);
        return state;
    }

    private uint State() => QueryServiceStatus(_service, out var status) ? status.CurrentState : throw new Win32Exception();

    private async Task WaitForStateAsync(uint state, CancellationToken token)
    {
        while (State() != state) await Task.Delay(200, token);
    }

    public void Dispose() => CloseServiceHandle(_service);

    [StructLayout(LayoutKind.Sequential)]
    private struct ServiceStatus
    {
        public uint Type;
        public uint CurrentState;
        public uint Accepted;
        public uint ExitCode;
        public uint ServiceCode;
        public uint Checkpoint;
        public uint WaitHint;
    }

    [DllImport("advapi32.dll", EntryPoint = "OpenSCManagerW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern nint OpenSCManager(string? machine, string? database, uint access);

    [DllImport("advapi32.dll", EntryPoint = "OpenServiceW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern nint OpenService(nint manager, string name, uint access);

    [DllImport("advapi32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool QueryServiceStatus(nint service, out ServiceStatus status);

    [DllImport("advapi32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool ControlService(nint service, uint control, out ServiceStatus status);

    [DllImport("advapi32.dll", EntryPoint = "StartServiceW", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool StartService(nint service, uint argc, nint argv);

    [DllImport("advapi32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CloseServiceHandle(nint service);

    [DllImport("kernel32.dll", EntryPoint = "OpenEventW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern nint OpenEvent(uint access, [MarshalAs(UnmanagedType.Bool)] bool inherit, string name);

    [DllImport("kernel32.dll", EntryPoint = "OpenMutexW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern nint OpenMutex(uint access, [MarshalAs(UnmanagedType.Bool)] bool inherit, string name);

    [DllImport("kernel32.dll")]
    private static extern uint WaitForSingleObject(nint handle, uint milliseconds);

    [DllImport("kernel32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CloseHandle(nint handle);
}
