module;

#include <windows.h>

module Osmium.Core.FileWorkspaceQueue;

import std;
import winrt_base;
import Osmium.Core.FileWorkspacePaths;

namespace Osmium::Core
{
    struct FileWorkspaceQueue::Job final
    {
        std::int64_t Id{}, Batch{};
        FileJobInput Input;
        std::atomic<std::int64_t> Bytes{};
        std::wstring Destination;
        FileJobState State{FileJobState::Queued};
        std::optional<std::wstring> Error;
        std::stop_source Cancellation;
        std::int64_t LastBytes{};
        std::chrono::steady_clock::time_point LastSample{std::chrono::steady_clock::now()};
        double Speed{};
    };

    FileWorkspaceQueue::FileWorkspaceQueue(Transfer transfer, int initialParallelism)
        : transfer_(std::move(transfer)), parallelism_(std::clamp(initialParallelism, 1, MaxParallelFiles))
    {
        if (!transfer_) throw std::invalid_argument("FileWorkspaceQueue needs a transfer callback");
        workers_.reserve(MaxParallelFiles);
        for (int index = 0; index < MaxParallelFiles; ++index) workers_.emplace_back([this](std::stop_token stop) { Worker(stop); });
    }

    FileWorkspaceQueue::~FileWorkspaceQueue() { Shutdown(); }

    void FileWorkspaceQueue::SetParallelism(int value)
    {
        {
            std::scoped_lock lock(mutex_);
            parallelism_ = std::clamp(value, 1, MaxParallelFiles);
        }
        changed_.notify_all();
    }

    void FileWorkspaceQueue::Enqueue(std::span<FileJobInput const> files)
    {
        std::scoped_lock lock(mutex_);
        if (closed_) return;
        const bool hasActive = std::ranges::any_of(jobs_, [](auto const& job) { return job->State == FileJobState::Queued || job->State == FileJobState::Transferring; });
        if (!hasActive) ++batch_;
        for (auto const& input : files)
        {
            auto job = std::make_shared<Job>();
            job->Id = ++nextId_;
            job->Batch = batch_;
            job->Input = input;
            job->Destination = input.DisplayTarget;
            jobs_.push_back(job);
            pending_.push_back(std::move(job));
        }
        changed_.notify_all();
    }

    std::vector<FileJobSnapshot> FileWorkspaceQueue::Snapshot()
    {
        std::scoped_lock lock(mutex_);
        std::vector<FileJobSnapshot> result;
        result.reserve(jobs_.size());
        const auto now = std::chrono::steady_clock::now();
        for (auto const& job : jobs_)
        {
            const auto bytes = job->Bytes.load(std::memory_order_relaxed);
            const auto elapsed = std::chrono::duration<double>(now - job->LastSample).count();
            if (job->State == FileJobState::Transferring && elapsed >= 0.3)
            {
                const double instant = std::max<std::int64_t>(0, bytes - job->LastBytes) / elapsed;
                const double weight = 1.0 - std::exp(-elapsed / 1.4);
                job->Speed += (instant - job->Speed) * weight;
                job->LastBytes = bytes;
                job->LastSample = now;
            }
            result.push_back({job->Id, job->Batch, job->Input.Name, job->Input.Upload, job->Input.Source,
                job->Destination, job->Input.Size, bytes, job->State, job->Speed, job->Error, job->Cancellation.stop_requested(), job->Input.SessionId});
        }
        return result;
    }

    void FileWorkspaceQueue::Cancel()
    {
        std::vector<std::stop_source> running;
        {
            std::scoped_lock lock(mutex_);
            for (auto const& job : jobs_)
            {
                if (job->State == FileJobState::Queued) job->State = FileJobState::Cancelled;
                else if (job->State == FileJobState::Transferring) running.push_back(job->Cancellation);
            }
            pending_.clear();
        }
        for (auto& cancellation : running) cancellation.request_stop();
        changed_.notify_all();
    }

    void FileWorkspaceQueue::Cancel(std::int64_t id)
    {
        std::optional<std::stop_source> running;
        {
            std::scoped_lock lock(mutex_);
            const auto found = std::ranges::find_if(jobs_, [id](auto const& job) { return job->Id == id; });
            if (found == jobs_.end()) return;
            auto const& job = *found;
            if (job->State == FileJobState::Queued)
            {
                job->State = FileJobState::Cancelled;
                std::erase(pending_, job);
            }
            else if (job->State == FileJobState::Transferring) running = job->Cancellation;
        }
        if (running) running->request_stop();
        changed_.notify_all();
    }

    void FileWorkspaceQueue::ClearFinished()
    {
        std::scoped_lock lock(mutex_);
        std::erase_if(jobs_, [](auto const& job)
        {
            return job->State == FileJobState::Completed || job->State == FileJobState::Failed || job->State == FileJobState::Cancelled;
        });
    }

    void FileWorkspaceQueue::Shutdown() noexcept
    {
        {
            std::scoped_lock lock(mutex_);
            if (closed_) return;
            closed_ = true;
            for (auto const& job : jobs_) job->Cancellation.request_stop();
        }
        changed_.notify_all();
        for (auto& worker : workers_) worker.request_stop();
        workers_.clear();
    }

    void FileWorkspaceQueue::Worker(std::stop_token token)
    {
        while (!token.stop_requested())
        {
            std::shared_ptr<Job> job;
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock, token, [this]
                {
                    return closed_ || (running_ < parallelism_ && !pending_.empty());
                });
                if (closed_ || token.stop_requested()) return;
                while (!pending_.empty())
                {
                    auto candidate = std::move(pending_.front());
                    pending_.pop_front();
                    if (candidate->State != FileJobState::Queued) continue;
                    job = std::move(candidate);
                    break;
                }
                if (!job) continue;
                job->State = FileJobState::Transferring;
                job->LastSample = std::chrono::steady_clock::now();
                ++running_;
            }

            FileJobState finalState{FileJobState::Completed};
            std::optional<std::wstring> error;
            try
            {
                const auto progress = [job](std::int64_t bytes) { job->Bytes.store(bytes, std::memory_order_relaxed); };
                const auto destination = [this, job](std::wstring value)
                {
                    std::scoped_lock lock(mutex_);
                    job->Destination = std::move(value);
                };
                auto finalPath = transfer_(job->Input, progress, destination, job->Cancellation.get_token());
                destination(std::move(finalPath));
                progress(job->Input.Size);
            }
            catch (std::exception const& exception)
            {
                if (job->Cancellation.stop_requested()) finalState = FileJobState::Cancelled;
                else
                {
                    finalState = FileJobState::Failed;
                    if (auto fileError = dynamic_cast<FileWorkspaceException const*>(&exception)) error = winrt::to_hstring(fileError->Code).c_str();
                    else error = winrt::to_hstring(exception.what()).c_str();
                }
            }
            catch (...)
            {
                finalState = job->Cancellation.stop_requested() ? FileJobState::Cancelled : FileJobState::Failed;
            }
            {
                std::scoped_lock lock(mutex_);
                job->State = finalState;
                job->Speed = 0;
                job->Error = std::move(error);
                --running_;
            }
            changed_.notify_all();
        }
    }
}
