module;

#include <windows.h>
#include <winsvc.h>

module Osmium.Updater.InstalledService;

import std;
import winrt_base;
import Osmium.Update.WindowsLocation;

namespace Osmium::Updater
{
    namespace
    {
        constexpr wchar_t ServiceName[] = L"OsmiumSvc";
        constexpr wchar_t DesktopUiMutexName[] = L"Global\\OsmiumDesktopUiActive";
        constexpr wchar_t ServiceStreamingEventName[] = L"Global\\OsmiumServiceHostStreaming";

        bool IsElevated() noexcept
        {
            HANDLE token{};
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
            TOKEN_ELEVATION elevation{};
            DWORD size{};
            const bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) && elevation.TokenIsElevated;
            CloseHandle(token);
            return elevated;
        }

        bool SessionActive() noexcept
        {
            HANDLE desktop = OpenMutexW(SYNCHRONIZE, FALSE, DesktopUiMutexName);
            if (desktop)
            {
                CloseHandle(desktop);
                return true;
            }
            if (GetLastError() == ERROR_ACCESS_DENIED) return true;
            HANDLE streaming = OpenEventW(SYNCHRONIZE, FALSE, ServiceStreamingEventName);
            if (!streaming) return GetLastError() == ERROR_ACCESS_DENIED;
            const bool active = WaitForSingleObject(streaming, 0) == WAIT_OBJECT_0;
            CloseHandle(streaming);
            return active;
        }

        [[noreturn]] void ThrowLastError()
        {
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        }
    }

    InstalledServiceController::InstalledServiceController(void* service) noexcept : service_(service)
    {
    }

    std::unique_ptr<InstalledServiceController> InstalledServiceController::Open(std::filesystem::path const& installRoot)
    {
        if (!Osmium::Update::OwnsSystemService(installRoot)) return {};
        if (!Osmium::Update::IsProtectedInstall(installRoot) || !IsElevated())
            throw std::system_error(std::make_error_code(std::errc::permission_denied));
        SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        if (!manager) ThrowLastError();
        SC_HANDLE service = OpenServiceW(manager, ServiceName, SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP);
        const DWORD error = GetLastError();
        CloseServiceHandle(manager);
        if (!service)
        {
            SetLastError(error);
            ThrowLastError();
        }
        return std::unique_ptr<InstalledServiceController>(new InstalledServiceController(service));
    }

    InstalledServiceController::~InstalledServiceController()
    {
        if (service_) CloseServiceHandle(static_cast<SC_HANDLE>(service_));
    }

    std::uint32_t InstalledServiceController::State() const
    {
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(static_cast<SC_HANDLE>(service_), &status)) ThrowLastError();
        return status.dwCurrentState;
    }

    void InstalledServiceController::WaitForState(std::uint32_t state)
    {
        const ULONGLONG deadline = GetTickCount64() + 45000;
        while (State() != state)
        {
            if (GetTickCount64() >= deadline) throw std::system_error(std::make_error_code(std::errc::timed_out));
            Sleep(200);
        }
    }

    void InstalledServiceController::WaitForIdle(std::function<void()> const& onWaiting)
    {
        while (SessionActive())
        {
            if (onWaiting) onWaiting();
            Sleep(500);
        }
    }

    void InstalledServiceController::Stop(std::function<void()> const& onWaiting)
    {
        WaitForIdle(onWaiting);
        if (State() == SERVICE_STOPPED) return;
        SERVICE_STATUS status{};
        if (!ControlService(static_cast<SC_HANDLE>(service_), SERVICE_CONTROL_STOP, &status)) ThrowLastError();
        restart_ = true;
        WaitForState(SERVICE_STOPPED);
    }

    void InstalledServiceController::Restore()
    {
        if (!restart_ || State() == SERVICE_RUNNING) return;
        WaitForState(SERVICE_STOPPED);
        if (!StartServiceW(static_cast<SC_HANDLE>(service_), 0, nullptr) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING) ThrowLastError();
        WaitForState(SERVICE_RUNNING);
        restart_ = false;
    }
}
