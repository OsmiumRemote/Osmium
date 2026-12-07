module;
#include <windows.h>
#include <shlobj.h>
module Osmium.Update.WindowsLocation;

import std;
import Osmium.Update.PathPolicy;

namespace Osmium::Update
{
    std::filesystem::path InstallLock(std::filesystem::path const& root) { return root / L".osmium-update.lock"; }

    bool IsInstalling(std::filesystem::path const& root) noexcept
    {
        try
        {
            const auto path = InstallLock(root);
            RequirePlainPath(path);
            if (!std::filesystem::exists(path)) return false;
            HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file != INVALID_HANDLE_VALUE) { CloseHandle(file); return false; }
            return GetLastError() == ERROR_SHARING_VIOLATION;
        }
        catch (...) { return false; }
    }

    bool IsProtectedInstall(std::filesystem::path const& root) noexcept
    {
        try
        {
            PWSTR programFiles{};
            if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, KF_FLAG_DEFAULT, nullptr, &programFiles))) return false;
            std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(programFiles, CoTaskMemFree);
            auto expected = std::filesystem::path(folder.get()) / L"Osmium";
            auto actual = std::filesystem::absolute(root).lexically_normal();
            expected = expected.lexically_normal();
            std::wstring lhs = actual.native(), rhs = expected.native();
            std::transform(lhs.begin(), lhs.end(), lhs.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            std::transform(rhs.begin(), rhs.end(), rhs.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            while (!lhs.empty() && (lhs.back() == L'\\' || lhs.back() == L'/')) lhs.pop_back();
            while (!rhs.empty() && (rhs.back() == L'\\' || rhs.back() == L'/')) rhs.pop_back();
            return lhs == rhs;
        }
        catch (...) { return false; }
    }

    bool OwnsSystemService(std::filesystem::path const& root) noexcept
    {
        try
        {
            std::array<wchar_t, 4096> image{};
            DWORD size = static_cast<DWORD>(image.size() * sizeof(wchar_t));
            DWORD type{};
            if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\OsmiumSvc",
                L"ImagePath", RRF_RT_REG_SZ, &type, image.data(), &size) != ERROR_SUCCESS) return false;
            std::array<wchar_t, 4096> expanded{};
            const auto expandedLength = ExpandEnvironmentStringsW(image.data(), expanded.data(), static_cast<DWORD>(expanded.size()));
            if (!expandedLength || expandedLength >= expanded.size()) return false;
            const auto executable = (std::filesystem::absolute(root) / L"Osmium.exe").native();
            const std::wstring quoted = L"\"" + executable + L"\" --service";
            const std::wstring plain = executable + L" --service";
            return _wcsicmp(expanded.data(), quoted.c_str()) == 0 || _wcsicmp(expanded.data(), plain.c_str()) == 0;
        }
        catch (...) { return false; }
    }
}
