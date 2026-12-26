using System.Globalization;

namespace Osmium.Core.Services;

public sealed class FeedbackRecord
{
    private static readonly int[] Limits = [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1000, 60000, 1000, 1000000, 1, 1, 1, 1, 1, 1, 1];
    private readonly List<int[]> _events = [];
    private readonly long _started;
    internal string Owner { get; }
    public bool IsHost { get; }
    public bool IsLegacy { get; }
    public DateTime Start => DateTimeOffset.FromUnixTimeSeconds(_started).LocalDateTime;
    public int Seconds { get; private set; }

    private FeedbackRecord(string owner, long at, bool isHost, bool legacy)
    {
        Owner = owner;
        _started = at;
        IsHost = isHost;
        IsLegacy = legacy;
    }

    internal object Payload() => new
    {
        at = _started / 60 * 60,
        role = IsHost ? "host" : "controller",
        duration = Seconds,
        events = _events
    };

    private void Add(int offset, int code, int value = 1)
    {
        if (offset is < 0 or > 604800 || code < 1 || code >= Limits.Length || value < 0 || value > Limits[code]) return;
        if (_events.Count == 48) _events.RemoveAt(4);
        _events.Add([offset, code, value]);
        Seconds = Math.Max(Seconds, offset);
    }

    internal static IReadOnlyList<FeedbackRecord> Read(string directory, string owner)
    {
        var result = new List<FeedbackRecord>();
        if (!Directory.Exists(directory)) return result;
        foreach (var file in new DirectoryInfo(directory).EnumerateFiles("Osmium-*.log")
                     .OrderByDescending(f => f.LastWriteTimeUtc).Take(10))
        {
            try
            {
                if (file.Attributes.HasFlag(FileAttributes.ReparsePoint) ||
                    !long.TryParse(Path.GetFileNameWithoutExtension(file.Name).AsSpan(7), out long epoch) ||
                    epoch < 1577836800 || epoch > DateTimeOffset.UtcNow.ToUnixTimeSeconds() + 86400) continue;
                result.AddRange(ReadFile(file.FullName, owner, epoch));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            if (result.Count >= 60) break;
        }
        return result.OrderByDescending(item => item._started).Take(60).ToList();
    }

    private static IEnumerable<FeedbackRecord> ReadFile(string path, string owner, long epoch)
    {
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        const int limitBytes = 8 * 1024 * 1024;
        if (stream.Length > limitBytes) stream.Seek(-limitBytes, SeekOrigin.End);
        using var reader = new StreamReader(stream);
        if (stream.Position > 0) reader.ReadLine();
        var sessions = new Dictionary<string, FeedbackRecord>();
        var legacy = new List<FeedbackRecord>();
        FeedbackRecord? host = null, controller = null;
        var started = DateTimeOffset.FromUnixTimeSeconds(epoch).LocalDateTime;
        var day = started.Date;
        var lastClock = started.TimeOfDay;
        bool annotated = false;
        long latest = DateTimeOffset.UtcNow.ToUnixTimeSeconds() + 86400;
        while (reader.ReadLine() is { } line)
        {
            if (line.Length is < 22 or > 512 || !line.AsSpan(12).StartsWith(" [INFO] ", StringComparison.Ordinal)) continue;
            var message = line.AsSpan(20);
            if (message.StartsWith(FeedbackSessionLog.Marker, StringComparison.Ordinal))
            {
                annotated = true;
                string[] parts = message[FeedbackSessionLog.Marker.Length..].ToString().Split(' ');
                if (parts.Length is < 7 or > 15 || parts.Length % 2 != 1 || parts[0] != owner ||
                    !Guid.TryParseExact(parts[1], "N", out _) || !long.TryParse(parts[2], out long at) ||
                    at < 1577836800 || at > latest || parts[3] is not ("host" or "controller") ||
                    !int.TryParse(parts[4], out int offset)) continue;
                if (!sessions.TryGetValue(parts[1], out var record))
                {
                    if (sessions.Count >= 128) sessions.Remove(sessions.Keys.First());
                    sessions[parts[1]] = record = new FeedbackRecord(owner, at, parts[3] == "host", false);
                }
                for (int i = 5; i < parts.Length; i += 2)
                    if (int.TryParse(parts[i], out int code) && int.TryParse(parts[i + 1], out int value))
                        record.Add(offset, code, value);
                continue;
            }

            if (annotated || !TimeSpan.TryParseExact(line.AsSpan(0, 12), @"hh\:mm\:ss\.fff", CultureInfo.InvariantCulture, out var clock)) continue;
            if (lastClock - clock > TimeSpan.FromHours(12)) day = day.AddDays(1);
            lastClock = clock;
            long stamp = new DateTimeOffset(day.Add(clock)).ToUnixTimeSeconds();
            if (stamp < 1577836800 || stamp > latest) continue;
            bool isHost = message.StartsWith("Host session mutually confirmed by both peers: ", StringComparison.Ordinal);
            if (isHost || message.StartsWith("Client session mutually confirmed by both peers: ", StringComparison.Ordinal))
            {
                var entry = new FeedbackRecord(owner, stamp, isHost, true);
                entry.Add(0, 5);
                if (legacy.Count >= 60) legacy.RemoveAt(0);
                legacy.Add(entry);
                if (isHost) host = entry;
                else controller = entry;
            }
            else if (host != null && message.StartsWith("Host session ended (", StringComparison.Ordinal))
            {
                host.Add((int)(stamp - host._started), 6);
                host = null;
            }
            else if (controller != null && (message.StartsWith("Client stream ended (", StringComparison.Ordinal)
                || message.StartsWith("Embedded stream ended (", StringComparison.Ordinal)))
            {
                controller.Add((int)(stamp - controller._started), 6);
                controller = null;
            }
        }
        return annotated ? sessions.Values.Where(s => s._events.Count != 0) : legacy;
    }
}
