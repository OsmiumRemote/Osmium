using System.Text.Json;
using System.Text.RegularExpressions;
using Osmium.Core.Models;

namespace Osmium.Core.Services;

public sealed partial class AccountService
{
    public bool CanUseFeedbackAccount => IsLoggedIn && !IsLocked && !string.IsNullOrWhiteSpace(CurrentUserId) &&
        GetServiceBaseUri() == new Uri(OsmiumSettings.FixedSignalingServerUrl);

    internal FeedbackSessionLog? BeginFeedbackLog(bool host) =>
        CanUseFeedbackAccount ? new FeedbackSessionLog(_log, CurrentUserId, host) : null;

    public async Task<IReadOnlyList<FeedbackRecord>> ReadFeedbackLogsAsync()
    {
        if (!CanUseFeedbackAccount) return [];
        long generation = LoginGeneration;
        string owner = FeedbackSessionLog.Owner(CurrentUserId);
        await _log.FlushSessionMetricsAsync();
        var items = await Task.Run(() => FeedbackRecord.Read(_log.LogDirectory, owner));
        return generation == LoginGeneration && CanUseFeedbackAccount ? items : [];
    }

    public static Uri FeedbackAddress(bool mine) => new(mine
        ? "https://feedback.osmium.org.cn/mine" : "https://feedback.osmium.org.cn/new");

    public async Task<Uri?> GetFeedbackAddressAsync(bool mine, IReadOnlyList<FeedbackRecord> records, long generation)
    {
        if (generation != LoginGeneration || records.Count > 6) return null;
        Uri page = FeedbackAddress(mine);
        if (!CanUseFeedbackAccount) return records.Count == 0 ? page : null;
        string owner = FeedbackSessionLog.Owner(CurrentUserId);
        if (records.Any(item => item.Owner != owner)) return null;
        var result = await SendAuthenticatedJsonAsync<JsonElement>(HttpMethod.Post, "/api/account/feedback-ticket",
            new { platform = "windows", logs = records.Select(item => item.Payload()).ToArray() });
        if (!result.Ok || generation != LoginGeneration || !CanUseFeedbackAccount ||
            result.Data is not { ValueKind: JsonValueKind.Object } data ||
            !data.TryGetProperty("ticket", out var value) || value.ValueKind != JsonValueKind.String ||
            value.GetString() is not { } ticket || !Regex.IsMatch(ticket, @"\Afb_[a-zA-Z0-9_-]{43}\z")) return null;
        return new UriBuilder(page) { Fragment = "ticket=" + ticket }.Uri;
    }
}
