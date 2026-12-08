module;
#include <time.h>

module Osmium.Core.LoggingService;

import std;

namespace Osmium::Core
{
    LoggingService::LoggingService(std::filesystem::path const& dataDirectory)
        : directory_(dataDirectory / L"logs")
    {
        std::error_code error;
        std::filesystem::create_directories(directory_, error);
        PruneOldLogs();
        const auto unixSeconds = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        filePath_ = directory_ / (L"Osmium-" + std::to_wstring(unixSeconds) + L".log");
        std::lock_guard lock(mutex_);
        OpenWriterLocked();
    }

    LoggingService::~LoggingService()
    {
        std::lock_guard lock(mutex_);
        disposed_ = true;
        if (writer_.is_open()) writer_.close();
    }

    void LoggingService::OpenWriterLocked()
    {
        std::error_code error;
        std::filesystem::create_directories(directory_, error);
        writer_.open(filePath_, std::ios::out | std::ios::trunc);
    }

    void LoggingService::Info(std::string const& message) { Write("INFO", message); }
    void LoggingService::Warn(std::string const& message) { Write("WARN", message); }
    void LoggingService::Error(std::string const& message) { Write("ERROR", message); }
    void LoggingService::RawNative(std::string const& message) { Write("NATIVE", message); }

    std::vector<std::string> LoggingService::RecentLines() const
    {
        std::lock_guard lock(mutex_);
        return recentLines_;
    }

    std::pair<int, std::uintmax_t> LoggingService::StorageStats()
    {
        std::lock_guard lock(mutex_);
        if (writer_.is_open()) writer_.flush();
        int count = 0;
        std::uintmax_t size = 0;
        std::error_code error;
        if (!std::filesystem::exists(directory_, error)) return {0, 0};
        for (std::filesystem::recursive_directory_iterator item(directory_, error), end;
            !error && item != end; item.increment(error))
        {
            if (!item->is_regular_file(error)) continue;
            size += item->file_size(error);
            if (!error) ++count;
        }
        return {count, size};
    }

    std::pair<int, std::uintmax_t> LoggingService::ClearLogs()
    {
        std::lock_guard lock(mutex_);
        if (disposed_) return {0, 0};
        if (writer_.is_open()) writer_.close();
        int deleted = 0;
        std::uintmax_t freed = 0;
        std::error_code error;
        if (std::filesystem::exists(directory_, error))
        {
            for (std::filesystem::recursive_directory_iterator item(directory_, error), end;
                !error && item != end; item.increment(error))
            {
                if (!item->is_regular_file(error)) continue;
                const auto bytes = item->file_size(error);
                if (error) { error.clear(); continue; }
                if (std::filesystem::remove(item->path(), error)) { ++deleted; freed += bytes; }
                error.clear();
            }
            std::vector<std::filesystem::path> directories;
            for (std::filesystem::recursive_directory_iterator item(directory_, error), end;
                !error && item != end; item.increment(error))
                if (item->is_directory(error)) directories.push_back(item->path());
            std::sort(directories.begin(), directories.end(), [](auto const& left, auto const& right)
                { return left.native().size() > right.native().size(); });
            for (auto const& path : directories) std::filesystem::remove(path, error);
        }
        recentLines_.clear();
        OpenWriterLocked();
        return {deleted, freed};
    }

    void LoggingService::Write(char const* level, std::string const& message)
    {
        const auto now = std::chrono::system_clock::now();
        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
        const std::time_t time = std::chrono::system_clock::to_time_t(now);
        std::tm local{};
        localtime_s(&local, &time);
        std::ostringstream line;
        line << std::put_time(&local, "%H:%M:%S") << '.' << std::setw(3) << std::setfill('0')
            << milliseconds.count() << " [" << level << "] " << message;
        const auto value = line.str();
        std::lock_guard lock(mutex_);
        recentLines_.push_back(value);
        if (recentLines_.size() > 300) recentLines_.erase(recentLines_.begin(), recentLines_.begin() +
            static_cast<std::ptrdiff_t>(recentLines_.size() - 300));
        if (!disposed_ && writer_.is_open()) writer_ << value << '\n' << std::flush;
    }

    void LoggingService::PruneOldLogs()
    {
        std::error_code error;
        std::vector<std::filesystem::directory_entry> files;
        for (std::filesystem::directory_iterator item(directory_, error), end;
            !error && item != end; item.increment(error))
        {
            if (item->is_regular_file(error) && item->path().filename().native().starts_with(L"Osmium-") &&
                item->path().extension() == L".log") files.push_back(*item);
        }
        std::sort(files.begin(), files.end(), [](auto const& left, auto const& right)
            { return left.last_write_time() > right.last_write_time(); });
        for (std::size_t i = 9; i < files.size(); ++i) std::filesystem::remove(files[i].path(), error);
    }
}
