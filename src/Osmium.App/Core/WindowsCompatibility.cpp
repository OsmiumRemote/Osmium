module;
#include <windows.h>
#include <winternl.h>
module Osmium.Core.WindowsCompatibility;

import std;

namespace Osmium::Core
{
    namespace
    {
        bool IsWindowsBuildAtLeast(DWORD build) noexcept
        {
            const auto ntdll = GetModuleHandleW(L"ntdll.dll");
            if (!ntdll) return false;
            using QueryVersion = NTSTATUS(WINAPI*)(PRTL_OSVERSIONINFOW);
#pragma warning(suppress : 4191)
            const auto queryVersion = reinterpret_cast<QueryVersion>(GetProcAddress(ntdll, "RtlGetVersion"));
            RTL_OSVERSIONINFOW version{};
            version.dwOSVersionInfoSize = sizeof(version);
            return queryVersion && queryVersion(&version) >= 0 &&
                (version.dwMajorVersion > 10 || (version.dwMajorVersion == 10 && version.dwBuildNumber >= build));
        }
    }

    bool SupportsPrivacyScreen() noexcept { return IsWindowsBuildAtLeast(18362); }
    bool SupportsVirtualDisplay() noexcept { return IsWindowsBuildAtLeast(17763); }
}
