using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using Osmium.Core.Models;
using Osmium.Core.Network;
using Osmium.Core.Services;
using Osmium.Update;

namespace Osmium.App.Services;

internal enum StartupUpdateResult { Legacy, Checked, HandedOff }

internal static class StartupWindowsUpdate
{
    private static readonly string Root = Path.TrimEndingDirectorySeparator(AppContext.BaseDirectory);
    private static readonly string Updater = Path.Combine(Root, "updater", "Osmium.Updater.exe");
    private static string ArchitectureName => RuntimeInformation.ProcessArchitecture == Architecture.Arm64 ? "arm64" : "x64";

    public static bool HasSignedUpdater => File.Exists(Updater) && ReleaseIndex.IsConfigured &&
        (WindowsUpdateLocation.IsProtectedInstall(Root) || !WindowsUpdateLocation.OwnsSystemService(Root));

    public static StartupUpdateResult Check(bool launchAtStartup)
    {
        if (!File.Exists(Updater)) return StartupUpdateResult.Legacy;
        ReleaseIndex.RequirePlainPath(Updater);
        if (WindowsUpdateLocation.IsInstalling(Root)) return StartupUpdateResult.HandedOff;

        if (WindowsUpdateLocation.RequiresRecovery(Root))
        {
            StartUpdater("--launch", launchAtStartup);
            return StartupUpdateResult.HandedOff;
        }

        if (!HasSignedUpdater) return StartupUpdateResult.Legacy;
        Uri origin = AccountService.ResolveServiceBaseUri(ReadSignalingServer(Root));
        if (origin.Scheme != Uri.UriSchemeHttps) return StartupUpdateResult.Legacy;
        string state = ReleaseIndex.StateDirectory(Root);
        string gate = UpdateHandoff.LockPath(state);
        ReleaseIndex.RequirePlainPath(gate);
        if (File.Exists(gate))
        {
            try { using var lease = File.Open(gate, FileMode.Open, FileAccess.Read, FileShare.None); }
            catch (IOException) { return StartupUpdateResult.HandedOff; }
        }

        string arch = ArchitectureName;
        using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(5));
        UpdateEnvelope? envelope;
        try { envelope = CheckSignedReleaseAsync(origin, arch, deadline.Token).GetAwaiter().GetResult(); }
        catch (NotSupportedException) { return StartupUpdateResult.Legacy; }
        catch (Exception error) when (error is HttpRequestException or IOException or OperationCanceledException or CryptographicException or JsonException or FormatException or InvalidDataException)
        {
            envelope = ReadPending(state, arch, origin);
            if (envelope == null) return StartupUpdateResult.Checked;
        }
        if (envelope == null)
        {
            if (File.Exists(UpdateHandoff.PendingPath(state))) File.Delete(UpdateHandoff.PendingPath(state));
            return StartupUpdateResult.Checked;
        }

        if (!IsNewerRelease(envelope, arch)) return StartupUpdateResult.Checked;
        UpdateHandoff.SaveAsync(state, new PendingUpdate(origin.GetLeftPart(UriPartial.Authority), envelope),
            CancellationToken.None).GetAwaiter().GetResult();
        StartUpdater("--update", launchAtStartup);
        return StartupUpdateResult.HandedOff;
    }

    public static async Task<RemoteUpdateStatus> TryStartRemoteUpdateAsync(Uri origin,
        Func<RemoteUpdateStatus?> getBlockedStatus, bool launchAtStartup, CancellationToken token)
    {
        if (!HasSignedUpdater || origin.Scheme != Uri.UriSchemeHttps) return RemoteUpdateStatus.Unavailable;
        ReleaseIndex.RequirePlainPath(Updater);
        if (WindowsUpdateLocation.IsInstalling(Root)) return RemoteUpdateStatus.Busy;

        string arch = ArchitectureName;
        var envelope = await CheckSignedReleaseAsync(origin, arch, token);
        if (getBlockedStatus() is { } blocked) return blocked;
        if (envelope == null || !IsNewerRelease(envelope, arch)) return RemoteUpdateStatus.Current;

        string state = ReleaseIndex.StateDirectory(Root);
        string gate = UpdateHandoff.LockPath(state);
        ReleaseIndex.RequirePlainPath(gate);
        Directory.CreateDirectory(state);
        FileStream lease;
        try { lease = File.Open(gate, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
        catch (IOException) { return RemoteUpdateStatus.Busy; }
        using (lease)
        {
            string authority = origin.GetLeftPart(UriPartial.Authority);
            var previous = ReadPending(state, arch, origin);
            if (getBlockedStatus() is { } beforeSave) return beforeSave;
            await UpdateHandoff.SaveAsync(state, new PendingUpdate(authority, envelope), token);
            bool started = false;
            try
            {
                token.ThrowIfCancellationRequested();
                if (getBlockedStatus() is { } beforeStart) return beforeStart;
                if (WindowsUpdateLocation.IsInstalling(Root)) return RemoteUpdateStatus.Busy;
                StartUpdater("--update", launchAtStartup);
                started = true;
                return RemoteUpdateStatus.Started;
            }
            finally
            {
                if (!started)
                {
                    if (previous == null) File.Delete(UpdateHandoff.PendingPath(state));
                    else await UpdateHandoff.SaveAsync(state, new PendingUpdate(authority, previous), CancellationToken.None);
                }
            }
        }
    }

    private static async Task<UpdateEnvelope?> CheckSignedReleaseAsync(Uri origin, string arch, CancellationToken token)
    {
        using var client = new HttpClient(new HttpClientHandler
        {
            AllowAutoRedirect = false,
            Proxy = LocalProxyPolicy.Instance
        });
        return await new UpdateDownloadClient(client).CheckAsync(origin, arch, AppVersionInfo.Current, token)
            .ConfigureAwait(false);
    }

    private static bool IsNewerRelease(UpdateEnvelope envelope, string arch)
    {
        var release = ReleaseIndex.Verify(envelope, arch);
        return AppVersionInfo.ParseFourPart(AppVersionInfo.Current) is { } installed &&
            Version.Parse(release.Version) > installed;
    }

    private static UpdateEnvelope? ReadPending(string state, string arch, Uri origin)
    {
        try
        {
            var pending = UpdateHandoff.ReadAsync(state, CancellationToken.None).GetAwaiter().GetResult();
            if (pending?.Envelope == null || !string.Equals(pending.Origin, origin.GetLeftPart(UriPartial.Authority),
                StringComparison.OrdinalIgnoreCase)) return null;
            _ = ReleaseIndex.Verify(pending.Envelope, arch);
            return pending.Envelope;
        }
        catch (Exception error) when (error is IOException or CryptographicException or JsonException or FormatException or InvalidDataException) { return null; }
    }

    private static string ReadSignalingServer(string root)
    {
        string data = File.Exists(Path.Combine(root, "portable.dat")) ? Path.Combine(root, "OsmiumData") :
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Osmium");
        string file = Path.Combine(data, "settings.json");
        try
        {
            if (File.Exists(file) && new FileInfo(file).Length <= 4 * 1024 * 1024)
            {
                using var input = File.OpenRead(file);
                using var settings = JsonDocument.Parse(input);
                if (settings.RootElement.TryGetProperty("signalingServerOverride", out var value) &&
                    value.ValueKind == JsonValueKind.String && value.GetString() is { Length: > 0 } url)
                    return url;
            }
        }
        catch (Exception error) when (error is IOException or JsonException or InvalidOperationException) { }
        return OsmiumSettings.FixedSignalingServerUrl;
    }

    private static void StartUpdater(string action, bool atStartup)
    {
        var info = new ProcessStartInfo(Updater) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(Updater)! };
        using var current = Process.GetCurrentProcess();
        info.ArgumentList.Add(action);
        info.ArgumentList.Add(current.Id.ToString(CultureInfo.InvariantCulture));
        info.ArgumentList.Add(current.StartTime.ToUniversalTime().Ticks.ToString(CultureInfo.InvariantCulture));
        if (atStartup) info.ArgumentList.Add("--startup");
        using var child = Process.Start(info) ?? throw new IOException();
    }
}
