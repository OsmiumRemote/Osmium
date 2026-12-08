module;
#include <objbase.h>

#include <windows.h>
#include <winver.h>

#undef GetObject

module Osmium.Update.Transaction;

import std;
import winrt_base;
import winrt.Windows.Data.Json;
import Osmium.Update.Models;
import Osmium.Update.PathPolicy;
import Osmium.Update.ReleaseIndex;
import Osmium.Update.UpdateDownloadClient;

namespace Osmium::Update
{
    namespace
    {
        struct Operation final { std::wstring Path; bool Present{}; };

        std::filesystem::path TransactionDirectory(std::filesystem::path const& root) { return root / L".osmium-update"; }
        std::filesystem::path RecoveryPath(std::filesystem::path const& root) { return TransactionDirectory(root) / L"journal.json"; }
        std::filesystem::path BackupPath(std::filesystem::path const& root, std::size_t index)
        {
            return TransactionDirectory(root) / L"backup" / std::to_wstring(index);
        }

        std::wstring FoldPath(std::wstring_view path)
        {
            std::wstring folded(path);
            std::ranges::transform(folded, folded.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            return folded;
        }

        std::optional<std::array<std::uint16_t, 4>> ParseVersion(std::wstring_view text)
        {
            std::array<std::uint16_t, 4> result{};
            std::size_t begin{};
            for (std::size_t index = 0; index < result.size(); ++index)
            {
                const auto end = text.find(L'.', begin);
                const auto field = text.substr(begin, end == std::wstring_view::npos ? text.size() - begin : end - begin);
                if (field.empty() || field.size() > 9) return std::nullopt;
                unsigned value{};
                for (wchar_t ch : field)
                {
                    if (ch < L'0' || ch > L'9') return std::nullopt;
                    value = value * 10 + static_cast<unsigned>(ch - L'0');
                    if (value > 65535) return std::nullopt;
                }
                result[index] = static_cast<std::uint16_t>(value);
                if (index + 1 < result.size())
                {
                    if (end == std::wstring_view::npos) return std::nullopt;
                    begin = end + 1;
                }
                else if (end != std::wstring_view::npos) return std::nullopt;
            }
            return result;
        }

        std::optional<std::array<std::uint16_t, 4>> ReadFileVersion(std::filesystem::path const& path)
        {
            DWORD ignored{};
            const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
            if (!size) return std::nullopt;
            std::vector<std::byte> data(size);
            if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return std::nullopt;
            VS_FIXEDFILEINFO* info{};
            UINT infoSize{};
            if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &infoSize) || !info ||
                infoSize < sizeof(VS_FIXEDFILEINFO)) return std::nullopt;
            return std::array<std::uint16_t, 4>{HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
                HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS)};
        }

        std::vector<std::byte> ToUtf8(std::wstring_view text)
        {
            if (text.empty()) return {};
            const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            if (length <= 0) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
            std::vector<std::byte> output(static_cast<std::size_t>(length));
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                reinterpret_cast<char*>(output.data()), length, nullptr, nullptr)) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
            return output;
        }

        std::wstring FromUtf8(std::span<std::byte const> bytes)
        {
            if (bytes.empty()) return {};
            const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<char const*>(bytes.data()),
                static_cast<int>(bytes.size()), nullptr, 0);
            if (length <= 0) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
            std::wstring output(static_cast<std::size_t>(length), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<char const*>(bytes.data()),
                static_cast<int>(bytes.size()), output.data(), length)) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
            return output;
        }

        std::vector<Operation> ReadJournal(std::filesystem::path const& root)
        {
            const auto path = RecoveryPath(root);
            RequirePlainPath(path);
            const auto size = std::filesystem::file_size(path);
            if (size == 0 || size > IndexLimit) throw std::invalid_argument("Invalid update recovery journal size");
            std::ifstream input(path, std::ios::binary);
            std::vector<std::byte> bytes(static_cast<std::size_t>(size));
            if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
                throw std::runtime_error("Could not read update recovery journal");
            const auto object = winrt::Windows::Data::Json::JsonObject::Parse(FromUtf8(bytes));
            const auto operations = object.GetNamedArray(L"operations");
            if (operations.Size() == 0 || operations.Size() > 5000) throw std::invalid_argument("Invalid recovery operation count");
            std::vector<Operation> result;
            result.reserve(operations.Size());
            for (auto const& value : operations)
            {
                const auto item = value.GetObject();
                Operation operation{item.GetNamedString(L"path").c_str(), item.GetNamedBoolean(L"present", false)};
                if (!IsManagedPath(operation.Path)) throw std::invalid_argument("Unsafe path in update recovery journal");
                result.push_back(std::move(operation));
            }
            return result;
        }

        std::vector<std::wstring> ReadInstalledInventory(std::filesystem::path const& root)
        {
            const auto path = FilePath(root, InventoryName);
            std::error_code error;
            if (!std::filesystem::exists(path, error)) return {};
            if (error || std::filesystem::file_size(path, error) > 512 * 1024 || error)
                throw std::invalid_argument("Invalid installed update inventory size");
            std::ifstream input(path, std::ios::binary);
            const auto size = std::filesystem::file_size(path);
            std::vector<std::byte> bytes(static_cast<std::size_t>(size));
            if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
                throw std::runtime_error("Could not read installed update inventory");
            const auto json = winrt::Windows::Data::Json::JsonArray::Parse(FromUtf8(bytes));
            if (json.Size() > 2500) throw std::invalid_argument("Installed update inventory has too many entries");
            std::vector<std::wstring> files;
            std::set<std::wstring, std::less<>> seen;
            for (auto const& value : json)
            {
                std::wstring relativePath(value.GetString());
                if (!IsManagedPath(relativePath)) throw std::invalid_argument("Unsafe path in installed update inventory");
                if (seen.insert(FoldPath(relativePath)).second) files.push_back(std::move(relativePath));
            }
            return files;
        }

        void SaveJournal(std::filesystem::path const& root, std::span<Operation const> operations)
        {
            winrt::Windows::Data::Json::JsonArray array;
            for (auto const& operation : operations)
            {
                winrt::Windows::Data::Json::JsonObject item;
                item.Insert(L"path", winrt::Windows::Data::Json::JsonValue::CreateStringValue(operation.Path));
                item.Insert(L"present", winrt::Windows::Data::Json::JsonValue::CreateBooleanValue(operation.Present));
                array.Append(item);
            }
            winrt::Windows::Data::Json::JsonObject object;
            object.Insert(L"operations", array);
            const auto bytes = ToUtf8(object.Stringify().c_str());
            WriteAtomicFile(RecoveryPath(root), bytes);
        }

        void RemoveTransactionDirectory(std::filesystem::path const& root) noexcept
        {
            try
            {
                const auto directory = TransactionDirectory(root);
                RequirePlainPath(directory);
                std::filesystem::remove_all(directory);
            }
            catch (...) { }
        }
    }

    bool RequiresUpdateRecovery(std::filesystem::path const& installRoot) noexcept
    {
        std::error_code error;
        return std::filesystem::is_regular_file(RecoveryPath(installRoot), error) && !error;
    }

    void RecoverUpdate(std::filesystem::path const& installRoot)
    {
        if (!RequiresUpdateRecovery(installRoot)) return;
        const auto operations = ReadJournal(installRoot);
        std::vector<std::filesystem::path> targets;
        targets.reserve(operations.size());
        for (auto const& operation : operations) targets.push_back(FilePath(installRoot, operation.Path));
        for (std::size_t index = operations.size(); index-- > 0;)
        {
            const auto backup = BackupPath(installRoot, index);
            RequirePlainPath(backup);
            if (std::filesystem::exists(backup))
            {
                std::filesystem::create_directories(targets[index].parent_path());
                if (!MoveFileExW(backup.c_str(), targets[index].c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
            }
            else if (!operations[index].Present) std::filesystem::remove(targets[index]);
        }
        std::filesystem::remove(RecoveryPath(installRoot));
        RemoveTransactionDirectory(installRoot);
    }

    void ApplyVerifiedUpdate(std::filesystem::path const& installRoot, std::filesystem::path const& workspace,
        WindowsRelease const& release, UpdateIndex const& index, UpdateProgressHandler const& progress)
    {
        RequirePlainPath(installRoot);
        const auto releaseVersion = ParseVersion(release.Version);
        const auto installedExe = FilePath(installRoot, L"Osmium.exe");
        const auto installedVersion = ReadFileVersion(installedExe);
        const auto candidateExe = FilePath(workspace / L"files", L"Osmium.exe");
        const auto candidateVersion = ReadFileVersion(candidateExe);
        if (!releaseVersion || !installedVersion || !candidateVersion || *installedVersion >= *releaseVersion ||
            *candidateVersion != *releaseVersion) throw std::invalid_argument("Update executable version is invalid");
        if (RequiresUpdateRecovery(installRoot)) RecoverUpdate(installRoot);
        const auto transaction = TransactionDirectory(installRoot);
        const auto staging = transaction / L"staging";
        const auto backups = transaction / L"backup";
        RequirePlainPath(transaction);
        std::filesystem::create_directories(staging);
        std::filesystem::create_directories(backups);
        std::map<std::wstring, UpdateFile const*, std::less<>> desired;
        for (auto const& file : index.Files) desired.emplace(FoldPath(file.Path), &file);

        const auto invalid = FindInvalidUpdateFiles(installRoot, index.Files);
        std::vector<Operation> operations;
        std::set<std::wstring, std::less<>> operationPaths;
        for (auto const& file : invalid)
        {
            const auto target = FilePath(installRoot, file.Path);
            operations.push_back({file.Path, std::filesystem::exists(target)});
            operationPaths.insert(FoldPath(file.Path));
            const auto source = FilePath(workspace / L"files", file.Path);
            const auto stageTarget = FilePath(staging, file.Path);
            std::filesystem::create_directories(stageTarget.parent_path());
            if (!CopyFileW(source.c_str(), stageTarget.c_str(), FALSE) || !MatchesUpdateFile(stageTarget, file.Size, file.Sha256))
                throw std::invalid_argument("Staged update file failed verification");
        }
        for (auto const& oldPath : ReadInstalledInventory(installRoot))
        {
            const auto folded = FoldPath(oldPath);
            if (desired.contains(folded) || operationPaths.contains(folded)) continue;
            const auto obsolete = FilePath(installRoot, oldPath);
            if (std::filesystem::exists(obsolete)) operations.push_back({oldPath, true});
        }
        if (operations.empty()) return;
        SaveJournal(installRoot, operations);
        try
        {
            if (progress) progress({UpdateStage::Installing, 0, static_cast<std::int64_t>(operations.size())});
            for (std::size_t indexValue = 0; indexValue < operations.size(); ++indexValue)
            {
                const auto& operation = operations[indexValue];
                const auto target = FilePath(installRoot, operation.Path);
                const auto backup = BackupPath(installRoot, indexValue);
                const auto found = desired.find(FoldPath(operation.Path));
                if (found == desired.end())
                {
                    if (!MoveFileExW(target.c_str(), backup.c_str(), MOVEFILE_WRITE_THROUGH))
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                    continue;
                }
                const auto source = FilePath(staging, found->second->Path);
                if (operation.Present)
                {
                    if (!ReplaceFileW(target.c_str(), source.c_str(), backup.c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr))
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                }
                else if (!MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                if (progress) progress({UpdateStage::Installing, static_cast<std::int64_t>(indexValue + 1), static_cast<std::int64_t>(operations.size())});
            }
            const auto failedFiles = FindInvalidUpdateFiles(installRoot, index.Files);
            if (!failedFiles.empty())
            {
                std::vector<Operation> additions;
                for (auto const& file : failedFiles)
                {
                    const auto folded = FoldPath(file.Path);
                    if (!operationPaths.contains(folded))
                    {
                        operationPaths.insert(folded);
                        additions.push_back({file.Path, std::filesystem::exists(FilePath(installRoot, file.Path))});
                    }
                }
                operations.insert(operations.end(), additions.begin(), additions.end());
                if (!additions.empty()) SaveJournal(installRoot, operations);
                if (progress) progress({UpdateStage::Repairing, 0, static_cast<std::int64_t>(failedFiles.size())});
                for (std::size_t fileIndex = 0; fileIndex < failedFiles.size(); ++fileIndex)
                {
                    const auto& file = failedFiles[fileIndex];
                    const auto folded = FoldPath(file.Path);
                    const auto operation = std::ranges::find_if(operations, [&](Operation const& item)
                    {
                        return FoldPath(item.Path) == folded;
                    });
                    if (operation == operations.end()) throw std::logic_error("Missing repair transaction operation");
                    const auto operationIndex = static_cast<std::size_t>(std::distance(operations.begin(), operation));
                    const auto target = FilePath(installRoot, file.Path);
                    const auto backup = BackupPath(installRoot, operationIndex);
                    if (operation->Present && !std::filesystem::exists(backup) && std::filesystem::exists(target) &&
                        !MoveFileExW(target.c_str(), backup.c_str(), MOVEFILE_WRITE_THROUGH))
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());

                    const auto source = FilePath(workspace / L"files", file.Path);
                    GUID id{};
                    if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Could not create repair staging ID");
                    wchar_t suffix[40]{};
                    if (!StringFromGUID2(id, suffix, static_cast<int>(std::size(suffix)))) throw std::runtime_error("Could not format repair staging ID");
                    auto temporary = target;
                    temporary += L"." + std::wstring(suffix).substr(1, 36) + L".repair";
                    if (!CopyFileW(source.c_str(), temporary.c_str(), TRUE))
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                    if (!MatchesUpdateFile(temporary, file.Size, file.Sha256))
                    {
                        DeleteFileW(temporary.c_str());
                        throw std::invalid_argument("Repair source failed verification");
                    }
                    if (std::filesystem::exists(target))
                    {
                        if (!ReplaceFileW(target.c_str(), temporary.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr))
                        {
                            DeleteFileW(temporary.c_str());
                            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                        }
                    }
                    else if (!MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
                    {
                        DeleteFileW(temporary.c_str());
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                    }
                    if (progress) progress({UpdateStage::Repairing, static_cast<std::int64_t>(fileIndex + 1), static_cast<std::int64_t>(failedFiles.size())});
                }
                if (!FindInvalidUpdateFiles(installRoot, index.Files).empty()) throw std::runtime_error("Installed update failed verification");
            }
            std::filesystem::remove(RecoveryPath(installRoot));
            RemoveTransactionDirectory(installRoot);
        }
        catch (...)
        {
            if (RequiresUpdateRecovery(installRoot)) RecoverUpdate(installRoot);
            throw;
        }
    }
}