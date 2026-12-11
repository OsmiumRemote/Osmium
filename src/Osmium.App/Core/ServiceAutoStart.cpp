module;
#include <shlobj.h>

#include <windows.h>
#include <shellapi.h>
#include <sddl.h>
#include <aclapi.h>

module Osmium.Core.ServiceAutoStart;
import std;
import winrt_base;
import Osmium.Core.DpapiStorage;

namespace Osmium::Core
{
    namespace
    {
        constexpr wchar_t RegistryPath[] = L"SOFTWARE\\Osmium";
        constexpr wchar_t EnabledValue[] = L"ServiceAutoStart";
        constexpr wchar_t DataDirectoryValue[] = L"ServiceDataDir";
        constexpr wchar_t StopEventName[] = L"Global\\OsmiumServiceHostStop";
        constexpr wchar_t IdentityName[] = L"osmium_identity.svc.dat";
        constexpr wchar_t SessionName[] = L"osmium_account_session.svc.dat";
        constexpr wchar_t PrivacyWallpaperName[] = L"privacy-wallpaper.jpg";

        std::filesystem::path InstallDirectory()
        {
            std::wstring path(32768, L'\0');
            const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (!size || size == path.size()) winrt::throw_last_error();
            path.resize(size);
            return std::filesystem::path(path).parent_path();
        }

        std::filesystem::path DefaultProfileDirectory()
        {
            PWSTR commonData = nullptr;
            winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_ProgramData, KF_FLAG_DEFAULT, nullptr, &commonData));
            const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(commonData, CoTaskMemFree);
            return std::filesystem::path(folder.get()) / L"Osmium" / L"ServiceProfile";
        }

        bool IsElevated()
        {
            HANDLE token = nullptr;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
            TOKEN_ELEVATION elevation{};
            DWORD size = sizeof(elevation);
            const bool elevated = GetTokenInformation(token, TokenElevation, &elevation, size, &size) && elevation.TokenIsElevated;
            CloseHandle(token);
            return elevated;
        }

        bool RestartElevated(bool enable, std::filesystem::path const& sourceDataDirectory = {})
        {
            const auto executable = InstallDirectory() / L"Osmium.exe";
            std::wstring command = L"\"" + executable.native() + L"\" " +
                (enable ? L"--enable-boot-service" : L"--disable-boot-service");
            if (!sourceDataDirectory.empty())
            {
                command += L" --data-dir \"" + sourceDataDirectory.native() + L"\"";
            }
            else
            {
                int count = 0;
                auto arguments = CommandLineToArgvW(GetCommandLineW(), &count);
                if (arguments)
                {
                    for (int i = 1; i < count; ++i)
                    {
                        if (std::wstring_view(arguments[i]) == L"--data-dir" && i + 1 < count)
                            command += L" --data-dir \"" + std::wstring(arguments[++i]) + L"\"";
                    }
                    LocalFree(arguments);
                }
            }
            SHELLEXECUTEINFOW info{sizeof(info)};
            info.fMask = SEE_MASK_NOCLOSEPROCESS;
            info.lpVerb = L"runas";
            info.lpFile = executable.c_str();
            info.lpParameters = command.c_str() + (executable.native().size() + 3);
            info.nShow = SW_HIDE;
            if (!ShellExecuteExW(&info)) return false;
            if (!info.hProcess) return true;
            WaitForSingleObject(info.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(info.hProcess, &code);
            CloseHandle(info.hProcess);
            return code == 0;
        }

        bool CopyProfileFile(std::filesystem::path const& source, std::filesystem::path const& destination)
        {
            if (!std::filesystem::is_regular_file(source)) return true;
            const auto temporary = destination.native() + L".tmp";
            if (!CopyFileW(source.c_str(), temporary.c_str(), FALSE)) return false;
            if (!MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                DeleteFileW(temporary.c_str());
                return false;
            }
            return true;
        }

        bool RemoveProtectedFile(std::filesystem::path const& path)
        {
            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
            if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
            LARGE_INTEGER size{};
            bool success = GetFileSizeEx(file, &size) != FALSE;
            std::array<std::uint8_t, 4096> zeros{};
            while (success && size.QuadPart > 0)
            {
                const DWORD writeSize = static_cast<DWORD>(std::min<LONGLONG>(size.QuadPart, zeros.size()));
                DWORD written = 0;
                success = WriteFile(file, zeros.data(), writeSize, &written, nullptr) && written == writeSize;
                size.QuadPart -= written;
            }
            success = FlushFileBuffers(file) && success;
            CloseHandle(file);
            return DeleteFileW(path.c_str()) != FALSE && success;
        }

        bool SetAutoStartValue(DWORD value)
        {
            HKEY key{};
            if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, RegistryPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
                return false;
            const auto result = RegSetValueExW(key, EnabledValue, 0, REG_DWORD,
                reinterpret_cast<BYTE const*>(&value), sizeof(value));
            RegCloseKey(key);
            return result == ERROR_SUCCESS;
        }
    }

    bool EnableServiceAutoStart(std::filesystem::path const& sourceDataDirectory)
    {
        if (!IsElevated()) return RestartElevated(true, sourceDataDirectory);
        const auto profile = DefaultProfileDirectory();
        std::error_code error;
        std::filesystem::create_directories(profile, error);
        if (error) return false;
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)", SDDL_REVISION_1, &descriptor, nullptr)) return false;
        const BOOL aclApplied = SetFileSecurityW(profile.c_str(), DACL_SECURITY_INFORMATION, descriptor);
        LocalFree(descriptor);
        if (!aclApplied) return false;

        HKEY key{};
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, RegistryPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
            return false;
        const auto profileText = profile.native();
        const auto pathResult = RegSetValueExW(key, DataDirectoryValue, 0, REG_SZ,
            reinterpret_cast<BYTE const*>(profileText.c_str()), static_cast<DWORD>((profileText.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
        if (pathResult != ERROR_SUCCESS) return false;

        std::filesystem::path source = sourceDataDirectory;
        if (source.empty())
        {
            int argumentCount = 0;
            auto arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
            if (arguments)
            {
                for (int i = 1; i + 1 < argumentCount; ++i)
                {
                    if (std::wstring_view(arguments[i]) == L"--data-dir")
                    {
                        source = std::filesystem::path(arguments[i + 1]);
                        break;
                    }
                }
                LocalFree(arguments);
            }
        }
        if (!source.empty())
        {
            if (!CopyProfileFile(source / L"settings.json", profile / L"settings.json") ||
                !CopyProfileFile(source / PrivacyWallpaperName, profile / PrivacyWallpaperName) ||
                !CopyProfileFile(source / IdentityName, profile / IdentityName) ||
                !CopyProfileFile(source / SessionName, profile / SessionName)) return false;
            RemoveProtectedFile(source / IdentityName);
            RemoveProtectedFile(source / SessionName);
        }
        if (!SetAutoStartValue(1)) return false;
        const auto enginePath = InstallDirectory() / L"OsmiumEngine.dll";
        HMODULE engine = LoadLibraryExW(enginePath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!engine) return false;
        const auto isRunning = reinterpret_cast<int(__cdecl*)()>(GetProcAddress(engine, "Osmium_IsSystemServiceRunning"));
        const auto installService = reinterpret_cast<int(__cdecl*)()>(GetProcAddress(engine, "Osmium_InstallSystemService"));
        const bool success = isRunning && installService && (isRunning() != 0 || installService() != 0);
        FreeLibrary(engine);
        if (!success) SetAutoStartValue(0);
        return success;
    }

    bool DisableServiceAutoStart()
    {
        if (!IsElevated()) return RestartElevated(false);
        if (!SetAutoStartValue(0)) return false;
        HANDLE stopEvent = OpenEventW(EVENT_MODIFY_STATE, FALSE, StopEventName);
        if (stopEvent)
        {
            SetEvent(stopEvent);
            CloseHandle(stopEvent);
        }
        std::filesystem::path profile;
        DWORD type = 0;
        DWORD size = 0;
        HKEY key{};
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RegistryPath, 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
        {
            if (RegQueryValueExW(key, DataDirectoryValue, nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
                type == REG_SZ && size >= sizeof(wchar_t))
            {
                std::wstring path(size / sizeof(wchar_t), L'\0');
                if (RegQueryValueExW(key, DataDirectoryValue, nullptr, &type,
                    reinterpret_cast<BYTE*>(path.data()), &size) == ERROR_SUCCESS)
                {
                    path.resize(std::wcslen(path.c_str()));
                    profile = path;
                }
            }
            RegCloseKey(key);
        }
        if (!profile.empty())
        {
            RemoveProtectedFile(profile / IdentityName);
            RemoveProtectedFile(profile / SessionName);
            DeleteFileW((profile / L"identity.json").c_str());
        }
        return true;
    }

    bool IsServiceAutoStartEnabled() noexcept
    {
        HKEY key{};
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RegistryPath, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
        DWORD value{}, type{}, size = sizeof(value);
        const auto result = RegQueryValueExW(key, EnabledValue, nullptr, &type, reinterpret_cast<BYTE*>(&value), &size);
        RegCloseKey(key);
        return result == ERROR_SUCCESS && type == REG_DWORD && value != 0;
    }

    bool IsCurrentProcessElevated() noexcept { return IsElevated(); }

    std::filesystem::path GetServiceProfileDirectory()
    {
        HKEY key{};
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RegistryPath, 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
        {
            DWORD type{}, bytes{};
            if (RegQueryValueExW(key, DataDirectoryValue, nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS &&
                type == REG_SZ && bytes >= sizeof(wchar_t))
            {
                std::wstring path(bytes / sizeof(wchar_t), L'\0');
                if (RegQueryValueExW(key, DataDirectoryValue, nullptr, &type,
                    reinterpret_cast<BYTE*>(path.data()), &bytes) == ERROR_SUCCESS)
                {
                    RegCloseKey(key);
                    if (!path.empty() && path.back() == L'\0') path.pop_back();
                    if (!path.empty()) return path;
                    return DefaultProfileDirectory();
                }
            }
            RegCloseKey(key);
        }
        return DefaultProfileDirectory();
    }

    bool IsDesktopUiActive() noexcept
    {
        HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, DesktopUiActiveMutexName);
        if (!mutex) return false;
        CloseHandle(mutex);
        return true;
    }

    bool IsServiceHostStreaming() noexcept
    {
        HANDLE event = OpenEventW(SYNCHRONIZE, FALSE, ServiceHostStreamingEventName);
        if (!event) return false;
        const bool active = WaitForSingleObject(event, 0) == WAIT_OBJECT_0;
        CloseHandle(event);
        return active;
    }

    void SignalServiceHostYield(bool force) noexcept
    {
        const auto eventName = force ? ServiceHostForceYieldEventName : ServiceHostYieldEventName;
        HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, eventName);
        if (!event) return;
        SetEvent(event);
        CloseHandle(event);
    }

    void* AcquireDesktopUiActiveMutex() noexcept
    {
        PSECURITY_DESCRIPTOR descriptor{};
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;AU)", SDDL_REVISION_1, &descriptor, nullptr)) return nullptr;
        SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor, FALSE};
        HANDLE mutex = CreateMutexW(&attributes, TRUE, DesktopUiActiveMutexName);
        const auto error = GetLastError();
        LocalFree(descriptor);
        if (!mutex) return nullptr;
        if (error == ERROR_ALREADY_EXISTS)
        {
            CloseHandle(mutex);
            return nullptr;
        }
        return mutex;
    }

    void* CreateSharedEvent(std::wstring_view name, bool manualReset, bool initialState) noexcept
    {
        PSECURITY_DESCRIPTOR descriptor{};
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;AU)", SDDL_REVISION_1, &descriptor, nullptr)) return nullptr;
        SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor, FALSE};
        const std::wstring eventName(name);
        HANDLE event = CreateEventW(&attributes, manualReset, initialState, eventName.c_str());
        LocalFree(descriptor);
        return event;
    }

    void SetNativeEventState(void* handle, bool signaled) noexcept
    {
        if (!handle) return;
        if (signaled) SetEvent(static_cast<HANDLE>(handle));
        else ResetEvent(static_cast<HANDLE>(handle));
    }

    bool IsNativeEventSignaled(void* handle) noexcept
    {
        return handle && WaitForSingleObject(static_cast<HANDLE>(handle), 0) == WAIT_OBJECT_0;
    }

    void CloseNativeHandle(void* handle) noexcept
    {
        if (handle) CloseHandle(static_cast<HANDLE>(handle));
    }

    void SyncProfileFileToService(std::filesystem::path const& source, std::wstring_view targetName) noexcept
    {
        try
        {
            if (!IsServiceAutoStartEnabled() || !std::filesystem::is_regular_file(source)) return;
            const auto profile = GetServiceProfileDirectory();
            if (!std::filesystem::is_directory(profile)) return;
            CopyProfileFile(source, profile / std::wstring(targetName));
        }
        catch (...) { }
    }

    void WriteServiceIdentityBytes(std::span<std::byte const> bytes) noexcept
    {
        try
        {
            if (!IsServiceAutoStartEnabled()) return;
            const auto profile = GetServiceProfileDirectory();
            if (!std::filesystem::is_directory(profile)) return;
            DpapiStorage::WriteBytesAtomic(profile / IdentityName, bytes);
        }
        catch (...) { }
    }

    void WriteServiceSessionBytes(std::span<std::byte const> bytes) noexcept
    {
        try
        {
            if (!IsServiceAutoStartEnabled()) return;
            const auto profile = GetServiceProfileDirectory();
            if (!std::filesystem::is_directory(profile)) return;
            DpapiStorage::WriteBytesAtomic(profile / SessionName, bytes);
        }
        catch (...) { }
    }

    void RemoveServiceIdentityFile() noexcept
    {
        try { RemoveProtectedFile(GetServiceProfileDirectory() / IdentityName); }
        catch (...) { }
    }

    void RemoveServiceSessionFile() noexcept
    {
        try { RemoveProtectedFile(GetServiceProfileDirectory() / SessionName); }
        catch (...) { }
    }
}
