namespace Osmium.Core.Services;

// The OLE stream, rather than the current clipboard, owns this download.
internal sealed class ClipboardPasteDownload(byte[] manifest)
{
    private readonly object _gate = new();
    private string? _directory;
    private bool? _completed;

    internal byte[] Manifest => manifest;
    internal bool HasStarted { get { lock (_gate) return _directory != null; } }
    internal bool Failed { get { lock (_gate) return _completed == false; } }

    internal void Attach(string directory)
    {
        lock (_gate)
        {
            _directory = directory;
            Monitor.PulseAll(_gate);
        }
    }

    internal void NotifyData()
    {
        lock (_gate) Monitor.PulseAll(_gate);
    }

    internal void Finish(bool success)
    {
        lock (_gate)
        {
            _completed = success;
            Monitor.PulseAll(_gate);
        }
    }

    // Disk reads are from the private batch directory, never from the live clipboard.
    internal int Read(ClipboardFileEntry entry, long position, byte[] buffer, int count)
    {
        long until = Environment.TickCount64 + 30000;
        lock (_gate)
        {
            while (true)
            {
                if (_completed == false) throw new IOException("Remote clipboard file transfer failed.");
                if (position >= entry.Size || count == 0) return 0;
                if (_directory != null)
                {
                    string path = Path.Combine(_directory, entry.Path.Replace('/', Path.DirectorySeparatorChar));
                    if (File.Exists(path))
                    {
                        using var file = new FileStream(path, FileMode.Open, FileAccess.Read,
                            FileShare.ReadWrite | FileShare.Delete);
                        if (file.Length > position)
                        {
                            file.Position = position;
                            int bytes = file.Read(buffer, 0, (int)Math.Min(count, entry.Size - position));
                            if (bytes != 0) return bytes;
                        }
                    }
                }
                long remaining = until - Environment.TickCount64;
                if (_completed == true || remaining <= 0)
                    throw new IOException("Remote clipboard file did not provide the requested bytes.");
                Monitor.Wait(_gate, (int)remaining);
            }
        }
    }
}
