module;
#include <windows.h>
module Osmium.Core.RemotePowerService;

import std;
import Osmium.Core.AccountService;
import Osmium.Core.LoggingService;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.WakeOnLan;

namespace Osmium::Core
{
    namespace
    {
        std::wstring NormalizeAction(std::wstring_view action)
        {
            std::wstring value(action);
            std::transform(value.begin(), value.end(), value.begin(), [](wchar_t ch)
                { return static_cast<wchar_t>(std::towlower(ch)); });
            return value;
        }

        std::int64_t TickMilliseconds() noexcept
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }
    }

    RemotePowerService::RemotePowerService(OsmiumSettings settings, AccountService& account,
        LoggingService& logging, StopHostCallback stopHost)
        : settings_(std::move(settings)), account_(account), logging_(logging), stopHost_(std::move(stopHost)) { }

    void RemotePowerService::UpdateSettings(OsmiumSettings settings)
    {
        std::lock_guard lock(mutex_);
        settings_ = std::move(settings);
    }

    bool RemotePowerService::TryMarkCommandProcessed(std::wstring_view commandId)
    {
        if (commandId.empty()) return true;
        const auto now = TickMilliseconds();
        std::lock_guard lock(mutex_);
        if (processedCommands_.size() > 256)
            std::erase_if(processedCommands_, [now](auto const& entry) { return now - entry.second > 120000; });
        return processedCommands_.emplace(commandId, now).second;
    }

    bool RemotePowerService::HandlePowerCommand(RemotePowerCommand const& command)
    {
        bool allowed{};
        { std::lock_guard lock(mutex_); allowed = settings_.HostAllowRemotePower; }
        const auto action = NormalizeAction(command.action);
        if (!allowed || (action != L"shutdown" && action != L"restart"))
        {
            logging_.Warn("Rejected remote power command: policy disabled or action unsupported.");
            return false;
        }
        if (!account_.IsProfileComplete() || command.requesterUserId.empty() ||
            _wcsicmp(command.requesterUserId.c_str(), account_.UserId().c_str()) != 0)
        {
            logging_.Warn("Rejected remote power command: requester account is not the signed-in account.");
            return false;
        }
        if (!TryMarkCommandProcessed(command.commandId)) return false;
        const int delay = std::clamp(command.delaySeconds, 1, 30);
        logging_.Info("Accepted remote " + (action == L"restart" ? std::string("restart") : std::string("shutdown")) +
            " command from device " + std::to_string(command.requesterDeviceId.size()));
        { std::lock_guard lock(mutex_); workers_.emplace_back([this, action, delay] { ExecuteLocalPowerAction(action, delay); }); }
        return true;
    }

    bool RemotePowerService::HandleWolRelay(RemotePowerWolRelay const& relay)
    {
        if (!account_.IsProfileComplete() || relay.requesterUserId.empty() ||
            _wcsicmp(relay.requesterUserId.c_str(), account_.UserId().c_str()) != 0 || relay.macs.empty() ||
            !TryMarkCommandProcessed(relay.commandId))
        {
            logging_.Warn("Ignored Wake-on-LAN relay request: account validation failed or request was repeated.");
            return false;
        }
        const auto macs = relay.macs;
        const auto broadcasts = relay.broadcasts;
        { std::lock_guard lock(mutex_); workers_.emplace_back([this, macs, broadcasts, target = relay.targetDeviceId]
        {
            int packets{};
            for (auto const& mac : macs)
            {
                if (broadcasts.empty()) packets += SendMagicPackets(mac).packetsSent;
                else for (auto const& broadcast : broadcasts) packets += SendMagicPackets(mac, broadcast).packetsSent;
            }
            logging_.Info("Wake-on-LAN relay completed for device " + std::to_string(target.size()) +
                ": packets=" + std::to_string(packets));
        }); }
        return true;
    }

    void RemotePowerService::ExecuteLocalPowerAction(std::wstring action, int delaySeconds)
    {
        if (stopHost_)
        {
            try { stopHost_(); Sleep(250); }
            catch (...) { }
        }
        const bool restart = action == L"restart";
        std::array<wchar_t, MAX_PATH> systemDirectory{};
        const auto length = GetSystemDirectoryW(systemDirectory.data(), static_cast<UINT>(systemDirectory.size()));
        std::wstring executable = length && length < systemDirectory.size()
            ? std::wstring(systemDirectory.data(), length) + L"\\shutdown.exe" : L"shutdown.exe";
        std::wstring command = L"\"" + executable + L"\" /" + (restart ? L"r" : L"s") +
            L" /t " + std::to_wstring(delaySeconds) + L" /f";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
            nullptr, nullptr, &startup, &process))
        {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return;
        }
        HANDLE token{};
        LUID shutdownPrivilege{};
        bool privilegeReady = false;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        {
            if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &shutdownPrivilege))
            {
                TOKEN_PRIVILEGES privileges{};
                privileges.PrivilegeCount = 1;
                privileges.Privileges[0].Luid = shutdownPrivilege;
                privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                privilegeReady = AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr) &&
                    GetLastError() == ERROR_SUCCESS;
            }
            CloseHandle(token);
        }
        const DWORD reason = SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_MINOR_MAINTENANCE | SHTDN_REASON_FLAG_PLANNED;
        if (InitiateSystemShutdownExW(nullptr, nullptr, static_cast<DWORD>(delaySeconds), TRUE, restart, reason)) return;
        logging_.Error(std::string("Win32 shutdown fallback failed; shutdown privilege ") +
            (privilegeReady ? "enabled" : "unavailable"));
    }
}
