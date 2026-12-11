export module Osmium.Core.RemotePowerService;

import std;
import Osmium.Core.AccountService;
import Osmium.Core.LoggingService;
import Osmium.Core.OsmiumSettings;

export namespace Osmium::Core
{
    struct RemotePowerCommand final
    {
        std::wstring commandId;
        std::wstring action;
        std::wstring requesterUserId;
        std::wstring requesterDeviceId;
        std::wstring requesterDeviceName;
        int delaySeconds{ 3 };
    };

    struct RemotePowerWolRelay final
    {
        std::wstring commandId;
        std::wstring requesterUserId;
        std::wstring requesterDeviceId;
        std::wstring targetDeviceId;
        std::wstring targetDeviceName;
        std::vector<std::wstring> macs;
        std::vector<std::wstring> broadcasts;
    };

    class RemotePowerService final
    {
    public:
        using StopHostCallback = std::function<void()>;
        RemotePowerService(OsmiumSettings settings, AccountService& account, LoggingService& logging,
            StopHostCallback stopHost = {});
        void UpdateSettings(OsmiumSettings settings);
        bool HandlePowerCommand(RemotePowerCommand const& command);
        bool HandleWolRelay(RemotePowerWolRelay const& relay);

    private:
        bool TryMarkCommandProcessed(std::wstring_view commandId);
        void ExecuteLocalPowerAction(std::wstring action, int delaySeconds);

        mutable std::mutex mutex_;
        OsmiumSettings settings_;
        AccountService& account_;
        LoggingService& logging_;
        StopHostCallback stopHost_;
        std::map<std::wstring, std::int64_t, std::less<>> processedCommands_;
        std::vector<std::jthread> workers_;
    };
}
