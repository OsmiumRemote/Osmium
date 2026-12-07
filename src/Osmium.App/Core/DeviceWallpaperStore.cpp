module;

#include <windows.h>

module Osmium.Core.DeviceWallpaperStore;
import std;
import Osmium.Core.LoggingService;

namespace Osmium::Core
{
    DeviceWallpaperStore::DeviceWallpaperStore(std::filesystem::path const& dataDirectory, LoggingService* logging)
        : directory_(dataDirectory / L"device_wallpapers"), logging_(logging)
    {
    }

    std::filesystem::path DeviceWallpaperStore::DirectoryPath() const { return directory_; }

    std::wstring DeviceWallpaperStore::NormalizeKey(std::wstring_view deviceId)
    {
        std::wstring normalized;
        normalized.reserve(deviceId.size());
        for (wchar_t value : deviceId)
        {
            if (value >= L'0' && value <= L'9') normalized.push_back(value);
        }
        return normalized;
    }

    std::wstring DeviceWallpaperStore::ExtractDeviceKey(std::wstring_view fileName)
    {
        const auto separator = fileName.find(L'_');
        if (separator == std::wstring_view::npos || separator == 0) return {};
        return NormalizeKey(fileName.substr(0, separator));
    }

    std::wstring DeviceWallpaperStore::DetectImageExtension(std::span<std::uint8_t const> bytes)
    {
        if (bytes.size() >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff) return L"jpg";
        constexpr std::array<std::uint8_t, 8> png{0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
        if (bytes.size() >= png.size() && std::equal(png.begin(), png.end(), bytes.begin())) return L"png";
        if (bytes.size() >= 12 && bytes[0] == 'R' && bytes[1] == 'I' && bytes[2] == 'F' && bytes[3] == 'F' &&
            bytes[8] == 'W' && bytes[9] == 'E' && bytes[10] == 'B' && bytes[11] == 'P') return L"webp";
        return {};
    }

    void DeviceWallpaperStore::EnsureLoaded()
    {
        std::lock_guard lock(mutex_);
        if (loaded_) return;
        std::error_code error;
        if (std::filesystem::exists(directory_, error))
        {
            struct Candidate { std::filesystem::path path; std::filesystem::file_time_type modified; };
            std::map<std::wstring, Candidate, std::less<>> latest;
            for (std::filesystem::directory_iterator item(directory_, error), end; !error && item != end; item.increment(error))
            {
                const auto path = item->path();
                if (path.extension() == L".tmp")
                {
                    std::filesystem::remove(path, error);
                    error.clear();
                    continue;
                }
                const auto id = ExtractDeviceKey(path.filename().native());
                const auto extension = path.extension().native();
                if (id.empty() || (extension != L".jpg" && extension != L".jpeg" && extension != L".png" && extension != L".webp")) continue;
                const auto size = item->file_size(error);
                if (error || size == 0 || size > MaxWallpaperBytes) { error.clear(); continue; }
                const auto modified = item->last_write_time(error);
                if (error) { error.clear(); continue; }
                auto existing = latest.find(id);
                if (existing == latest.end()) latest.emplace(id, Candidate{path, modified});
                else if (modified > existing->second.modified || (modified == existing->second.modified &&
                    path.filename().native() > existing->second.path.filename().native()))
                {
                    std::filesystem::remove(existing->second.path, error);
                    error.clear();
                    existing->second = {path, modified};
                }
                else
                {
                    std::filesystem::remove(path, error);
                    error.clear();
                }
            }
            for (auto const& [id, candidate] : latest) paths_.emplace(id, candidate.path);
        }
        loaded_ = true;
    }

    std::filesystem::path DeviceWallpaperStore::GetWallpaperPath(std::wstring_view deviceId)
    {
        const auto id = NormalizeKey(deviceId);
        if (id.empty()) return {};
        EnsureLoaded();
        std::lock_guard lock(mutex_);
        auto found = paths_.find(id);
        if (found == paths_.end()) return {};
        std::error_code error;
        if (std::filesystem::is_regular_file(found->second, error)) return found->second;
        paths_.erase(found);
        return {};
    }

    bool DeviceWallpaperStore::DeleteOtherDeviceFilesLocked(std::wstring const& id,
        std::filesystem::path const& keepPath)
    {
        std::error_code error;
        if (!std::filesystem::exists(directory_, error)) return false;
        bool deleted = false;
        const auto prefix = id + L"_";
        for (std::filesystem::directory_iterator item(directory_, error), end; !error && item != end; item.increment(error))
        {
            const auto path = item->path();
            if (!keepPath.empty() && path == keepPath) continue;
            const auto name = path.filename().native();
            if (name.size() < prefix.size() || !std::equal(prefix.begin(), prefix.end(), name.begin(),
                [](wchar_t left, wchar_t right) { return std::towlower(left) == std::towlower(right); })) continue;
            deleted |= std::filesystem::remove(path, error);
            error.clear();
        }
        return deleted;
    }

    std::filesystem::path DeviceWallpaperStore::SaveWallpaper(std::wstring_view deviceId,
        std::span<std::uint8_t const> imageBytes)
    {
        const auto id = NormalizeKey(deviceId);
        const auto extension = DetectImageExtension(imageBytes);
        if (id.empty() || imageBytes.empty() || imageBytes.size() > MaxWallpaperBytes || extension.empty()) return {};
        EnsureLoaded();
        std::filesystem::path target;
        {
            std::lock_guard lock(mutex_);
            std::error_code error;
            std::filesystem::create_directories(directory_, error);
            if (error) return {};
            const auto ticks = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            target = directory_ / (id + L"_" + std::to_wstring(ticks) + L"." + extension);
            auto temporary = target;
            temporary += L".tmp";
            {
                std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
                file.write(reinterpret_cast<char const*>(imageBytes.data()), static_cast<std::streamsize>(imageBytes.size()));
                file.flush();
                if (!file) { std::filesystem::remove(temporary, error); return {}; }
            }
            if (!MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                std::filesystem::remove(temporary, error);
                return {};
            }
            DeleteOtherDeviceFilesLocked(id, target);
            paths_[id] = target;
        }
        return target;
    }

    void DeviceWallpaperStore::RemoveWallpaper(std::wstring_view deviceId)
    {
        const auto id = NormalizeKey(deviceId);
        if (id.empty()) return;
        EnsureLoaded();
        std::lock_guard lock(mutex_);
        paths_.erase(id);
        DeleteOtherDeviceFilesLocked(id, {});
    }
}
