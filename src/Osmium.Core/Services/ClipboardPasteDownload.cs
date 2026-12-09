namespace Osmium.Core.Services;

// A paste reads bounded, independently replayable ranges and owns no staging files.
internal sealed class ClipboardPasteDownload(Func<int, long, int, byte[]> readRange, Action<bool> finish,
    Action<int, long, int>? reportRead = null)
{
    internal const int RangeSize = 256 * 1024;

    private int _finished;

    internal byte[] ReadRange(int index, long offset, int count)
    {
        if (Volatile.Read(ref _finished) != 0) throw new IOException("The clipboard file transfer has ended.");
        return readRange(index, offset, count);
    }

    internal void Finish(bool success)
    {
        if (Interlocked.Exchange(ref _finished, 1) == 0) finish(success);
    }

    internal void ReportRead(int entry, long offset, int count) => reportRead?.Invoke(entry, offset, count);
}
