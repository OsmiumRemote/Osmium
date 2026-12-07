#include <windows.h>
#include <shellapi.h>
#include <sddl.h>

import std;
import winrt.base;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Osmium.Updater.UI;
import Osmium.Update.Models;
import Osmium.Update.PathPolicy;
import Osmium.Update.Handoff;
import Osmium.Update.ReleaseIndex;
import Osmium.Update.UpdateDownloadClient;
import Osmium.Update.Transaction;
import Osmium.Update.WindowsLocation;
import Osmium.Updater.InstalledService;
import Osmium.Core.LocalizationService;

namespace
{
    std::vector<std::wstring> Arguments;
    std::stop_source OperationCancellation;

    std::wstring Localized(std::wstring_view key)
    {
        return Osmium::Core::LocalizationService::GetString(key);
    }

    class ExclusiveFileLock final
    {
    public:
        explicit ExclusiveFileLock(std::filesystem::path const& path)
        {
            Osmium::Update::RequirePlainPath(path);
            std::filesystem::create_directories(path.parent_path());
            handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle_ == INVALID_HANDLE_VALUE) winrt::throw_last_error();
        }
        ~ExclusiveFileLock()
        {
            if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
        }
        ExclusiveFileLock(ExclusiveFileLock const&) = delete;
        ExclusiveFileLock& operator=(ExclusiveFileLock const&) = delete;
    private:
        HANDLE handle_{ INVALID_HANDLE_VALUE };
    };

    bool IsElevated() noexcept
    {
        HANDLE token{};
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
        TOKEN_ELEVATION elevation{};
        DWORD returned{};
        const bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &returned) && elevation.TokenIsElevated;
        CloseHandle(token);
        return elevated;
    }

    class InstalledServiceGuard final
    {
    public:
        explicit InstalledServiceGuard(std::filesystem::path const& root)
            : service_(Osmium::Updater::InstalledServiceController::Open(root))
        {
        }
        ~InstalledServiceGuard()
        {
            if (service_) try
            {
                service_->Restore();
            }
            catch (...)
            {
            }
        }
        void Stop(std::function<void()> const& waiting)
        {
            if (service_) service_->Stop(waiting);
        }
    private:
        std::unique_ptr<Osmium::Updater::InstalledServiceController> service_;
    };

    int RunElevated(std::span<std::wstring const> arguments)
    {
        std::wstring executable(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (!length || length >= executable.size()) winrt::throw_last_error();
        executable.resize(length);
        std::wstring parameters;
        for (auto const& argument : arguments)
        {
            if (!parameters.empty()) parameters.push_back(L' ');
            parameters += L"\"" + argument + L"\"";
        }
        SHELLEXECUTEINFOW execute{};
        execute.cbSize = sizeof(execute);
        execute.fMask = SEE_MASK_NOCLOSEPROCESS;
        execute.lpVerb = L"runas";
        execute.lpFile = executable.c_str();
        execute.lpParameters = parameters.c_str();
        execute.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&execute))
        {
            const auto error = GetLastError();
            if (error == ERROR_CANCELLED) return 1;
            throw winrt::hresult_error(HRESULT_FROM_WIN32(error));
        }
        WaitForSingleObject(execute.hProcess, INFINITE);
        DWORD exitCode{};
        const bool gotExitCode = GetExitCodeProcess(execute.hProcess, &exitCode) != FALSE;
        CloseHandle(execute.hProcess);
        return gotExitCode ? static_cast<int>(exitCode) : 1;
    }

    std::wstring ExecutableDirectory()
    {
        std::wstring path(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (!length || length >= path.size()) throw std::runtime_error("Could not resolve updater executable path");
        path.resize(length);
        return std::filesystem::path(path).parent_path().parent_path().native();
    }

    void StartOsmium(std::filesystem::path const& root, bool startup)
    {
        const auto app = Osmium::Update::FilePath(root, L"Osmium.exe");
        std::wstring command = L"\"" + app.native() + L"\"";
        if (startup) command += L" --startup";
        std::vector<wchar_t> mutableCommand(command.begin(), command.end());
        mutableCommand.push_back(L'\0');
        STARTUPINFOW startupInfo{};
        startupInfo.cb = sizeof(startupInfo);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(app.c_str(), mutableCommand.data(), nullptr, nullptr, FALSE, 0, nullptr,
                            root.c_str(), &startupInfo, &process)) winrt::throw_last_error();
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }

    void WaitForParent(DWORD processId, std::uint64_t expectedStart)
    {
        HANDLE parent = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
        if (!parent) return;
        FILETIME created{}, exited{}, kernel{}, user{};
        if (!GetProcessTimes(parent, &created, &exited, &kernel, &user))
        {
            CloseHandle(parent); return;
        }
        ULARGE_INTEGER actual{};
        actual.LowPart = created.dwLowDateTime;
        actual.HighPart = created.dwHighDateTime;
        constexpr std::uint64_t FileTimeToDotNetTicks = 504911232000000000ULL;
        if (actual.QuadPart + FileTimeToDotNetTicks == expectedStart) WaitForSingleObject(parent, 20000);
        CloseHandle(parent);
    }

    void CleanCompletedPackage(std::filesystem::path const& state, std::filesystem::path const& workspace) noexcept
    {
        try
        {
            const auto expectedParent = state / L"packages";
            if (CompareStringOrdinal(workspace.parent_path().c_str(), -1, expectedParent.c_str(), -1, TRUE) != CSTR_EQUAL)
                return;
            const auto name = workspace.filename().native();
            if (!Osmium::Update::IsHash(name)) return;
            Osmium::Update::RequirePlainPath(workspace);
            std::filesystem::remove_all(workspace);
        }
        catch (...)
        {
        }
    }

    int Run(std::vector<std::wstring> const& arguments, winrt::Osmium::Updater::UI::UpdaterWindow const& window,
            winrt::Microsoft::UI::Dispatching::DispatcherQueue const& dispatcher, std::stop_token cancellation)
    {
        if (cancellation.stop_requested()) return 1;
        const auto root = std::filesystem::path(ExecutableDirectory());
        const auto state = Osmium::Update::StateDirectory(root);
        const bool startup = std::ranges::find(arguments, L"--startup") != arguments.end();
        const auto publishStatus = [window, dispatcher](std::wstring status)
            {
                if (dispatcher) dispatcher.TryEnqueue([window, status = std::move(status)]
                                                      {
                                                          window.SetStatus(status);
                                                      });
            };
        const auto publishProgress = [window, dispatcher](Osmium::Update::UpdateProgress const& progress)
            {
                if (!dispatcher) return;
                std::wstring_view key = L"FastUpdate_Verifying";
                switch (progress.Stage)
                {
                    case Osmium::Update::UpdateStage::Downloading: key = L"FastUpdate_Downloading"; break;
                    case Osmium::Update::UpdateStage::Verifying: key = L"FastUpdate_Verifying"; break;
                    case Osmium::Update::UpdateStage::Repairing: key = L"FastUpdate_Repairing"; break;
                    case Osmium::Update::UpdateStage::Installing: key = L"FastUpdate_Installing"; break;
                    case Osmium::Update::UpdateStage::Waiting: key = L"FastUpdate_Waiting"; break;
                }
                const auto status = Osmium::Core::LocalizationService::GetString(key);
                if (progress.Total <= 0)
                {
                    dispatcher.TryEnqueue([window, status]
                                          {
                                              window.SetStatus(status);
                                          });
                    return;
                }
                const double percentage = 100.0 * static_cast<double>(progress.Current) / static_cast<double>(progress.Total);
                dispatcher.TryEnqueue([window, percentage, status]
                                      {
                                          window.SetStatus(status);
                                          window.SetProgress(percentage);
                                      });
            };
        const auto publishVersion = [window, dispatcher](std::wstring const& version)
            {
                if (!dispatcher) return;
                const std::array<std::wstring, 1> arguments{ version };
                const auto text = Osmium::Core::LocalizationService::Format(L"FastUpdate_Version", arguments);
                dispatcher.TryEnqueue([window, text]
                                      {
                                          window.SetVersion(text);
                                      });
            };
        const auto publishProgress = [window, dispatcher](Osmium::Update::UpdateProgress const& progress)
            {
                if (!dispatcher || progress.Total <= 0) return;
                const double percentage = 100.0 * static_cast<double>(progress.Current) / static_cast<double>(progress.Total);
                dispatcher.TryEnqueue([window, percentage]
                                      {
                                          window.SetProgress(percentage);
                                      });
            };

        if (arguments.size() == 1 && arguments[0] == L"--recover")
        {
            if (Osmium::Update::IsProtectedInstall(root) && !IsElevated())
            {
                const std::array<std::wstring, 1> elevatedArgs{ L"--recover" };
                return RunElevated(elevatedArgs);
            }
            ExclusiveFileLock installLock(Osmium::Update::InstallLock(root));
            InstalledServiceGuard service(root);
            service.Stop([publishStatus]
                         {
                             publishStatus(L"Waiting for the active remote session to finish…");
                         });
            publishStatus(Localized(L"FastUpdate_Verifying"));
            Osmium::Update::RecoverUpdate(root);
            return 0;
        }

        if (!arguments.empty() && arguments[0] == L"--commit" && arguments.size() == 2)
        {
            if (!Osmium::Update::IsProtectedInstall(root) || !IsElevated()) return 2;
            ExclusiveFileLock installLock(Osmium::Update::InstallLock(root));
            InstalledServiceGuard service(root);
            service.Stop([publishStatus]
                         {
                             publishStatus(L"Waiting for the active remote session to finish…");
                         });
            const auto pending = Osmium::Update::ReadPendingUpdate(arguments[1]);
            if (!pending) throw std::invalid_argument("No pending update package was found");
            const auto release = Osmium::Update::VerifyEnvelope(pending->Envelope,
#if defined(_M_ARM64)
                                                                L"arm64"
#else
                                                                L"x64"
#endif
            );
            publishVersion(release.Version);
            const auto workspace = Osmium::Update::PackageDirectory(arguments[1], release);
            publishStatus(Localized(L"FastUpdate_Installing"));
            if (cancellation.stop_requested()) return 1;
            const auto index = Osmium::Update::PrepareVerifiedUpdateFiles(root, workspace, release, publishProgress);
            Osmium::Update::ApplyVerifiedUpdate(root, workspace, release, index, publishProgress);
            return 0;
        }

        if (arguments.size() >= 3 && arguments.size() <= 4 && arguments[0] == L"--update" &&
            (arguments.size() == 3 || arguments[3] == L"--startup"))
        {
            const auto processId = static_cast<DWORD>(std::stoul(arguments[1]));
            const auto startTicks = std::stoull(arguments[2]);
            WaitForParent(processId, startTicks);
            ExclusiveFileLock stateLock(Osmium::Update::LockPath(state));
            const auto pending = Osmium::Update::ReadPendingUpdate(state);
            if (!pending) throw std::invalid_argument("No pending update package was found");
            const auto release = Osmium::Update::VerifyEnvelope(pending->Envelope,
#if defined(_M_ARM64)
                                                                L"arm64"
#else
                                                                L"x64"
#endif
            );
            publishVersion(release.Version);
            const auto workspace = Osmium::Update::PackageDirectory(state, release);
            publishStatus(Localized(L"FastUpdate_Downloading"));
            if (cancellation.stop_requested()) return 1;
            const auto index = Osmium::Update::PrepareVerifiedUpdateFiles(root, workspace, release, publishProgress);
            publishStatus(Localized(L"FastUpdate_Installing"));
            if (cancellation.stop_requested()) return 1;
            if (Osmium::Update::IsProtectedInstall(root) && !IsElevated())
            {
                const std::array<std::wstring, 2> elevatedArgs{ L"--commit", state.native() };
                const int result = RunElevated(elevatedArgs);
                if (result != 0) return result;
            }
            else
            {
                ExclusiveFileLock installLock(Osmium::Update::InstallLock(root));
                InstalledServiceGuard service(root);
                service.Stop([publishStatus]
                             {
                                 publishStatus(L"Waiting for the active remote session to finish…");
                             });
                Osmium::Update::ApplyVerifiedUpdate(root, workspace, release, index, publishProgress);
            }
            std::filesystem::remove(Osmium::Update::PendingPath(state));
            CleanCompletedPackage(state, workspace);
            StartOsmium(root, startup);
            return 0;
        }

        if (!arguments.empty() && arguments[0] != L"--launch") return 2;
        if (arguments.size() > 4 || (arguments.size() == 2 && arguments[1] != L"--startup")) return 2;
        if (arguments.size() >= 3 && arguments[0] == L"--launch")
        {
            if (arguments.size() == 4 && arguments[3] != L"--startup") return 2;
            WaitForParent(static_cast<DWORD>(std::stoul(arguments[1])), std::stoull(arguments[2]));
        }

        if (Osmium::Update::RequiresUpdateRecovery(root))
        {
            if (Osmium::Update::IsProtectedInstall(root) && !IsElevated())
            {
                const std::array<std::wstring, 1> elevatedArgs{ L"--recover" };
                const int recovered = RunElevated(elevatedArgs);
                if (recovered != 0) return recovered;
            }
            else
            {
                ExclusiveFileLock installLock(Osmium::Update::InstallLock(root));
                InstalledServiceGuard service(root);
                service.Stop([publishStatus]
                             {
                                 publishStatus(L"Waiting for the active remote session to finish…");
                             });
                Osmium::Update::RecoverUpdate(root);
            }
        }
        StartOsmium(root, startup);
        return 0;
    }

    struct UpdaterApp final : winrt::Microsoft::UI::Xaml::ApplicationT<UpdaterApp>
    {
        void OnLaunched(winrt::Microsoft::UI::Xaml::LaunchActivatedEventArgs const&)
        {
            Osmium::Core::LocalizationService::Initialize(L"auto");
            const auto root = std::filesystem::path(ExecutableDirectory());
            const bool startup = std::ranges::find(Arguments, L"--startup") != Arguments.end();
            const bool directLaunch = Arguments.empty() || (!Arguments.empty() && Arguments[0] == L"--launch");
            if (directLaunch && !Osmium::Update::RequiresUpdateRecovery(root))
            {
                if (Arguments.size() >= 3 && Arguments[0] == L"--launch")
                    WaitForParent(static_cast<DWORD>(std::stoul(Arguments[1])), std::stoull(Arguments[2]));
                StartOsmium(root, startup);
                winrt::Microsoft::UI::Xaml::Application::Current().Exit();
                return;
            }
            auto window = winrt::Osmium::Updater::UI::UpdaterWindow{};
            window.RetryRequested([arguments = Arguments](auto&&, auto&&)
                                  {
                                      std::wstring executable(32768, L'\0');
                                      const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
                                      if (!length || length >= executable.size()) return;
                                      executable.resize(length);
                                      std::wstring parameters;
                                      for (auto const& argument : arguments) parameters += L" \"" + argument + L"\"";
                                      SHELLEXECUTEINFOW execute{};
                                      execute.cbSize = sizeof(execute);
                                      execute.lpVerb = L"open";
                                      execute.lpFile = executable.c_str();
                                      execute.lpParameters = parameters.c_str();
                                      execute.nShow = SW_SHOWNORMAL;
                                      ShellExecuteExW(&execute);
                                      winrt::Microsoft::UI::Xaml::Application::Current().Exit();
                                  });
            window.CancelRequested([window](auto&&, auto&&)
                                   {
                                       OperationCancellation.request_stop();
                                       window.SetStatus(Osmium::Core::LocalizationService::GetString(L"FastUpdate_Cancelling"));
                                   });
            window.Activate();
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([window, dispatcher, cancellation = OperationCancellation.get_token()]
                        {
                            try
                            {
                                const auto result = Run(Arguments, window, dispatcher, cancellation);
                                if (result == 0 && dispatcher) dispatcher.TryEnqueue([window]
                                                                                     {
                                                                                         window.Finish(L"Update completed.");
                                                                                     });
                                else if (cancellation.stop_requested() && dispatcher)
                                    dispatcher.TryEnqueue([window]
                                                          {
                                                              window.Finish(Osmium::Core::LocalizationService::GetString(L"FastUpdate_Cancelling"));
                                                          });
                            }
                            catch (std::exception const& error)
                            {
                                const auto message = winrt::to_hstring(error.what());
                                if (dispatcher) dispatcher.TryEnqueue([window, message]
                                                                      {
                                                                          window.Fail(message);
                                                                      });
                            }
                        }).detach();
        }
    };
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    try
    {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        int count{};
        auto arguments = CommandLineToArgvW(GetCommandLineW(), &count);
        if (arguments)
        {
            for (int index = 1; index < count; ++index) Arguments.emplace_back(arguments[index]);
            LocalFree(arguments);
        }
        winrt::Microsoft::UI::Xaml::Application::Start([](auto&&)
                                                       {
                                                           winrt::make<UpdaterApp>();
                                                       });
        return 0;
    }
    catch (winrt::hresult_error const& error)
    {
        OutputDebugStringW(error.message().c_str());
        OutputDebugStringW(L"\r\n");
        return 1;
    }
    catch (std::exception const& error)
    {
        OutputDebugStringW(winrt::to_hstring(error.what()).c_str());
        OutputDebugStringW(L"\r\n");
        return 1;
    }
}
