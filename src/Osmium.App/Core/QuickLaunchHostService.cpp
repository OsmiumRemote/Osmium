module;
#include <windows.h>
#include <tlhelp32.h>

module Osmium.Core.QuickLaunchHostService;

import std;
import winrt_base;
import Osmium.Core.QuickLaunchLocalCatalog;
import Osmium.Core.AccountModels;
import Osmium.Core.DeviceIdentity;

namespace Osmium::Core
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        struct HandleCloser
        {
            void operator()(void* handle) const noexcept
            {
                if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
            }
        };
        using Handle = std::unique_ptr<void, HandleCloser>;

        bool EqualOrdinal(std::wstring_view a, std::wstring_view b) noexcept
        {
            if (a.empty() || b.empty() || a.size() != b.size() || a.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return false;
            return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
        }

        bool Alive(Handle const& process) noexcept
        {
            return process && WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT;
        }

        Handle OpenTrackedProcess(DWORD pid) noexcept
        {
            return Handle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
        }

        std::wstring ProcessPath(DWORD pid)
        {
            auto process = OpenTrackedProcess(pid);
            if (!process) return {};
            std::wstring path(32768, L'\0');
            DWORD size = static_cast<DWORD>(path.size());
            if (!QueryFullProcessImageNameW(process.get(), 0, path.data(), &size)) return {};
            path.resize(size);
            return path;
        }

        std::vector<std::pair<DWORD, DWORD>> ProcessParents()
        {
            std::vector<std::pair<DWORD, DWORD>> result;
            Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
            if (!snapshot || snapshot.get() == INVALID_HANDLE_VALUE) return result;
            PROCESSENTRY32W entry{};
            entry.dwSize = sizeof(entry);
            if (Process32FirstW(snapshot.get(), &entry))
            {
                do { result.emplace_back(entry.th32ProcessID, entry.th32ParentProcessID); }
                while (Process32NextW(snapshot.get(), &entry));
            }
            return result;
        }

        struct WindowSearch
        {
            std::map<DWORD, Handle> const* processes;
            HWND result{};
        };

        BOOL CALLBACK FindWindowForProcess(HWND window, LPARAM context)
        {
            auto& search = *reinterpret_cast<WindowSearch*>(context);
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            const auto process = search.processes->find(pid);
            if (process == search.processes->end() || !Alive(process->second) || !IsWindowVisible(window) ||
                GetWindow(window, GW_OWNER) || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return TRUE;
            RECT bounds{};
            if (!GetWindowRect(window, &bounds) || bounds.right - bounds.left < 32 || bounds.bottom - bounds.top < 32) return TRUE;
            search.result = window;
            return FALSE;
        }
    }

    struct QuickLaunchHostService::Impl final
    {
        enum class Kind { Browse, Validate, Start, Cancel };

        struct Policy
        {
            std::wstring UserId, LocalDeviceId;
            bool AllowQuickLaunch{}, AllowRemote{};
            std::uint64_t Generation{};
        };

        struct Request
        {
            Kind Type{};
            std::wstring Id, Requester, UserId, Path, Name;
        };

        struct Launch
        {
            Request Original;
            std::wstring ExePath;
            std::map<DWORD, Handle> Processes;
            std::uint64_t PolicyGeneration{};
            Clock::time_point Started{Clock::now()}, ReadyAt{};
            bool Ready{};
            std::optional<std::wstring> HostSessionId;
            Clock::time_point NextPoll{};
            int PromoteAttempts{}, DeadTicks{};
        };

        Impl(SignalingClient& signaling, RemoteSessionCoordinator& coordinator, LoggingService& logging)
            : signaling_(signaling), coordinator_(coordinator), logging_(logging)
        {
            worker_ = std::jthread([this](std::stop_token stop)
            {
                try
                {
                    winrt::init_apartment(winrt::apartment_type::multi_threaded);
                    Run(stop);
                    winrt::uninit_apartment();
                }
                catch (...) {}
            });
        }

        ~Impl() { Stop(); }

        void Stop() noexcept
        {
            worker_.request_stop();
            changed_.notify_all();
            if (worker_.joinable()) worker_.join();
        }

        bool HasActiveSessionGuard() const
        {
            std::scoped_lock lock(mutex_);
            return launchGuardActive_;
        }

        void ClearLaunch()
        {
            launch_.reset();
            std::scoped_lock lock(mutex_);
            launchGuardActive_ = false;
        }

        void SetLaunch(Launch launch)
        {
            launch_ = std::move(launch);
            std::scoped_lock lock(mutex_);
            launchGuardActive_ = true;
        }

        Policy ReadPolicy() const
        {
            std::scoped_lock lock(mutex_);
            return policy_;
        }

        void UpdatePolicy(std::wstring userId, std::wstring localDeviceId, bool allowQuickLaunch, bool allowRemote)
        {
            {
                std::scoped_lock lock(mutex_);
                if (policy_.UserId == userId && policy_.LocalDeviceId == localDeviceId &&
                    policy_.AllowQuickLaunch == allowQuickLaunch && policy_.AllowRemote == allowRemote) return;
                policy_ = {std::move(userId), std::move(localDeviceId), allowQuickLaunch, allowRemote, policy_.Generation + 1};
            }
            changed_.notify_all();
        }

        void HandleMessage(winrt::Windows::Data::Json::JsonObject const& message)
        {
            const auto kind = message.GetNamedString(L"type", L"");
            Request request;
            if (kind == L"quick_launch_browse_req") request.Type = Kind::Browse;
            else if (kind == L"quick_launch_validate_req") request.Type = Kind::Validate;
            else if (kind == L"quick_launch_start_req") request.Type = Kind::Start;
            else if (kind == L"quick_launch_cancel") request.Type = Kind::Cancel;
            else return;
            request.Id = message.GetNamedString(L"requestId", L"");
            request.Requester = DeviceIdentity::NormalizeDeviceId(message.GetNamedString(L"requesterDeviceId", L""));
            request.UserId = message.GetNamedString(L"requesterUserId", L"");
            request.Path = message.GetNamedString(request.Type == Kind::Start ? L"exePath" : L"path", L"");
            request.Name = message.GetNamedString(L"appName", L"");
            if (request.Id.empty() || request.Id.size() > 128 || request.Requester.empty() || request.Path.size() > 32767) return;

            bool accepted{};
            {
                std::scoped_lock lock(mutex_);
                if (request.Type == Kind::Cancel)
                {
                    std::erase_if(queue_, [&request](Request const& pending)
                    {
                        return pending.Type == Kind::Start && pending.Id == request.Id && pending.Requester == request.Requester;
                    });
                    if (queue_.size() < 64)
                    {
                        queue_.push_front(std::move(request));
                        accepted = true;
                    }
                }
                else if (queue_.size() < 64)
                {
                    queue_.push_back(std::move(request));
                    accepted = true;
                }
            }
            if (accepted) changed_.notify_all();
            else Fail(request, ReadPolicy(), OsmiumErrorCode::ConcurrentOperation, L"HOST_BUSY");
        }

        void Fail(Request const& request, Policy const& policy, int code, std::wstring_view reason)
        {
            if (request.Type == Kind::Browse)
            {
                QuickLaunchBrowseResult result;
                result.RequestId = request.Id;
                result.HostDeviceId = policy.LocalDeviceId;
                result.Code = code;
                result.Reason = reason;
                signaling_.SendQuickLaunchBrowseResponse(request.Requester, result);
            }
            else if (request.Type == Kind::Validate)
            {
                QuickLaunchValidateResult result;
                result.RequestId = request.Id;
                result.HostDeviceId = policy.LocalDeviceId;
                result.Code = code;
                result.Reason = reason;
                signaling_.SendQuickLaunchValidateResponse(request.Requester, result);
            }
            else if (request.Type == Kind::Start)
                Respond(request, policy, L"failed", false, code, reason, 0);
        }

        void Respond(Request const& request, Policy const& policy, std::wstring_view status, bool ok,
            int code, std::wstring_view reason, DWORD processId)
        {
            QuickLaunchStartResponse response;
            response.RequestId = request.Id;
            response.HostDeviceId = policy.LocalDeviceId;
            response.Status = status;
            response.Ok = ok;
            response.Code = code;
            response.Reason = reason;
            response.ProcessId = processId;
            signaling_.SendQuickLaunchStartResponse(request.Requester, response);
        }

        void Run(std::stop_token stop)
        {
            while (!stop.stop_requested())
            {
                std::optional<Request> request;
                {
                    std::unique_lock lock(mutex_);
                    changed_.wait_for(lock, stop, std::chrono::milliseconds(120), [this] { return !queue_.empty(); });
                    if (stop.stop_requested()) break;
                    if (!queue_.empty())
                    {
                        request = std::move(queue_.front());
                        queue_.pop_front();
                    }
                }
                try
                {
                    if (request) Process(*request);
                    TickLaunch();
                }
                catch (std::exception const& error)
                {
                    try { logging_.Warn(std::string("Quick launch: ") + error.what()); } catch (...) {}
                    if (request) try { Fail(*request, ReadPolicy(), OsmiumErrorCode::InternalError, L"LAUNCH_ERROR"); } catch (...) {}
                }
                catch (...) {}
            }
            ClearLaunch();
        }

        void Process(Request const& request)
        {
            const auto policy = ReadPolicy();
            if (request.Type == Kind::Cancel)
            {
                // Cancellation belongs to the same authenticated requester and request ID.
                if (launch_ && launch_->Original.Id == request.Id && launch_->Original.Requester == request.Requester &&
                    !launch_->HostSessionId)
                    ClearLaunch();
                return;
            }
            if (!EqualOrdinal(request.UserId, policy.UserId))
            {
                Fail(request, policy, OsmiumErrorCode::Forbidden, L"FORBIDDEN");
                return;
            }
            if (!policy.AllowQuickLaunch)
            {
                Fail(request, policy, OsmiumErrorCode::QuickLaunchDisabled, L"QUICK_LAUNCH_DISABLED");
                return;
            }
            if (request.Type == Kind::Browse)
            {
                auto result = BrowseLocalDirectory(request.Path);
                result.RequestId = request.Id;
                result.HostDeviceId = policy.LocalDeviceId;
                signaling_.SendQuickLaunchBrowseResponse(request.Requester, result);
                return;
            }
            if (request.Type == Kind::Validate)
            {
                auto result = ValidateLocalExecutablePath(request.Path);
                result.RequestId = request.Id;
                result.HostDeviceId = policy.LocalDeviceId;
                signaling_.SendQuickLaunchValidateResponse(request.Requester, result);
                return;
            }
            if (!policy.AllowRemote)
            {
                Fail(request, policy, OsmiumErrorCode::RemoteDisabled, L"REMOTE_DISABLED");
                return;
            }
            if (launch_ || coordinator_.HasActiveSessions())
            {
                Fail(request, policy, OsmiumErrorCode::ConcurrentOperation, L"HOST_BUSY");
                return;
            }
            // A duplicate start must never create a second process.
            const auto key = request.Requester + L":" + request.Id;
            if (seenStarts_.contains(key)) return;
            if (seenStarts_.size() >= 128) seenStarts_.erase(seenStarts_.begin());
            seenStarts_.insert(key);
            const auto validated = ValidateLocalExecutablePath(request.Path);
            if (!validated.Ok || validated.NeedsExeSelection || validated.ResolvedExePath.empty())
            {
                Fail(request, policy, OsmiumErrorCode::QuickLaunchNotFound, L"BINARY_NOT_FOUND");
                return;
            }
            if (ReadPolicy().Generation != policy.Generation) return;
            Respond(request, policy, L"launching", true, OsmiumErrorCode::Ok, L"", 0);
            void* process{};
            std::uint32_t pid{};
            std::wstring error;
            if (!LaunchLocalExecutable(validated.ResolvedExePath, &process, &pid, &error))
            {
                Fail(request, policy, OsmiumErrorCode::InternalError, error.empty() ? L"PROCESS_START_FAILED" : error);
                return;
            }
            Handle owned(process);
            Launch launch;
            launch.Original = request;
            launch.ExePath = validated.ResolvedExePath;
            launch.PolicyGeneration = policy.Generation;
            if (pid && owned) launch.Processes.emplace(pid, std::move(owned));
            // Single-instance applications may activate an existing process rather than return a new handle.
            for (auto const& [candidate, parent] : ProcessParents())
            {
                if (launch.Processes.contains(candidate) || !EqualOrdinal(ProcessPath(candidate), launch.ExePath)) continue;
                if (auto handle = OpenTrackedProcess(candidate)) launch.Processes.emplace(candidate, std::move(handle));
            }
            SetLaunch(std::move(launch));
        }

        void TickLaunch()
        {
            if (!launch_) return;
            auto& launch = *launch_;
            const auto policy = ReadPolicy();
            if (launch.PolicyGeneration != policy.Generation || !policy.AllowQuickLaunch || !policy.AllowRemote)
            {
                ClearLaunch();
                return;
            }

            const auto now = Clock::now();
            if (now < launch.NextPoll) return;
            launch.NextPoll = now + (launch.Ready ? std::chrono::milliseconds(500) : std::chrono::milliseconds(120));

            // Track descendants through handles, preventing PID reuse from keeping the guard alive.
            auto parents = ProcessParents();
            bool added{};
            do
            {
                added = false;
                for (auto const& [pid, parent] : parents)
                {
                    if (launch.Processes.contains(pid)) continue;
                    auto it = launch.Processes.find(parent);
                    if (it == launch.Processes.end() || !Alive(it->second)) continue;
                    if (auto handle = OpenTrackedProcess(pid))
                    {
                        launch.Processes.emplace(pid, std::move(handle));
                        added = true;
                    }
                }
            } while (added);
            if (!launch.Ready)
            {
                const auto foreground = GetForegroundWindow();
                DWORD pid{};
                if (foreground && IsWindowVisible(foreground) && !IsIconic(foreground))
                    GetWindowThreadProcessId(foreground, &pid);
                if (pid && !launch.Processes.contains(pid) && EqualOrdinal(ProcessPath(pid), launch.ExePath))
                    if (auto handle = OpenTrackedProcess(pid)) launch.Processes.emplace(pid, std::move(handle));
                if (pid && launch.Processes.contains(pid) && Alive(launch.Processes.at(pid)))
                {
                    launch.Ready = true;
                    launch.ReadyAt = now;
                    Respond(launch.Original, policy, L"ready", true, OsmiumErrorCode::Ok, L"", pid);
                    return;
                }
                if (launch.PromoteAttempts < 12)
                {
                    WindowSearch search{&launch.Processes};
                    EnumWindows(&FindWindowForProcess, reinterpret_cast<LPARAM>(&search));
                    if (search.result)
                    {
                        ++launch.PromoteAttempts;
                        if (IsIconic(search.result)) ShowWindow(search.result, SW_RESTORE);
                        SetForegroundWindow(search.result);
                    }
                }
                if (now - launch.Started > std::chrono::seconds(35))
                {
                    Fail(launch.Original, policy, OsmiumErrorCode::InternalError, L"FOREGROUND_TIMEOUT");
                    ClearLaunch();
                }
                return;
            }

            const auto activeSession = coordinator_.HostSessionIdForDevice(launch.Original.Requester);
            if (launch.HostSessionId && launch.HostSessionId != activeSession)
            {
                ClearLaunch();
                return;
            }
            if (activeSession) launch.HostSessionId = activeSession;
            else if (now - launch.ReadyAt > std::chrono::seconds(60))
            {
                ClearLaunch();
                return;
            }
            if (std::ranges::any_of(launch.Processes, [](auto const& entry) { return Alive(entry.second); }))
                launch.DeadTicks = 0;
            else if (++launch.DeadTicks >= 2)
            {
                auto sessionId = launch.HostSessionId;
                ClearLaunch();
                if (sessionId) coordinator_.StopHostSessionById(*sessionId);
            }
        }

        SignalingClient& signaling_;
        RemoteSessionCoordinator& coordinator_;
        LoggingService& logging_;
        mutable std::mutex mutex_;
        std::condition_variable_any changed_;
        Policy policy_;
        std::deque<Request> queue_;
        std::optional<Launch> launch_; // worker-owned
        bool launchGuardActive_{}; // read by the UI through mutex_
        std::set<std::wstring> seenStarts_;
        std::jthread worker_;
    };

    QuickLaunchHostService::QuickLaunchHostService(SignalingClient& signaling, RemoteSessionCoordinator& coordinator,
        LoggingService& logging) : impl_(std::make_unique<Impl>(signaling, coordinator, logging)) {}
    QuickLaunchHostService::~QuickLaunchHostService() = default;
    void QuickLaunchHostService::UpdatePolicy(std::wstring userId, std::wstring localDeviceId, bool allowQuickLaunch, bool allowRemote)
    {
        impl_->UpdatePolicy(std::move(userId), std::move(localDeviceId), allowQuickLaunch, allowRemote);
    }
    void QuickLaunchHostService::HandleMessage(winrt::Windows::Data::Json::JsonObject const& message)
    {
        impl_->HandleMessage(message);
    }
    bool QuickLaunchHostService::HasActiveSessionGuard() const
    {
        return impl_->HasActiveSessionGuard();
    }
    void QuickLaunchHostService::Stop() noexcept { impl_->Stop(); }
}
