using System.Diagnostics;
using System.IO;
using System.Security.Principal;
using System.Text.Json;
using Osmium.Update;

namespace Osmium.Updater;

internal static class UpdateTransaction
{
    private sealed record Operation(string Path, bool Present);
    private sealed record Journal(Operation[] Operations);
    private const string TransactionDirectory = ".osmium-update";
    private static string RecoveryPath(string root) => Path.Combine(root, TransactionDirectory, "journal.json");

    public static bool HasJournal(string root)
    {
        try { _ = File.GetAttributes(RecoveryPath(root)); return true; }
        catch (FileNotFoundException) { return false; }
        catch (DirectoryNotFoundException) { return false; }
    }

    public static bool IsProtectedInstall(string root) => WindowsUpdateLocation.IsProtectedInstall(root);

    public static bool IsElevated => new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator);

    public static async Task InstallAsync(string root, string workspace, UpdateEnvelope envelope, string arch,
        IProgress<UpdateProgress> progress, CancellationToken token)
    {
        var release = ReleaseIndex.Verify(envelope, arch);
        string executable = ReleaseIndex.FilePath(root, "Osmium.exe");
        var installed = Version.Parse(FileVersionInfo.GetVersionInfo(executable).FileVersion ?? "0.0.0.0");
        if (installed >= Version.Parse(release.Version) || (IsProtectedInstall(root) && !IsElevated)) throw new InvalidDataException();
        string manifest = Path.Combine(workspace, "index.json");
        ReleaseIndex.RequirePlainPath(manifest);
        if (new FileInfo(manifest).Length != release.Index.Size) throw new InvalidDataException();
        UpdateIndex index = ReleaseIndex.DecodeIndex(await File.ReadAllBytesAsync(manifest, token), release);
        string incoming = Path.Combine(workspace, "files");
        string transaction = Path.Combine(root, TransactionDirectory);
        ReleaseIndex.RequirePlainPath(transaction);
        if (HasJournal(root)) Recover(root);
        // A crash after commit can leave numbered backups belonging to the previous journal.
        if (Directory.Exists(transaction)) Directory.Delete(transaction, recursive: true);
        string staging = Path.Combine(transaction, "staging");
        string backups = Path.Combine(transaction, "backup");
        Directory.CreateDirectory(staging);
        Directory.CreateDirectory(backups);
        var desired = index.Files.ToDictionary(file => file.Path, StringComparer.OrdinalIgnoreCase);
        try
        {
            var changes = await UpdateDownloadClient.FindInvalidAsync(root, index.Files, progress, token);
            var obsolete = ReadInstalledInventory(root).Where(path => !desired.ContainsKey(path) &&
                File.Exists(ReleaseIndex.FilePath(root, path)));
            var operations = changes.Select(file => new Operation(file.Path, File.Exists(ReleaseIndex.FilePath(root, file.Path))))
                .Concat(obsolete.Select(path => new Operation(path, true))).ToArray();
            if (operations.Length == 0) return;
            await Parallel.ForEachAsync(changes, new ParallelOptions { CancellationToken = token, MaxDegreeOfParallelism = 4 },
                async (file, currentToken) =>
                {
                    string target = ReleaseIndex.FilePath(staging, file.Path);
                    Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                    await UpdateDownloadClient.CopyVerifiedAsync(ReleaseIndex.FilePath(incoming, file.Path), target, file, currentToken, durable: true);
                });

            var candidate = ReleaseIndex.FilePath(incoming, "Osmium.exe");
            if (FileVersionInfo.GetVersionInfo(candidate).FileVersion != release.Version) throw new InvalidDataException();
            token.ThrowIfCancellationRequested();
            await ReleaseIndex.WriteAtomicAsync(RecoveryPath(root), JsonSerializer.SerializeToUtf8Bytes(new Journal(operations)), token);

            progress.Report(new(UpdateStage.Installing, 0, operations.Length));
            for (int i = 0; i < operations.Length; i++)
            {
                token.ThrowIfCancellationRequested();
                var operation = operations[i];
                string target = ReleaseIndex.FilePath(root, operation.Path);
                string backup = Backup(backups, i);
                if (!desired.TryGetValue(operation.Path, out var file)) File.Move(target, backup);
                else
                {
                    string source = ReleaseIndex.FilePath(staging, file.Path);
                    Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                    if (operation.Present) File.Replace(source, target, backup, ignoreMetadataErrors: false);
                    else File.Move(source, target);
                }
                progress.Report(new(UpdateStage.Installing, i + 1, operations.Length));
            }

            var invalid = await UpdateDownloadClient.FindInvalidAsync(root, index.Files, progress, token);
            if (invalid.Length > 0)
            {
                var recorded = operations.Select(item => item.Path).ToHashSet(StringComparer.OrdinalIgnoreCase);
                var additions = invalid.Where(file => !recorded.Contains(file.Path))
                    .Select(file => new Operation(file.Path, File.Exists(ReleaseIndex.FilePath(root, file.Path)))).ToArray();
                int originalCount = operations.Length;
                if (additions.Length > 0)
                {
                    operations = operations.Concat(additions).ToArray();
                    await ReleaseIndex.WriteAtomicAsync(RecoveryPath(root), JsonSerializer.SerializeToUtf8Bytes(new Journal(operations)), token);
                }
                progress.Report(new(UpdateStage.Repairing, 0, invalid.Length));
                for (int i = 0; i < additions.Length; i++)
                {
                    var addition = additions[i];
                    if (addition.Present)
                        File.Move(ReleaseIndex.FilePath(root, addition.Path), Backup(backups, originalCount + i));
                }
                for (int i = 0; i < invalid.Length; i++)
                {
                    var file = invalid[i];
                    string target = ReleaseIndex.FilePath(root, file.Path);
                    Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                    await UpdateDownloadClient.CopyVerifiedAsync(ReleaseIndex.FilePath(incoming, file.Path), target, file, token, durable: true);
                    progress.Report(new(UpdateStage.Repairing, i + 1, invalid.Length));
                }
                if ((await UpdateDownloadClient.FindInvalidAsync(root, index.Files, progress, token)).Length > 0)
                    throw new InvalidDataException();
            }
            token.ThrowIfCancellationRequested();
            File.Delete(RecoveryPath(root));
        }
        catch
        {
            if (HasJournal(root)) Recover(root);
            throw;
        }
        finally
        {
            if (!HasJournal(root)) RemoveTransactionDirectory(transaction);
        }
    }

    public static void Recover(string root)
    {
        string path = RecoveryPath(root);
        ReleaseIndex.RequirePlainPath(path);
        if (!HasJournal(root)) return;
        if (new FileInfo(path).Length > ReleaseIndex.IndexLimit) throw new InvalidDataException();
        var state = JsonSerializer.Deserialize<Journal>(File.ReadAllBytes(path));
        if (state?.Operations is not { Length: > 0 and <= 5000 }) throw new InvalidDataException();
        string directory = Path.Combine(root, TransactionDirectory);
        string backups = Path.Combine(directory, "backup");
        var validated = state.Operations.Select(item => ReleaseIndex.FilePath(root, item.Path)).ToArray();
        for (int i = state.Operations.Length - 1; i >= 0; i--)
        {
            string backup = Backup(backups, i);
            if (File.Exists(backup)) File.Move(backup, validated[i], overwrite: true);
            else if (!state.Operations[i].Present) File.Delete(validated[i]);
        }
        File.Delete(path);
        RemoveTransactionDirectory(directory);
    }

    private static string[] ReadInstalledInventory(string root)
    {
        string path = ReleaseIndex.FilePath(root, ReleaseIndex.InventoryName);
        if (!File.Exists(path)) return [];
        if (new FileInfo(path).Length > 512 * 1024) throw new InvalidDataException();
        var files = JsonSerializer.Deserialize<string[]>(File.ReadAllBytes(path));
        if (files is not { Length: <= 2500 } || files.Any(file => !ReleaseIndex.IsManagedPath(file)))
            throw new InvalidDataException();
        return files.Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
    }

    private static string Backup(string directory, int index)
    {
        string path = Path.Combine(directory, index.ToString(System.Globalization.CultureInfo.InvariantCulture));
        ReleaseIndex.RequirePlainPath(path);
        return path;
    }

    private static void RemoveTransactionDirectory(string directory)
    {
        try
        {
            ReleaseIndex.RequirePlainPath(directory);
            if (Directory.Exists(directory)) Directory.Delete(directory, recursive: true);
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }
}
