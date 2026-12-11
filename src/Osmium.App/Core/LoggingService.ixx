export module Osmium.Core.LoggingService;

import std;

export namespace Osmium::Core
{
    class LoggingService final
    {
    public:
        explicit LoggingService(std::filesystem::path const& dataDirectory);
        ~LoggingService();
        LoggingService(LoggingService const&) = delete;
        LoggingService& operator=(LoggingService const&) = delete;

        void Info(std::string const& message);
        void Warn(std::string const& message);
        void Error(std::string const& message);
        void RawNative(std::string const& message);
        std::vector<std::string> RecentLines() const;
        std::pair<int, std::uintmax_t> StorageStats();
        std::pair<int, std::uintmax_t> ClearLogs();

    private:
        void Write(char const* level, std::string const& message);
        void OpenWriterLocked();
        void PruneOldLogs();

        std::filesystem::path directory_;
        std::filesystem::path filePath_;
        mutable std::mutex mutex_;
        std::ofstream writer_;
        std::vector<std::string> recentLines_;
        bool disposed_{};
    };
}
