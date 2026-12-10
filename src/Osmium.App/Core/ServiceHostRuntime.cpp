module;

#include <wil/resource.h>

module Osmium.Core.ServiceHostRuntime;

import std;
import winrt.Windows.Data.Json;
import Osmium.Core.AccountService;
import Osmium.Core.DeviceWallpaperStore;
import Osmium.Core.Engine;
import Osmium.Core.LoggingService;
import Osmium.Core.RemotePowerService;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.ServiceAutoStart;
import Osmium.Core.SettingsService;
import Osmium.Core.SignalingClient;
import Osmium.Core.WindowsPowerManagement;

namespace Osmium::Core
{
    namespace
    {
        struct NativeHandleGuard
        {
            void* value{};
            ~NativeHandleGuard() { CloseNativeHandle(value); }
        };

        std::wstring ReadString(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* key)
        {
            if (!object.HasKey(key) || object.GetNamedValue(key).ValueType() != winrt::Windows::Data::Json::JsonValueType::String) return {};
            return std::wstring(object.GetNamedString(key));
        }

        std::vector<std::wstring> ReadStringArray(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* key)
        {
            std::vector<std::wstring> result;
            if (!object.HasKey(key) || object.GetNamedValue(key).ValueType() != winrt::Windows::Data::Json::JsonValueType::Array) return result;
            for (auto const& item : object.GetNamedArray(key))
                if (item.ValueType() == winrt::Windows::Data::Json::JsonValueType::String) result.emplace_back(item.GetString());
            return result;
        }

        void DispatchPowerMessage(winrt::Windows::Data::Json::JsonObject const& message, RemotePowerService& service)
        {
            const auto type = message.GetNamedString(L"type", L"");
            if (type == L"power_command")
            {
                RemotePowerCommand command;
                command.commandId = ReadString(message, L"commandId");
                command.action = ReadString(message, L"action");
                command.requesterUserId = ReadString(message, L"requesterUserId");
                command.requesterDeviceId = ReadString(message, L"requesterDeviceId");
                command.requesterDeviceName = ReadString(message, L"requesterDeviceName");
                if (message.HasKey(L"delaySeconds") && message.GetNamedValue(L"delaySeconds").ValueType() ==
                    winrt::Windows::Data::Json::JsonValueType::Number)
                    command.delaySeconds = static_cast<int>(message.GetNamedNumber(L"delaySeconds"));
                service.HandlePowerCommand(command);
            }
            else if (type == L"power_wol_relay")
            {
                RemotePowerWolRelay relay;
                relay.commandId = ReadString(message, L"commandId");
                relay.requesterUserId = ReadString(message, L"requesterUserId");
                relay.requesterDeviceId = ReadString(message, L"requesterDeviceId");
                relay.targetDeviceId = ReadString(message, L"targetDeviceId");
                relay.targetDeviceName = ReadString(message, L"targetDeviceName");
                relay.macs = ReadStringArray(message, L"macs");
                relay.broadcasts = ReadStringArray(message, L"broadcasts");
                service.HandleWolRelay(relay);
            }
        }
    }

    int RunServiceHost(std::filesystem::path const& dataDirectory)
    {
        NativeHandleGuard stopEvent{CreateSharedEvent(ServiceHostStopEventName, true, false)};
        NativeHandleGuard yieldEvent{CreateSharedEvent(ServiceHostYieldEventName, true, false)};
        NativeHandleGuard forceYieldEvent{CreateSharedEvent(ServiceHostForceYieldEventName, true, false)};
        NativeHandleGuard streamingEvent{CreateSharedEvent(ServiceHostStreamingEventName, true, false)};
        if (!stopEvent.value || !yieldEvent.value || !forceYieldEvent.value || !streamingEvent.value) return 1;

        try
        {
            SettingsService settings(ExecutableDirectory(), dataDirectory, true);
            LoggingService logging(dataDirectory);
            WindowsEnergySaverSession::RestorePending(settings.DataDirectory(), logging);
            WindowsSleepPrevention sleepPrevention(L"Osmium remote host", logging);
            sleepPrevention.SetEnabled(settings.ReadSettings().KeepAwake);
            AccountService account(settings);
            if (account.IsLoggedIn() && account.CurrentLtoken().empty()) account.RefreshLtoken();
            Engine engine;
            // The signaling receive thread only posts revocation; this service loop owns AccountService mutations.
            // 信令线程只发出撤销通知，由服务主循环更新账号状态，避免并发改写账户字段。
            std::atomic_bool accountRevokedPending{};
            SignalingClient signaling(logging);
            DeviceWallpaperStore wallpapers(settings.DataDirectory(), &logging);
            RemoteSessionCoordinator coordinator(engine, signaling, account, settings, logging, wallpapers);
            coordinator.UpdateSessionVirtualDisplayAccount(account.IsLoggedIn() && !account.IsLocked() ? account.UserId() : std::wstring{});
            RemotePowerService power(settings.ReadSettings(), account, logging,
                [&coordinator] { coordinator.StopHostSessions(); });
            bool signalingStopped{};
            // Stop the receive worker before the stack objects captured by its handlers are destroyed.
            // 先停止信令接收线程，再释放其消息处理器引用的服务对象。
            auto stopSignaling{ wil::scope_exit([&signaling, &signalingStopped]
            {
                if (!signalingStopped) signaling.Stop();
            }) };
            signaling.AddMessageHandler([&power, &accountRevokedPending](winrt::Windows::Data::Json::JsonObject const& message)
                {
                    if (message.GetNamedString(L"type", L"") == L"account_revoked")
                        accountRevokedPending.store(true);
                    DispatchPowerMessage(message, power);
                });
            signaling.Start(settings, account.CurrentLtoken());

            const auto applyAccountRevocation = [&]
            {
                if (!accountRevokedPending.exchange(false)) return;
                try { account.HandleRemoteRevoked(); }
                catch (std::exception const& error)
                {
                    logging.Warn(std::string("Could not persist the revoked account session: ") + error.what());
                }
                catch (...)
                {
                    logging.Warn("Could not persist the revoked account session");
                }
                signaling.UpdateAuthToken(account.CurrentLtoken());
                coordinator.UpdateSessionVirtualDisplayAccount(
                    account.IsLoggedIn() && !account.IsLocked() ? account.UserId() : std::wstring{});
            };

            bool wasStreaming = false;
            while (!IsNativeEventSignaled(stopEvent.value) && !IsNativeEventSignaled(forceYieldEvent.value))
            {
                applyAccountRevocation();
                coordinator.UpdateSessionVirtualDisplayAccount(account.IsLoggedIn() && !account.IsLocked() ? account.UserId() : std::wstring{});
                const bool streaming = coordinator.IsHostStreaming() || !coordinator.ActiveExtendedDisplays().empty();
                if (streaming != wasStreaming)
                {
                    SetNativeEventState(streamingEvent.value, streaming);
                    wasStreaming = streaming;
                }
                if (IsNativeEventSignaled(yieldEvent.value) && !streaming) break;
                if (!IsServiceAutoStartEnabled() && !streaming) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            }
            coordinator.StopHostSessions();
            SetNativeEventState(streamingEvent.value, false);
            signaling.Stop();
            signalingStopped = true;
            applyAccountRevocation();
            return 0;
        }
        catch (winrt::hresult_error const& error)
        {
            return error.code();
        }
        catch (...) { return 1; }
    }
}
