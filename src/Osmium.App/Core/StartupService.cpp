module;
#include <windows.h>
module Osmium.Core.StartupService;

import std;

namespace Osmium::Core
{
    namespace
    {
        constexpr wchar_t RunRegistryPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
        constexpr wchar_t RunValueName[] = L"Osmium";

        std::wstring BuildRunCommand() noexcept
        {
            try
            {
                std::wstring executable(32768, L'\0');
                const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
                if (!length || length >= executable.size()) return {};
                executable.resize(length);
                const auto root = std::filesystem::path(executable).parent_path();
                const auto updater = root / L"updater" / L"Osmium.Updater.exe";
                if (std::filesystem::is_regular_file(updater))
                    return L"\"" + updater.native() + L"\" --launch --startup";
                return L"\"" + executable + L"\" --startup";
            }
            catch (...) { return {}; }
        }
    }

    bool IsAutoStartEnabled() noexcept
    {
        HKEY key{};
        if (RegOpenKeyExW(HKEY_CURRENT_USER, RunRegistryPath, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
        DWORD type{};
        DWORD bytes{};
        const auto result = RegQueryValueExW(key, RunValueName, nullptr, &type, nullptr, &bytes);
        RegCloseKey(key);
        return result == ERROR_SUCCESS && type == REG_SZ && bytes > sizeof(wchar_t);
    }

    bool SetAutoStartEnabled(bool enabled) noexcept
    {
        HKEY key{};
        if (RegCreateKeyExW(HKEY_CURRENT_USER, RunRegistryPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
            return false;
        LONG result = ERROR_SUCCESS;
        if (!enabled) result = RegDeleteValueW(key, RunValueName);
        else
        {
            const auto command = BuildRunCommand();
            if (command.empty()) result = ERROR_FILE_NOT_FOUND;
            else result = RegSetValueExW(key, RunValueName, 0, REG_SZ,
                reinterpret_cast<BYTE const*>(command.c_str()), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        }
        RegCloseKey(key);
        return result == ERROR_SUCCESS || (!enabled && result == ERROR_FILE_NOT_FOUND);
    }

    void SyncExecutablePathIfEnabled() noexcept
    {
        try
        {
            if (!IsAutoStartEnabled()) return;
            const auto command = BuildRunCommand();
            if (command.empty()) return;
            HKEY key{};
            if (RegOpenKeyExW(HKEY_CURRENT_USER, RunRegistryPath, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
            RegSetValueExW(key, RunValueName, 0, REG_SZ,
                reinterpret_cast<BYTE const*>(command.c_str()), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(key);
        }
        catch (...) { }
    }
}
