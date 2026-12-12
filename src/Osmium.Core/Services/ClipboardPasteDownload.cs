namespace Osmium.Core.Services;

// A paste reads bounded, independently replayable ranges and owns no staging files.
internal sealed class ClipboardPasteDownload(Func<int, long, int, ReadOnlyMemory<byte>> readRange,
    Action<bool> finish, Func<int, long, int, bool> reportRead)
{
    internal const int RangeSize = 256 * 1024;

    internal ReadOnlyMemory<byte> ReadRange(int index, long offset, int count) => readRange(index, offset, count);
    internal void Finish(bool success) => finish(success);
    internal bool ReportRead(int entry, long offset, int count) => reportRead(entry, offset, count);
}
