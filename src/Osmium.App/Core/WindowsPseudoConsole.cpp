module;
#include <windows.h>
#include <consoleapi.h>
#include <processthreadsapi.h>
#include <jobapi2.h>
#include <securitybaseapi.h>

module Osmium.Core.WindowsPseudoConsole;

import std;
import Osmium.Core.ScopeGuard;

namespace Osmium::Core
{
    namespace
    {
        constexpr DWORD PseudoConsoleAttribute = 0x00020016;

        struct UniqueHandle final
        {
            HANDLE Value{};

            UniqueHandle() = default;
            explicit UniqueHandle(HANDLE value) noexcept : Value(value)
            {
            }
            ~UniqueHandle()
            {
                Reset();
            }
            UniqueHandle(UniqueHandle const&) = delete;
            UniqueHandle& operator=(UniqueHandle const&) = delete;
            UniqueHandle(UniqueHandle&& other) noexcept : Value(std::exchange(other.Value, nullptr))
            {
            }
            UniqueHandle& operator=(UniqueHandle&& other) noexcept
            {
                if (this != &other) Reset(std::exchange(other.Value, nullptr));
                return *this;
            }

            HANDLE Get() const noexcept
            {
                return Value;
            }
            HANDLE Release() noexcept
            {
                return std::exchange(Value, nullptr);
            }
            void Reset(HANDLE value = nullptr) noexcept
            {
                if (Value && Value != INVALID_HANDLE_VALUE) CloseHandle(Value);
                Value = value;
            }
        };

        struct UniqueDesktop final
        {
            HDESK Value{};
            ~UniqueDesktop()
            {
                if (Value) CloseDesktop(Value);
            }
        };

        struct LocalAllocation final
        {
            HLOCAL Value{};
            ~LocalAllocation()
            {
                if (Value) LocalFree(Value);
            }
        };

        [[noreturn]] void ThrowLastError(char const* operation)
        {
            const auto error = GetLastError();
            throw std::system_error(static_cast<int>(error ? error : ERROR_GEN_FAILURE),
                                    std::system_category(), operation);
        }

        bool IsDefaultInputDesktop() noexcept
        {
            UniqueDesktop desktop{ OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS) };
            if (!desktop.Value) return false;
            std::array<wchar_t, 64> name{};
            DWORD required{};
            return GetUserObjectInformationW(desktop.Value, UOI_NAME, name.data(),
                                             static_cast<DWORD>(sizeof(name)), &required) &&
                _wcsicmp(name.data(), L"Default") == 0;
        }

        bool IsSystemOrAdministrator()
        {
            UniqueHandle token;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.Value)) return true;

            DWORD userBytes{};
            GetTokenInformation(token.Get(), TokenUser, nullptr, 0, &userBytes);
            if (!userBytes) return true;
            std::vector<std::byte> userBuffer(userBytes);
            if (!GetTokenInformation(token.Get(), TokenUser, userBuffer.data(), userBytes, &userBytes)) return true;

            std::array<std::byte, SECURITY_MAX_SID_SIZE> systemSid{};
            DWORD systemSidSize = static_cast<DWORD>(systemSid.size());
            if (!CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid.data(), &systemSidSize)) return true;
            const auto user = reinterpret_cast<TOKEN_USER const*>(userBuffer.data());
            if (EqualSid(user->User.Sid, systemSid.data())) return true;

            std::array<std::byte, SECURITY_MAX_SID_SIZE> administratorsSid{};
            DWORD administratorsSidSize = static_cast<DWORD>(administratorsSid.size());
            if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, administratorsSid.data(), &administratorsSidSize))
                return true;
            BOOL administrator{};
            if (!CheckTokenMembership(token.Get(), administratorsSid.data(), &administrator)) return true;
            return administrator != FALSE;
        }

        UniqueHandle CreateShellProcess(HPCON console)
        {
            SIZE_T attributeBytes{};
            InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
            if (!attributeBytes) ThrowLastError("InitializeProcThreadAttributeList size query failed");

            LocalAllocation attributes{ LocalAlloc(LPTR, attributeBytes) };
            if (!attributes.Value) ThrowLastError("Could not allocate process attributes");
            auto* attributeList = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.Value);
            if (!InitializeProcThreadAttributeList(attributeList, 1, 0, &attributeBytes))
                ThrowLastError("InitializeProcThreadAttributeList failed");
            const ScopeGuard deleteAttributes{ [&]
                                                          {
                                                              DeleteProcThreadAttributeList(attributeList);
                                                          } };
            if (!UpdateProcThreadAttribute(attributeList, 0, PseudoConsoleAttribute, console, sizeof(console), nullptr, nullptr))
                ThrowLastError("Could not attach the pseudo console");

            UniqueHandle job(CreateJobObjectW(nullptr, nullptr));
            if (!job.Get()) ThrowLastError("Could not create the terminal job object");
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!SetInformationJobObject(job.Get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
                ThrowLastError("Could not configure the terminal job object");

            std::array<wchar_t, MAX_PATH + 1> systemDirectory{};
            const auto systemLength = GetSystemDirectoryW(systemDirectory.data(), static_cast<UINT>(systemDirectory.size()));
            if (!systemLength || systemLength >= systemDirectory.size()) ThrowLastError("Could not locate cmd.exe");
            std::wstring executable(systemDirectory.data(), systemLength);
            executable += L"\\cmd.exe";
            std::wstring command = L"\"" + executable + L"\" /D";
            std::vector<wchar_t> mutableCommand(command.begin(), command.end());
            mutableCommand.push_back(L'\0');

            std::array<wchar_t, MAX_PATH + 1> userProfile{};
            const auto profileLength = GetEnvironmentVariableW(L"USERPROFILE", userProfile.data(),
                                                               static_cast<DWORD>(userProfile.size()));
            const wchar_t* workingDirectory = profileLength && profileLength < userProfile.size()
                ? userProfile.data() : nullptr;
            STARTUPINFOEXW startup{};
            startup.StartupInfo.cb = sizeof(startup);
            startup.lpAttributeList = attributeList;
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(executable.c_str(), mutableCommand.data(), nullptr, nullptr, FALSE,
                                EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED, nullptr, workingDirectory,
                                &startup.StartupInfo, &process))
                ThrowLastError("Could not start cmd.exe");
            UniqueHandle processHandle(process.hProcess);
            UniqueHandle threadHandle(process.hThread);
            if (!AssignProcessToJobObject(job.Get(), processHandle.Get()) || ResumeThread(threadHandle.Get()) == DWORD(-1))
            {
                const auto error = GetLastError();
                TerminateProcess(processHandle.Get(), 1);
                WaitForSingleObject(processHandle.Get(), 5000);
                throw std::system_error(static_cast<int>(error ? error : ERROR_GEN_FAILURE),
                                        std::system_category(), "Could not start the terminal process");
            }
            return job;
        }
    }

    struct WindowsPseudoConsole::Impl final
    {
        HPCON Console{};
        UniqueHandle Job, Input, Output;
        std::mutex Mutex;
        bool Stopped{};

        ~Impl()
        {
            Stop();
        }

        void Stop() noexcept
        {
            HPCON console{};
            UniqueHandle job;
            {
                std::lock_guard lock(Mutex);
                if (std::exchange(Stopped, true)) return;
                console = std::exchange(Console, nullptr);
                job = std::move(Job);
            }
            job.Reset();
            if (console) ClosePseudoConsole(console);
        }
    };

    WindowsPseudoConsole::WindowsPseudoConsole(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl))
    {
    }
    WindowsPseudoConsole::~WindowsPseudoConsole()
    {
        Stop();
    }

    bool WindowsPseudoConsole::CanStart() noexcept
    {
        try
        {
            DWORD sessionId{};
            return ProcessIdToSessionId(GetCurrentProcessId(), &sessionId) && sessionId != 0 &&
                IsDefaultInputDesktop() && !IsSystemOrAdministrator();
        }
        catch (...)
        {
            return false;
        }
    }

    bool WindowsPseudoConsole::IsInteractiveDesktop() noexcept
    {
        return IsDefaultInputDesktop();
    }

    std::unique_ptr<WindowsPseudoConsole> WindowsPseudoConsole::Open()
    {
        if (!CanStart()) throw std::runtime_error("An interactive non-administrator desktop is required");

        UniqueHandle consoleInput, terminalInput, terminalOutput, consoleOutput;
        if (!CreatePipe(&consoleInput.Value, &terminalInput.Value, nullptr, 0)) ThrowLastError("Could not create terminal input pipe");
        if (!CreatePipe(&terminalOutput.Value, &consoleOutput.Value, nullptr, 0)) ThrowLastError("Could not create terminal output pipe");

        HPCON console{};
        const HRESULT created = CreatePseudoConsole(COORD{ 80, 24 }, consoleInput.Get(), consoleOutput.Get(), 0, &console);
        if (FAILED(created))
            throw std::system_error(static_cast<int>(created), std::system_category(), "CreatePseudoConsole failed");
        ScopeGuard closeConsole{ [&]
                                                  {
                                                      if (console) ClosePseudoConsole(console);
                                                  } };
        auto job = CreateShellProcess(console);
        consoleInput.Reset();
        consoleOutput.Reset();

        auto impl = std::make_unique<Impl>();
        impl->Console = std::exchange(console, nullptr);
        impl->Job = std::move(job);
        impl->Input = std::move(terminalInput);
        impl->Output = std::move(terminalOutput);
        closeConsole.release();
        return std::unique_ptr<WindowsPseudoConsole>(new WindowsPseudoConsole(std::move(impl)));
    }

    std::size_t WindowsPseudoConsole::Read(std::span<std::byte> buffer) noexcept
    {
        if (!impl_ || buffer.empty()) return 0;
        DWORD read{};
        const auto count = static_cast<DWORD>(std::min<std::size_t>(buffer.size(), std::numeric_limits<DWORD>::max()));
        return ReadFile(impl_->Output.Get(), buffer.data(), count, &read, nullptr) ? read : 0;
    }

    bool WindowsPseudoConsole::Write(std::span<std::byte const> buffer) noexcept
    {
        if (!impl_) return false;
        std::size_t offset{};
        while (offset < buffer.size())
        {
            DWORD written{};
            const auto count = static_cast<DWORD>(std::min<std::size_t>(buffer.size() - offset, std::numeric_limits<DWORD>::max()));
            if (!WriteFile(impl_->Input.Get(), buffer.data() + offset, count, &written, nullptr) || !written) return false;
            offset += written;
        }
        return true;
    }

    bool WindowsPseudoConsole::Resize(std::uint16_t columns, std::uint16_t rows) noexcept
    {
        if (!impl_) return false;
        std::lock_guard lock(impl_->Mutex);
        if (impl_->Stopped || !impl_->Console) return false;
        const auto width = static_cast<SHORT>(std::clamp<unsigned>(columns, 2, 1000));
        const auto height = static_cast<SHORT>(std::clamp<unsigned>(rows, 2, 600));
        return SUCCEEDED(ResizePseudoConsole(impl_->Console, COORD{ width, height }));
    }

    void WindowsPseudoConsole::Stop() noexcept
    {
        if (impl_) impl_->Stop();
    }
}
