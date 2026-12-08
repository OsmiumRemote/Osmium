export module Osmium.Core.FileWorkspaceQueue;

import std;

export namespace Osmium::Core
{
    enum class FileJobState { Queued, Transferring, Completed, Failed, Cancelled };

    struct FileJobInput final
    {
        bool Upload{};
        std::wstring Name, Source, Target, DisplayTarget;
        std::int64_t Size{};
        std::wstring SessionId{};
    };

    struct FileJobSnapshot final
    {
        std::int64_t Id{}, Batch{};
        std::wstring Name;
        bool Upload{};
        std::wstring Source, Destination;
        std::int64_t Size{}, Bytes{};
        FileJobState State{FileJobState::Queued};
        double Speed{};
        std::optional<std::wstring> Error;
        bool CancellationRequested{};
        std::wstring SessionId;
        bool Active() const noexcept { return State == FileJobState::Transferring || State == FileJobState::Queued; }
    };

    class FileWorkspaceQueue final
    {
    public:
        using Transfer = std::function<std::wstring(FileJobInput const&, std::function<void(std::int64_t)> const&,
            std::function<void(std::wstring)> const&, std::stop_token)>;
        static constexpr int MaxParallelFiles = 8;

        explicit FileWorkspaceQueue(Transfer transfer, int initialParallelism = 4);
        ~FileWorkspaceQueue();
        FileWorkspaceQueue(FileWorkspaceQueue const&) = delete;
        FileWorkspaceQueue& operator=(FileWorkspaceQueue const&) = delete;

        void SetParallelism(int value);
        void Enqueue(std::span<FileJobInput const> files);
        std::vector<FileJobSnapshot> Snapshot();
        void Cancel();
        void Cancel(std::int64_t id);
        void ClearFinished();
        void Shutdown() noexcept;

    private:
        struct Job;
        void Worker(std::stop_token token);
        Transfer transfer_;
        mutable std::mutex mutex_;
        std::condition_variable_any changed_;
        std::vector<std::shared_ptr<Job>> jobs_;
        std::deque<std::shared_ptr<Job>> pending_;
        std::vector<std::jthread> workers_;
        int parallelism_{};
        int running_{};
        std::int64_t nextId_{};
        std::int64_t batch_{};
        bool closed_{};
    };
}
