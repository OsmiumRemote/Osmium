module;

#include <windows.h>
#include <shellapi.h>

module Osmium.Core.QuickLaunchLocalCatalog;

import std;
import winrt_base;
import Osmium.Core.AccountModels;

namespace Osmium::Core
{
    namespace
    {
        bool NormalizePath(std::wstring_view input, std::filesystem::path& output)
        {
            std::wstring value(input);
            const auto first = value.find_first_not_of(L" \t\r\n");
            if (first == std::wstring::npos) return false;
            value = value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
            while (!value.empty() && value.front() == L'"') value.erase(value.begin());
            while (!value.empty() && value.back() == L'"') value.pop_back();
            if (value.size() < 2 || value.size() > 520 || value.starts_with(L"\\\\") || value.find(L"..") != std::wstring::npos ||
                !((value[0] >= L'A' && value[0] <= L'Z') || (value[0] >= L'a' && value[0] <= L'z')) || value[1] != L':') return false;
            if (value.size() == 2) value += L"\\";
            else if (value[2] != L'\\') return false;
            try
            {
                output = std::filesystem::absolute(std::filesystem::path(value)).lexically_normal();
                return output.is_absolute() && !output.native().starts_with(L"\\\\");
            }
            catch (...) { return false; }
        }

        bool HiddenAndSystem(std::filesystem::path const& path)
        {
            const auto attributes = GetFileAttributesW(path.c_str());
            constexpr DWORD hiddenSystem = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
            return attributes != INVALID_FILE_ATTRIBUTES && (attributes & hiddenSystem) == hiddenSystem;
        }

        bool ValidExecutable(std::filesystem::path const& path)
        {
            auto extension = path.extension().native();
            if (!std::ranges::equal(extension, L".exe", [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); })) return false;
            std::ifstream file(path, std::ios::binary);
            if (!file) return false;
            std::array<std::uint8_t, 64> header{};
            file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
            if (file.gcount() != static_cast<std::streamsize>(header.size()) || header[0] != 'M' || header[1] != 'Z') return false;
            const std::uint32_t offset = static_cast<std::uint32_t>(header[60]) |
                (static_cast<std::uint32_t>(header[61]) << 8) | (static_cast<std::uint32_t>(header[62]) << 16) |
                (static_cast<std::uint32_t>(header[63]) << 24);
            std::error_code error;
            const auto length = std::filesystem::file_size(path, error);
            if (error || offset > length || length - offset < 4) return false;
            file.seekg(offset);
            std::array<std::uint8_t, 4> signature{};
            file.read(reinterpret_cast<char*>(signature.data()), signature.size());
            return file.gcount() == static_cast<std::streamsize>(signature.size()) && signature == std::array<std::uint8_t, 4>{'P', 'E', 0, 0};
        }

        int CandidateScore(std::wstring_view filename, std::wstring_view folder)
        {
            std::wstring folded(filename);
            std::ranges::transform(folded, folded.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            for (std::wstring_view term : {L"unins", L"crash", L"redist", L"vcredist", L"dxsetup", L"updater"})
                if (folded.find(term) != std::wstring::npos) return -10;
            auto stem = std::filesystem::path(filename).stem().native();
            std::wstring foldedStem(stem);
            std::wstring foldedFolder(folder);
            std::ranges::transform(foldedStem, foldedStem.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            std::ranges::transform(foldedFolder, foldedFolder.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            return !foldedFolder.empty() && foldedStem == foldedFolder ? 20 : 0;
        }
    }

    QuickLaunchBrowseResult BrowseLocalDirectory(std::optional<std::wstring_view> requestedPath) noexcept
    {
        QuickLaunchBrowseResult result;
        try
        {
            if (!requestedPath || requestedPath->empty())
            {
                const DWORD drives = GetLogicalDrives();
                for (unsigned index = 0; index < 26; ++index)
                {
                    if ((drives & (1u << index)) == 0) continue;
                    std::wstring root{static_cast<wchar_t>(L'A' + index), L':', L'\\'};
                    const auto type = GetDriveTypeW(root.c_str());
                    if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) continue;
                    wchar_t label[MAX_PATH]{};
                    if (!GetVolumeInformationW(root.c_str(), label, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0)) continue;
                    std::wstring name = root.substr(0, 2);
                    if (*label) name += L" (" + std::wstring(label) + L")";
                    result.Directories.push_back({std::move(name), std::move(root)});
                }
                result.Ok = true;
                result.Code = OsmiumErrorCode::Ok;
                return result;
            }

            std::filesystem::path path;
            if (!NormalizePath(*requestedPath, path))
            {
                result.Code = OsmiumErrorCode::InvalidInput;
                result.Reason = L"INVALID_PATH";
                return result;
            }
            std::error_code error;
            if (std::filesystem::is_regular_file(path, error)) path = path.parent_path();
            if (error || !std::filesystem::is_directory(path, error))
            {
                result.Code = OsmiumErrorCode::QuickLaunchNotFound;
                result.Reason = L"DIRECTORY_NOT_FOUND";
                return result;
            }

            for (std::filesystem::directory_iterator it(path, error), end; !error && it != end; it.increment(error))
            {
                if (!it->is_directory(error) || error || HiddenAndSystem(it->path())) continue;
                result.Directories.push_back({it->path().filename().native(), it->path().native()});
                if (result.Directories.size() >= 300) break;
            }
            if (error)
            {
                result.Code = error == std::errc::permission_denied ? OsmiumErrorCode::Forbidden : OsmiumErrorCode::InternalError;
                result.Reason = error == std::errc::permission_denied ? L"ACCESS_DENIED" : std::wstring(winrt::to_hstring(error.message()));
                return result;
            }

            error.clear();
            for (std::filesystem::directory_iterator it(path, error), end; !error && it != end; it.increment(error))
            {
                if (!it->is_regular_file(error) || error) continue;
                const auto extension = it->path().extension().native();
                if (!std::ranges::equal(extension, L".exe", [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); })) continue;
                result.Executables.push_back({it->path().filename().native(), it->path().native()});
                if (result.Executables.size() >= 200) break;
            }
            if (error)
            {
                result.Code = error == std::errc::permission_denied ? OsmiumErrorCode::Forbidden : OsmiumErrorCode::InternalError;
                result.Reason = error == std::errc::permission_denied ? L"ACCESS_DENIED" : std::wstring(winrt::to_hstring(error.message()));
                return result;
            }

            const auto byName = [](QuickLaunchBrowseEntry const& left, QuickLaunchBrowseEntry const& right)
            {
                return _wcsicmp(left.Name.c_str(), right.Name.c_str()) < 0;
            };
            std::ranges::sort(result.Directories, byName);
            std::ranges::sort(result.Executables, byName);
            result.CurrentPath = path.native();
            result.ParentPath = path.parent_path().native();
            result.Ok = true;
            result.Code = OsmiumErrorCode::Ok;
            return result;
        }
        catch (std::exception const& error)
        {
            result.Code = OsmiumErrorCode::InternalError;
            result.Reason = winrt::to_hstring(error.what()).c_str();
            return result;
        }
        catch (...)
        {
            result.Code = OsmiumErrorCode::InternalError;
            result.Reason = L"INTERNAL_ERROR";
            return result;
        }
    }

    QuickLaunchValidateResult ValidateLocalExecutablePath(std::wstring_view requestedPath) noexcept
    {
        QuickLaunchValidateResult result;
        std::filesystem::path path;
        if (!NormalizePath(requestedPath, path))
        {
            result.Code = OsmiumErrorCode::InvalidInput;
            result.Reason = L"INVALID_PATH";
            return result;
        }
        try
        {
            std::error_code error;
            if (std::filesystem::is_regular_file(path, error))
            {
                if (!ValidExecutable(path))
                {
                    result.Code = OsmiumErrorCode::InvalidInput;
                    result.Reason = L"NOT_VALID_EXE";
                    return result;
                }
                result.Ok = true;
                result.Code = OsmiumErrorCode::Ok;
                result.DirectoryPath = path.parent_path().native();
                result.ResolvedExePath = path.native();
                result.SuggestedName = path.stem().native();
                return result;
            }
            if (!std::filesystem::is_directory(path, error))
            {
                result.Code = OsmiumErrorCode::QuickLaunchNotFound;
                result.Reason = L"PATH_NOT_FOUND";
                return result;
            }
            for (std::filesystem::directory_iterator it(path, error), end; !error && it != end; it.increment(error))
            {
                if (!it->is_regular_file(error) || error || !ValidExecutable(it->path())) continue;
                result.Candidates.push_back({it->path().filename().native(), it->path().native()});
                if (result.Candidates.size() == 100) break;
            }
            if (error)
            {
                result.Code = error == std::errc::permission_denied ? OsmiumErrorCode::Forbidden : OsmiumErrorCode::InternalError;
                result.Reason = error == std::errc::permission_denied ? L"ACCESS_DENIED" : std::wstring(winrt::to_hstring(error.message()));
                return result;
            }
            if (result.Candidates.empty())
            {
                result.Code = OsmiumErrorCode::QuickLaunchNotFound;
                result.Reason = L"NO_EXECUTABLE_IN_DIR";
                result.DirectoryPath = path.native();
                return result;
            }
            const auto folderName = path.filename().native();
            std::ranges::sort(result.Candidates, [&](auto const& left, auto const& right)
            {
                const int leftScore = CandidateScore(left.Name, folderName);
                const int rightScore = CandidateScore(right.Name, folderName);
                return leftScore != rightScore ? leftScore > rightScore : _wcsicmp(left.Name.c_str(), right.Name.c_str()) < 0;
            });
            result.Ok = true;
            result.Code = OsmiumErrorCode::Ok;
            result.DirectoryPath = path.native();
            result.NeedsExeSelection = result.Candidates.size() != 1;
            if (!result.NeedsExeSelection)
            {
                result.ResolvedExePath = result.Candidates.front().Path;
                result.SuggestedName = std::filesystem::path(result.ResolvedExePath).stem().native();
            }
            return result;
        }
        catch (std::exception const& exception)
        {
            result.Code = OsmiumErrorCode::InternalError;
            result.Reason = winrt::to_hstring(exception.what()).c_str();
            return result;
        }
        catch (...)
        {
            result.Code = OsmiumErrorCode::InternalError;
            result.Reason = L"INTERNAL_ERROR";
            return result;
        }
    }

    bool LaunchLocalExecutable(std::wstring_view requestedPath, void** processHandle, std::uint32_t* processId,
        std::wstring* errorMessage) noexcept
    {
        if (processHandle) *processHandle = nullptr;
        if (processId) *processId = 0;
        if (errorMessage) errorMessage->clear();
        try
        {
            std::filesystem::path path;
            if (!NormalizePath(requestedPath, path) || !ValidExecutable(path))
            {
                if (errorMessage) *errorMessage = L"INVALID_EXECUTABLE";
                return false;
            }
            SHELLEXECUTEINFOW execute{};
            execute.cbSize = sizeof(execute);
            execute.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
            execute.lpVerb = L"open";
            execute.lpFile = path.c_str();
            const auto workingDirectory = path.parent_path();
            execute.lpDirectory = workingDirectory.c_str();
            execute.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&execute))
            {
                if (errorMessage) *errorMessage = std::to_wstring(GetLastError());
                return false;
            }
            if (processId && execute.hProcess) *processId = GetProcessId(execute.hProcess);
            if (processHandle) *processHandle = execute.hProcess;
            else if (execute.hProcess) CloseHandle(execute.hProcess);
            return true;
        }
        catch (std::exception const& error)
        {
            if (errorMessage) *errorMessage = winrt::to_hstring(error.what()).c_str();
            return false;
        }
        catch (...)
        {
            if (errorMessage) *errorMessage = L"INTERNAL_ERROR";
            return false;
        }
    }
}
