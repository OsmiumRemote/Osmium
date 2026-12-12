using System.Collections.Concurrent;
using System.Net.WebSockets;

namespace Osmium.Core.Network;

public sealed partial class SignalingClient
{
    private sealed record SessionEndNotice(
        string SessionId, string TargetDeviceId, string Reason, string? Role, bool Failed,
        string Server, string Device, long Deadline);

    private readonly ConcurrentDictionary<string, SessionEndNotice> _pendingSessionEnds = new(StringComparer.Ordinal);
    private readonly ConcurrentDictionary<string, (string Server, string Device)> _liveSessions = new(StringComparer.Ordinal);
    private volatile bool _supportsSessionEndAck;

    internal void ForgetLiveSession(string sessionId) => _liveSessions.TryRemove(sessionId, out _);

    private string[] GetLiveSessionIds()
    {
        var scope = (_serverUrl, _deviceId);
        foreach (var entry in _liveSessions)
        {
            if (entry.Value != scope) _liveSessions.TryRemove(entry);
        }
        return _liveSessions.Where(entry => entry.Value == scope).Select(entry => entry.Key).Take(64).ToArray();
    }

    private async Task SendSessionEndNoticeAsync(ClientWebSocket? ws, SessionEndNotice notice)
    {
        if (!_isTransportRegistered || ws != _ws || notice.Server != _serverUrl || notice.Device != _deviceId)
            return;

        bool requireAck = _supportsSessionEndAck;
        bool sent = await SendJsonAsync(ws, new
        {
            type = "session_end",
            sessionId = notice.SessionId,
            targetDeviceId = notice.TargetDeviceId,
            reason = notice.Reason,
            role = notice.Role,
            failed = notice.Failed,
            ack = requireAck
        });
        if (sent && !requireAck)
            _pendingSessionEnds.TryRemove(new KeyValuePair<string, SessionEndNotice>(notice.SessionId, notice));
    }

    private async Task FlushSessionEndsAsync(ClientWebSocket? ws)
    {
        long now = Environment.TickCount64;
        foreach (var entry in _pendingSessionEnds)
        {
            if (entry.Value.Deadline <= now || entry.Value.Server != _serverUrl || entry.Value.Device != _deviceId)
            {
                _pendingSessionEnds.TryRemove(entry);
                continue;
            }
            await SendSessionEndNoticeAsync(ws, entry.Value);
        }
    }

    private async Task RestoreSessionStateAsync(ClientWebSocket? ws)
    {
        await FlushSessionEndsAsync(ws);
        if (!_isTransportRegistered || ws != _ws) return;
        string[] sessionIds = GetLiveSessionIds();
        if (sessionIds.Length != 0)
            await SendJsonAsync(ws, new { type = "ping", sessionIds });
    }
}
