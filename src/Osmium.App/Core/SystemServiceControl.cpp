module;
#include <windows.h>
#include <shellapi.h>
module Osmium.Core.SystemServiceControl;

import std;

namespace Osmium::Core
{
    bool IsCurrentProcessElevated() noexcept
    {
        HANDLE token{};
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
        TOKEN_ELEVATION elevation{};
        DWORD returned{};
        const bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &returned) != FALSE &&
            elevation.TokenIsElevated != 0;
        CloseHandle(token);
        return elevated;
    }

    bool RunElevatedCommand(std::wstring_view arguments) noexcept
    {
        try
        {
            std::wstring executable(32768, L'\0');
            const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
            if (!length || length >= executable.size()) return false;
            executable.resize(length);
            const std::wstring params(arguments);
            SHELLEXECUTEINFOW info{ sizeof(info) };
            info.fMask = SEE_MASK_NOCLOSEPROCESS;
            info.lpVerb = L"runas";
            info.lpFile = executable.c_str();
            info.lpParameters = params.empty() ? nullptr : params.c_str();
            info.nShow = SW_HIDE;
            if (!ShellExecuteExW(&info)) return false;
            if (!info.hProcess) return true;
            WaitForSingleObject(info.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(info.hProcess, &code);
            CloseHandle(info.hProcess);
            return code == 0;
        }
        catch (...) { return false; }
    }
}
