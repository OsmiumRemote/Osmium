module;
#include <windows.h>
module Osmium.Core.ServiceBootHostSupervisor;

import std;
import Osmium.Core.ServiceAutoStart;

namespace Osmium::Core
{
    namespace
    {
        constexpr DWORD TokenDuplicateAccess = 0x0002;
        constexpr DWORD TokenAssignPrimaryAccess = 0x0001;
        constexpr DWORD TokenQueryAccess = 0x0008;
        constexpr DWORD TokenAdjustDefaultAccess = 0x0080;
        constexpr DWORD TokenAdjustSessionIdAccess = 0x0100;
        constexpr DWORD TokenAdjustPrivilegesAccess = 0x0020;
        constexpr DWORD MaximumAllowedAccess = 0x02000000;
        constexpr DWORD WaitTimeout = WAIT_TIMEOUT;
        constexpr DWORD CreateNoWindowFlag = 0x08000000;

        bool AdjustPrivilege(std::wstring_view name) noexcept
        {
            HANDLE token{};
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
            LUID luid{};
            const std::wstring privilege(name);
            const bool lookedUp = LookupPrivilegeValueW(nullptr, privilege.c_str(), &luid) != FALSE;
            bool enabled = false;
            if (lookedUp)
            {
                TOKEN_PRIVILEGES state{};
                state.PrivilegeCount = 1;
                state.Privileges[0].Luid = luid;
                state.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                enabled = AdjustTokenPrivileges(token, FALSE, &state, sizeof(state), nullptr, nullptr) != FALSE &&
                    GetLastError() == ERROR_SUCCESS;
            }
            CloseHandle(token);
            return enabled;
        }
    }

    ServiceBootHostSupervisor::~ServiceBootHostSupervisor() { Stop(); }

    void ServiceBootHostSupervisor::Start()
    {
        if (worker_.joinable()) return;
        worker_ = std::jthread([this](std::stop_token token) { Monitor(token); });
    }

    void ServiceBootHostSupervisor::Stop() noexcept
    {
        if (!worker_.joinable()) return;
        worker_.request_stop();
        worker_.join();
    }

    void ServiceBootHostSupervisor::Monitor(std::stop_token stopToken)
    {
        void* stopEvent = CreateSharedEvent(ServiceHostStopEventName, true, false);
        void* yieldEvent = CreateSharedEvent(ServiceHostYieldEventName, true, false);
        void* forceYieldEvent = CreateSharedEvent(ServiceHostForceYieldEventName, true, false);
        try
        {
            while (!stopToken.stop_requested())
            {
                if (!IsServiceAutoStartEnabled()) StopChild(stopEvent);
                else if (IsDesktopUiActive()) ReapIfExited();
                else
                {
                    const auto activeSession = WTSGetActiveConsoleSessionId();
                    if (activeSession != 0 && activeSession != 0xFFFFFFFF)
                    {
                        bool alive = IsChildAlive();
                        if (alive && hostSessionId_ != activeSession) { StopChild(stopEvent); alive = false; }
                        if (!alive)
                        {
                            SetNativeEventState(stopEvent, false);
                            SetNativeEventState(yieldEvent, false);
                            SetNativeEventState(forceYieldEvent, false);
                            LaunchChildInSession(activeSession);
                        }
                    }
                }
                for (int interval = 0; interval < 15 && !stopToken.stop_requested(); ++interval)
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            StopChild(stopEvent);
        }
        catch (...) { StopChild(stopEvent); }
        CloseNativeHandle(stopEvent);
        CloseNativeHandle(yieldEvent);
        CloseNativeHandle(forceYieldEvent);
    }

    bool ServiceBootHostSupervisor::IsChildAlive()
    {
        if (!hostProcess_) return false;
        if (WaitForSingleObject(static_cast<HANDLE>(hostProcess_), 0) == WaitTimeout) return true;
        CloseHandle(static_cast<HANDLE>(hostProcess_));
        hostProcess_ = nullptr;
        hostSessionId_ = 0xFFFFFFFF;
        return false;
    }

    void ServiceBootHostSupervisor::ReapIfExited()
    {
        if (hostProcess_ && WaitForSingleObject(static_cast<HANDLE>(hostProcess_), 0) != WaitTimeout)
        {
            CloseHandle(static_cast<HANDLE>(hostProcess_));
            hostProcess_ = nullptr;
            hostSessionId_ = 0xFFFFFFFF;
        }
    }

    void ServiceBootHostSupervisor::StopChild(void* stopEvent)
    {
        if (!hostProcess_) return;
        SetNativeEventState(stopEvent, true);
        if (WaitForSingleObject(static_cast<HANDLE>(hostProcess_), 3000) == WaitTimeout)
            TerminateProcess(static_cast<HANDLE>(hostProcess_), 0);
        CloseHandle(static_cast<HANDLE>(hostProcess_));
        hostProcess_ = nullptr;
        hostSessionId_ = 0xFFFFFFFF;
    }

    void ServiceBootHostSupervisor::LaunchChildInSession(std::uint32_t sessionId)
    {
        std::wstring executable(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (!length || length >= executable.size()) return;
        executable.resize(length);
        const auto profile = GetServiceProfileDirectory();
        std::error_code error;
        std::filesystem::create_directories(profile, error);
        if (error) return;

        EnablePrivilege(L"SeTcbPrivilege");
        EnablePrivilege(L"SeAssignPrimaryTokenPrivilege");
        EnablePrivilege(L"SeIncreaseQuotaPrivilege");
        HANDLE selfToken{};
        if (!OpenProcessToken(GetCurrentProcess(), TokenDuplicateAccess | TokenAssignPrimaryAccess | TokenQueryAccess |
            TokenAdjustDefaultAccess | TokenAdjustSessionIdAccess, &selfToken)) return;
        HANDLE primaryToken{};
        const auto closeTokens = [&] { if (primaryToken) CloseHandle(primaryToken); CloseHandle(selfToken); };
        if (!DuplicateTokenEx(selfToken, MaximumAllowedAccess, nullptr, SecurityIdentification, TokenPrimary, &primaryToken))
        {
            closeTokens(); return;
        }
        DWORD session = sessionId;
        if (!SetTokenInformation(primaryToken, TokenSessionId, &session, sizeof(session))) { closeTokens(); return; }

        std::wstring command = L"\"" + executable + L"\" --service-host --data-dir \"" + profile.native() + L"\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.lpDesktop = const_cast<wchar_t*>(L"winsta0\\default");
        PROCESS_INFORMATION process{};
        const auto workingDirectory = std::filesystem::path(executable).parent_path();
        const bool created = CreateProcessAsUserW(primaryToken, executable.c_str(), command.data(), nullptr, nullptr,
            FALSE, CreateNoWindowFlag | NORMAL_PRIORITY_CLASS, nullptr, workingDirectory.c_str(), &startup, &process) != FALSE;
        closeTokens();
        if (!created) return;
        CloseHandle(process.hThread);
        hostProcess_ = process.hProcess;
        hostSessionId_ = sessionId;
    }

    void ServiceBootHostSupervisor::EnablePrivilege(std::wstring_view name) noexcept
    {
        (void)AdjustPrivilege(name);
    }
}
