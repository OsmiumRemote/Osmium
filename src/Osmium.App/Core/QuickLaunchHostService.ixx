export module Osmium.Core.QuickLaunchHostService;

import std;
import winrt.Windows.Data.Json;
import Osmium.Core.SignalingClient;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.LoggingService;

export namespace Osmium::Core
{
    class QuickLaunchHostService final
    {
    public:
        QuickLaunchHostService(SignalingClient& signaling, RemoteSessionCoordinator& coordinator, LoggingService& logging);
        ~QuickLaunchHostService();
        QuickLaunchHostService(QuickLaunchHostService const&) = delete;
        QuickLaunchHostService& operator=(QuickLaunchHostService const&) = delete;

        void UpdatePolicy(std::wstring userId, std::wstring localDeviceId, bool allowQuickLaunch, bool allowRemote);
        void HandleMessage(winrt::Windows::Data::Json::JsonObject const& message);
        bool HasActiveSessionGuard() const;
        void Stop() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
