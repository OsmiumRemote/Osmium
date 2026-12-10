module Osmium.Core.OsmiumSettings;

import std;

namespace Osmium::Core
{
    std::wstring RecentSessionRecord::DisplayName() const
    {
        if (Remark && Remark->find_first_not_of(L" \t\r\n") != std::wstring::npos) return *Remark;
        return Alias.find_first_not_of(L" \t\r\n") == std::wstring::npos ? FormattedId() : Alias;
    }

    void OsmiumSettings::RelayOnly(bool value) noexcept
    {
        if (value) ConnectionMode = RemoteConnectionMode::RelayOnly;
        else if (ConnectionMode == RemoteConnectionMode::RelayOnly) ConnectionMode = RemoteConnectionMode::Auto;
    }

    std::wstring OsmiumSettings::SignalingServerUrl() const
    {
        const auto first = SignalingServerOverride.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos) return std::wstring(FixedSignalingServerUrl);
        const auto last = SignalingServerOverride.find_last_not_of(L" \t\r\n");
        return SignalingServerOverride.substr(first, last - first + 1);
    }

    int OsmiumSettings::ResolveStreamFps(int preference, int localHz, int hostHz) noexcept
    {
        int fps = preference;
        if (preference == FollowHostFps) fps = hostHz;
        else if (preference == LocalDisplayFps) fps = hostHz > 0 ? std::min(localHz > 0 ? localHz : 60, hostHz) : localHz;
        return std::clamp(fps > 0 ? fps : 60, MinStreamFps, MaxStreamFps);
    }

    int OsmiumSettings::GetDefaultBitrateKbps(int width, int height, int fps, bool yuv444) noexcept
    {
        const int effectiveWidth = width > 0 ? width : 1920;
        const int effectiveHeight = height > 0 ? height : 1080;
        const double fpsFactor = (fps <= 60 ? fps : std::sqrt(static_cast<double>(fps) / 60.0) * 60.0) / 30.0;
        const std::int64_t pixels = static_cast<std::int64_t>(std::max(1, effectiveWidth)) * std::max(1, effectiveHeight);
        constexpr std::array<std::pair<std::int64_t, double>, 8> table{{
            {640LL * 360, 1.0}, {854LL * 480, 2.0}, {1280LL * 720, 5.0}, {1920LL * 1080, 10.0},
            {2560LL * 1440, 20.0}, {3840LL * 2160, 40.0}, {5120LL * 2880, 65.0}, {7680LL * 4320, 120.0}
        }};
        double resolutionFactor = table.back().second;
        for (std::size_t i = 0; i < table.size(); ++i)
        {
            if (pixels == table[i].first) { resolutionFactor = table[i].second; break; }
            if (pixels < table[i].first)
            {
                if (i == 0) resolutionFactor = table.front().second;
                else
                {
                    const double t = static_cast<double>(pixels - table[i - 1].first) /
                        static_cast<double>(table[i].first - table[i - 1].first);
                    resolutionFactor = table[i - 1].second + t * (table[i].second - table[i - 1].second);
                }
                break;
            }
        }
        if (yuv444) resolutionFactor *= 2.0;
        return std::clamp(static_cast<int>(std::nearbyint(resolutionFactor * fpsFactor)) * 1000, 1000, 500000);
    }

    int OsmiumSettings::EffectiveRelayMaxBitrateKbps() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvRelayMaxBitrateKbps, 2000, 60000) : 16000;
    }

    void OsmiumSettings::ResetAdvancedSettingsToDefaults() noexcept
    {
        AdvStunProbeTimeoutMs = 3500; AdvP2pPunchTimeoutMs = 1800; AdvP2pMaxAttempts = 2;
        AdvKcpMode = 0; AdvKcpIntervalMs = 10; AdvKcpMinRtoMs = 20; AdvKcpWndSize = 128;
        AdvRelayAutoUpgradeP2p = true; AdvRelayUpgradeInitialDelaySec = 1; AdvRelayUpgradeIntervalSec = 15;
        AdvRelayMaxVideoQueueKb = 512; AdvRelaySendWindowMaxKb = 1024; AdvRelayConnectTimeoutMs = 12000;
        AdvRelaySilenceTimeoutMs = 4000; AdvRelayMaxBitrateKbps = 16000; AdvSwapChainBufferCount = 2;
        AdvPresentSyncMode = 0; AdvSwDecodeThreads = 4; AdvHostGpuZeroCopyEncode = true;
        AdvHostFecMode = 0; AdvHostCaptureMode = 0;
    }

    int OsmiumSettings::EffectiveStunProbeTimeoutMs() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvStunProbeTimeoutMs, 1000, 10000) : 3500;
    }

    int OsmiumSettings::EffectiveP2pPunchTimeoutMs() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvP2pPunchTimeoutMs, 600, 6000) : 1800;
    }

    int OsmiumSettings::EffectiveP2pMaxAttempts() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvP2pMaxAttempts, 1, 5) : 2;
    }

    bool OsmiumSettings::EffectiveKcpAllowed() const noexcept
    {
        return !AdvancedSettingsUnlocked || AdvKcpMode != 1;
    }

    bool OsmiumSettings::EffectiveRelayAutoUpgrade(bool relayOnly) const noexcept
    {
        return !relayOnly && (!AdvancedSettingsUnlocked || AdvRelayAutoUpgradeP2p);
    }

    int OsmiumSettings::EffectiveRelayUpgradeInitialDelayMs() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvRelayUpgradeInitialDelaySec, 1, 120) * 1000 : 1000;
    }

    int OsmiumSettings::EffectiveRelayUpgradeIntervalMs() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvRelayUpgradeIntervalSec, 10, 180) * 1000 : 15000;
    }

    int OsmiumSettings::EffectiveRelayConnectTimeoutMs() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvRelayConnectTimeoutMs, 4000, 30000) : 12000;
    }

    int OsmiumSettings::EffectiveRelaySilenceTimeoutMs() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvRelaySilenceTimeoutMs, 2000, 15000) : 4000;
    }

    int OsmiumSettings::EffectiveRelayMaxVideoQueueKb() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvRelayMaxVideoQueueKb, 128, 2048) : 512;
    }

    int OsmiumSettings::EffectiveRelaySendWindowMaxKb() const noexcept
    {
        return AdvancedSettingsUnlocked ? std::clamp(AdvRelaySendWindowMaxKb, 256, 4096) : 1024;
    }
}
