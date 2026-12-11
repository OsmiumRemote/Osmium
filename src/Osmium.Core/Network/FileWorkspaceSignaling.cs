using System.Text.Json;

namespace Osmium.Core.Network;

// The existing signaling service forwards the peer profile and challenge nonce.
// The purpose is verified before the controller sends its proof or starts UDP.
internal static class FileWorkspaceSignaling
{
    private const string Purpose = "file-workspace-v1";
    internal const string ChallengePrefix = Purpose + ":";
    internal static object RequestedProfile { get; } = new { purpose = Purpose };

    internal static bool IsRequested(JsonElement message) =>
        message.TryGetProperty("requestedProfile", out var profile) && profile.ValueKind == JsonValueKind.Object &&
        profile.TryGetProperty("purpose", out var purpose) && purpose.ValueKind == JsonValueKind.String &&
        purpose.GetString() == Purpose;

    internal static string AccessCode(string accountSecret) => ChallengePrefix + accountSecret;
}
