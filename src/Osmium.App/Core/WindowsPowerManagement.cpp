module;

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <powrprof.h>
#include <VersionHelpers.h>

module Osmium.Core.WindowsPowerManagement;

import std;
import Osmium.Core.DpapiStorage;

namespace Osmium::Core
{
    std::uint32_t RequestWorkstationLock() noexcept
    {
        if (::LockWorkStation()) return ERROR_SUCCESS;
        const auto error = GetLastError();
        return error == ERROR_SUCCESS ? ERROR_GEN_FAILURE : error;
    }

    namespace
    {
        constexpr DWORD SystemBootEnvironmentInformation = 90;
        constexpr std::uint64_t EnergySaverOverrideStateName = 0x41C6013DA3BC3075ULL;
        constexpr std::uint32_t PowerStatusIntervalMs = 2000;
        constexpr std::uint32_t IdleResetIntervalMs = 10000;
        constexpr std::uint32_t RequestRefreshIntervalMs = 60000;
        constexpr wchar_t RestoreFileName[] = L"energy-saver-restore.json";

        enum class SaverMode : std::uint32_t
        {
            Off = 0,
            On = 1,
            Automatic = 2
        };

        struct OverrideState final
        {
            SaverMode Mode{};
            std::uint32_t Stamp{};
            bool operator==(OverrideState const&) const = default;
        };

        struct RestorePoint final
        {
            GUID BootId{};
            SaverMode Mode{};
            std::uint32_t Stamp{};
            std::optional<std::uint32_t> PriorStamp;

            bool Owns(OverrideState current) const noexcept
            {
                return current.Mode == SaverMode::Off &&
                    (current.Stamp == Stamp || (PriorStamp && current.Stamp == *PriorStamp));
            }
        };

        bool ParseGuid(std::wstring text, GUID& value) noexcept;

        // This fixed four-field record is shared with the previous System.Text.Json implementation.
        // Parsing it here avoids activating WinRT JSON on a host worker thread.
        class RestorePointJsonReader final
        {
        public:
            explicit RestorePointJsonReader(std::string_view text) : text_(text)
            {
            }

            std::optional<RestorePoint> Read()
            {
                Expect('{');
                std::optional<std::string> bootText;
                std::optional<std::uint32_t> mode, stamp;
                std::optional<std::uint32_t> priorStamp;
                SkipWhitespace();
                while (!Take('}'))
                {
                    const auto key = ReadString();
                    Expect(':');
                    if (key == "BootId") bootText = ReadString();
                    else if (key == "Mode") mode = ReadNumber();
                    else if (key == "Stamp") stamp = ReadNumber();
                    else if (key == "PriorStamp")
                    {
                        priorStamp = ReadNullableNumber();
                    }
                    else SkipValue();
                    SkipWhitespace();
                    if (Take('}')) break;
                    Expect(',');
                }
                SkipWhitespace();
                if (position_ != text_.size() || !bootText || !mode || !stamp) return std::nullopt;
                GUID bootId{};
                const std::wstring wide(bootText->begin(), bootText->end());
                if (!ParseGuid(std::move(wide), bootId))
                    throw std::invalid_argument("Invalid boot GUID in energy saver restore point");
                return RestorePoint{ bootId, static_cast<SaverMode>(*mode), *stamp, priorStamp };
            }

        private:
            void SkipWhitespace() noexcept
            {
                while (position_ < text_.size() && (text_[position_] == ' ' || text_[position_] == '\t' ||
                                                    text_[position_] == '\r' || text_[position_] == '\n')) ++position_;
            }

            bool Take(char expected) noexcept
            {
                SkipWhitespace();
                if (position_ == text_.size() || text_[position_] != expected) return false;
                ++position_;
                return true;
            }

            void Expect(char expected)
            {
                if (!Take(expected)) throw std::invalid_argument("Invalid energy saver restore point");
            }

            std::string ReadString()
            {
                Expect('"');
                std::string result;
                while (position_ < text_.size())
                {
                    const auto value = text_[position_++];
                    if (value == '"') return result;
                    if (value == '\\')
                    {
                        if (position_ == text_.size()) break;
                        const auto escaped = text_[position_++];
                        switch (escaped)
                        {
                            case '"': case '\\': case '/': result.push_back(escaped); break;
                            case 'b': result.push_back('\b'); break;
                            case 'f': result.push_back('\f'); break;
                            case 'n': result.push_back('\n'); break;
                            case 'r': result.push_back('\r'); break;
                            case 't': result.push_back('\t'); break;
                            default: throw std::invalid_argument("Unsupported escape in energy saver restore point");
                        }
                    }
                    else if (static_cast<unsigned char>(value) < 0x20)
                        throw std::invalid_argument("Control character in energy saver restore point");
                    else result.push_back(value);
                }
                throw std::invalid_argument("Unterminated string in energy saver restore point");
            }

            std::uint32_t ReadNumber()
            {
                SkipWhitespace();
                const auto first = text_.data() + position_;
                const auto last = text_.data() + text_.size();
                std::uint32_t value{};
                const auto parsed = std::from_chars(first, last, value);
                if (parsed.ec != std::errc{} || parsed.ptr == first)
                    throw std::invalid_argument("Invalid number in energy saver restore point");
                position_ = static_cast<std::size_t>(parsed.ptr - text_.data());
                return value;
            }

            std::optional<std::uint32_t> ReadNullableNumber()
            {
                SkipWhitespace();
                if (text_.substr(position_, 4) == "null")
                {
                    position_ += 4;
                    return std::nullopt;
                }
                return ReadNumber();
            }

            void SkipValue()
            {
                SkipWhitespace();
                if (position_ == text_.size()) throw std::invalid_argument("Missing value in energy saver restore point");
                if (text_[position_] == '"')
                {
                    static_cast<void>(ReadString());
                    return;
                }
                const auto first = position_;
                while (position_ < text_.size() && text_[position_] != ',' && text_[position_] != '}' &&
                       text_[position_] != ' ' && text_[position_] != '\t' && text_[position_] != '\r' && text_[position_] != '\n')
                    ++position_;
                if (position_ == first) throw std::invalid_argument("Invalid value in energy saver restore point");
            }

            std::string_view text_;
            std::size_t position_{};
        };

        struct BootEnvironmentInformation final
        {
            GUID BootId{};
            ULONG FirmwareType{};
            ULONGLONG BootFlags{};
        };

        using NtQueryWnfStateData = LONG(NTAPI*)(std::uint64_t const*, void const*, void const*, ULONG*, void*, ULONG*);
        using NtUpdateWnfStateData = LONG(NTAPI*)(std::uint64_t const*, void const*, ULONG, void const*, void const*, ULONG, BOOLEAN);
        using NtQuerySystemInformation = LONG(NTAPI*)(ULONG, void*, ULONG, ULONG*);

        template<typename T>
        T ResolveNtFunction(char const* name) noexcept
        {
            const auto module = GetModuleHandleW(L"ntdll.dll");
            if (!module) return nullptr;
#pragma warning(suppress : 4191)
            return reinterpret_cast<T>(GetProcAddress(module, name));
        }

        template<typename T>
        T ResolvePowerFunction(HMODULE module, char const* name) noexcept
        {
            if (!module) return nullptr;
#pragma warning(suppress : 4191)
            return reinterpret_cast<T>(GetProcAddress(module, name));
        }

        bool IsKnownMode(SaverMode mode) noexcept
        {
            return mode == SaverMode::Off || mode == SaverMode::On || mode == SaverMode::Automatic;
        }

        bool IsModernEnergySaver() noexcept
        {
            return IsWindowsVersionOrGreater(10, 0, 26100);
        }

        std::string GuidText(GUID const& value)
        {
            std::array<wchar_t, 40> buffer{};
            const auto length = StringFromGUID2(value, buffer.data(), static_cast<int>(buffer.size()));
            if (!length) return {};
            const std::wstring_view withBraces(buffer.data(), static_cast<std::size_t>(length - 1));
            const auto text = withBraces.size() >= 2 ? withBraces.substr(1, withBraces.size() - 2) : withBraces;
            std::string result;
            result.reserve(text.size());
            for (const auto character : text) result.push_back(static_cast<char>(character));
            return result;
        }

        bool ParseGuid(std::wstring text, GUID& value) noexcept
        {
            return SUCCEEDED(CLSIDFromString(text.data(), &value));
        }

        bool TryReadBootId(LoggingService& logging, GUID& bootId)
        {
            const auto query = ResolveNtFunction<NtQuerySystemInformation>("NtQuerySystemInformation");
            if (!query)
            {
                logging.Warn("Could not resolve NtQuerySystemInformation for energy saver restoration");
                return false;
            }
            BootEnvironmentInformation information{};
            ULONG returned{};
            const LONG status = query(SystemBootEnvironmentInformation, &information,
                                      static_cast<ULONG>(sizeof(information)), &returned);
            bootId = information.BootId;
            if (status >= 0 && !IsEqualGUID(bootId, GUID{})) return true;
            logging.Warn(std::format("Could not identify the Windows boot for energy saver restoration (status=0x{:08X})",
                                     static_cast<std::uint32_t>(status)));
            return false;
        }

        bool TryReadOverride(LoggingService& logging, OverrideState& current)
        {
            const auto query = ResolveNtFunction<NtQueryWnfStateData>("NtQueryWnfStateData");
            if (!query)
            {
                logging.Warn("Could not resolve NtQueryWnfStateData for energy saver override");
                return false;
            }
            ULONG stamp{};
            ULONG size = sizeof(std::uint32_t);
            std::uint32_t mode{};
            const LONG status = query(&EnergySaverOverrideStateName, nullptr, nullptr, &stamp, &mode, &size);
            if (status >= 0 && (size == 0 || (size == sizeof(mode) && IsKnownMode(static_cast<SaverMode>(mode)))))
            {
                current = { size == 0 ? SaverMode::Automatic : static_cast<SaverMode>(mode), stamp };
                return true;
            }
            logging.Warn(std::format("Could not read the Windows energy saver override (status=0x{:08X}, size={})",
                                     static_cast<std::uint32_t>(status), size));
            return false;
        }

        bool TryWriteOverride(SaverMode mode, std::uint32_t expectedStamp, LoggingService& logging)
        {
            const auto update = ResolveNtFunction<NtUpdateWnfStateData>("NtUpdateWnfStateData");
            if (!update)
            {
                logging.Warn("Could not resolve NtUpdateWnfStateData for energy saver override");
                return false;
            }
            const auto value = static_cast<std::uint32_t>(mode);
            const LONG status = update(&EnergySaverOverrideStateName, &value, sizeof(value), nullptr, nullptr,
                                       expectedStamp, TRUE);
            if (status >= 0) return true;
            logging.Warn(std::format("Could not update the Windows energy saver override (status=0x{:08X})",
                                     static_cast<std::uint32_t>(status)));
            return false;
        }

        std::vector<std::byte> SerializeRestorePoint(RestorePoint const& point)
        {
            const auto bytes = std::format("{{\"BootId\":\"{}\",\"Mode\":{},\"Stamp\":{},\"PriorStamp\":{}}}",
                                           GuidText(point.BootId), static_cast<std::uint32_t>(point.Mode), point.Stamp,
                                           point.PriorStamp ? std::to_string(*point.PriorStamp) : "null");
            const auto view = std::span<char const>(bytes.data(), bytes.size());
            const auto data = std::as_bytes(view);
            return std::vector<std::byte>(data.begin(), data.end());
        }

        std::optional<RestorePoint> ReadRestorePoint(std::filesystem::path const& path)
        {
            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            if (error) throw std::system_error(error, "Could not read energy saver restore point size");
            if (size > 4096) throw std::invalid_argument("Energy saver restore point is too large");
            std::ifstream stream(path, std::ios::binary);
            if (!stream) throw std::runtime_error("Could not open energy saver restore point");
            const std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
            return RestorePointJsonReader(bytes).Read();
        }

        void SaveRestorePoint(std::filesystem::path const& path, RestorePoint const& point)
        {
            const auto bytes = SerializeRestorePoint(point);
            DpapiStorage::WriteBytesAtomic(path, bytes);
        }

        bool TryRestore(std::filesystem::path const& path, LoggingService& logging)
        {
            std::error_code error;
            if (!std::filesystem::exists(path, error))
            {
                if (error) throw std::system_error(error, "Could not inspect energy saver restore point");
                return true;
            }
            const auto saved = ReadRestorePoint(path);
            if (saved && IsKnownMode(saved->Mode))
            {
                GUID bootId{};
                if (!TryReadBootId(logging, bootId)) return false;
                if (std::memcmp(&saved->BootId, &bootId, sizeof(GUID)) == 0)
                {
                    OverrideState current{};
                    if (!TryReadOverride(logging, current)) return false;
                    if (saved->Owns(current))
                    {
                        if (!TryWriteOverride(saved->Mode, current.Stamp, logging)) return false;
                        logging.Info("Windows energy saver setting restored");
                    }
                }
            }
            std::filesystem::remove(path, error);
            if (error) throw std::system_error(error, "Could not remove energy saver restore point");
            return true;
        }

        bool TryRestoreSafely(std::filesystem::path const& path, LoggingService& logging) noexcept
        {
            try
            {
                return TryRestore(path, logging);
            }
            catch (std::exception const& error)
            {
                logging.Warn(std::format("Could not restore the Windows energy saver setting: {}", error.what()));
            }
            catch (...)
            {
                logging.Warn("Could not restore the Windows energy saver setting");
            }
            return false;
        }

        std::optional<RestorePoint> TryDisable(std::filesystem::path const& path, GUID bootId,
                                               SaverMode previousMode, std::uint32_t currentStamp,
                                               std::optional<RestorePoint> const& previousPoint,
                                               LoggingService& logging)
        {
            const auto nextStamp = currentStamp == std::numeric_limits<std::uint32_t>::max() ? 1 : currentStamp + 1;
            std::optional<std::uint32_t> priorStamp;
            if (previousPoint) priorStamp = previousPoint->Stamp;
            RestorePoint next{ bootId, previousMode, nextStamp, priorStamp };
            SaveRestorePoint(path, next);
            if (TryWriteOverride(SaverMode::Off, currentStamp, logging))
            {
                next.PriorStamp.reset();
                return next;
            }
            if (previousPoint) SaveRestorePoint(path, *previousPoint);
            else
            {
                std::error_code error;
                std::filesystem::remove(path, error);
            }
            return std::nullopt;
        }

        bool TryReadPowerStatus(SYSTEM_POWER_STATUS& status) noexcept
        {
            return GetSystemPowerStatus(&status) != FALSE;
        }

        struct UniqueModule final
        {
            HMODULE Value{};
            ~UniqueModule()
            {
                if (Value) FreeLibrary(Value);
            }
        };

        struct PowerNotificationSubscription final
        {
            ULONG(CALLBACK* Callback)(PVOID, ULONG, PVOID)
            {
            };
            PVOID Context{};
        };

        using RegisterPowerNotification = DWORD(WINAPI*)(DWORD, PowerNotificationSubscription*, HPOWERNOTIFY*);
        using UnregisterPowerNotification = DWORD(WINAPI*)(HPOWERNOTIFY);

        struct PowerRequests final
        {
            HANDLE Handle{ INVALID_HANDLE_VALUE };
            bool System{}, Execution{};

            PowerRequests() = default;
            PowerRequests(PowerRequests const&) = delete;
            PowerRequests& operator=(PowerRequests const&) = delete;
            PowerRequests(PowerRequests&& other) noexcept
                : Handle(std::exchange(other.Handle, INVALID_HANDLE_VALUE)),
                System(std::exchange(other.System, false)), Execution(std::exchange(other.Execution, false))
            {
            }
            PowerRequests& operator=(PowerRequests&& other) noexcept
            {
                if (this != &other)
                {
                    Dispose();
                    Handle = std::exchange(other.Handle, INVALID_HANDLE_VALUE);
                    System = std::exchange(other.System, false);
                    Execution = std::exchange(other.Execution, false);
                }
                return *this;
            }
            ~PowerRequests()
            {
                Dispose();
            }
            bool IsActive() const noexcept
            {
                return System || Execution;
            }
            bool HasBoth() const noexcept
            {
                return System && Execution;
            }
            void Dispose() noexcept
            {
                if (Handle == INVALID_HANDLE_VALUE || !Handle) return;
                if (Execution) PowerClearRequest(Handle, PowerRequestExecutionRequired);
                if (System) PowerClearRequest(Handle, PowerRequestSystemRequired);
                CloseHandle(std::exchange(Handle, INVALID_HANDLE_VALUE));
                System = Execution = false;
            }
        };

        PowerRequests CreatePowerRequests(std::wstring const& reason)
        {
            POWER_REQUEST_CONTEXT context{};
            context.Version = POWER_REQUEST_CONTEXT_VERSION;
            context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
            context.Reason.SimpleReasonString = const_cast<LPWSTR>(reason.c_str());
            PowerRequests requests;
            requests.Handle = PowerCreateRequest(&context);
            if (requests.Handle == INVALID_HANDLE_VALUE || !requests.Handle) return {};
            requests.System = PowerSetRequest(requests.Handle, PowerRequestSystemRequired) != FALSE;
            requests.Execution = PowerSetRequest(requests.Handle, PowerRequestExecutionRequired) != FALSE;
            if (!requests.IsActive()) return {};
            return requests;
        }
    }

    struct WindowsSleepPrevention::Impl final
    {
        Impl(std::wstring reason, LoggingService& logging) : Reason(std::move(reason)), Log(logging)
        {
            Worker = std::jthread([this](std::stop_token stop)
                                  {
                                      Run(stop);
                                  });
        }

        ~Impl()
        {
            {
                std::lock_guard lock(Mutex);
                Disposed = true;
            }
            Worker.request_stop();
            Changed.notify_all();
            try
            {
                if (Worker.joinable() && Worker.get_id() != std::this_thread::get_id()) Worker.join();
            }
            catch (...)
            {
            }
        }

        void SetEnabled(bool enabled)
        {
            {
                std::lock_guard lock(Mutex);
                if (Disposed || Enabled == enabled) return;
                Enabled = enabled;
                RefreshRequested = true;
            }
            Changed.notify_all();
        }

        static ULONG CALLBACK OnPowerNotification(PVOID context, ULONG type, PVOID) noexcept
        {
            if (type != PBT_APMRESUMESUSPEND && type != PBT_APMRESUMEAUTOMATIC) return ERROR_SUCCESS;
            auto& self = *static_cast<Impl*>(context);
            {
                std::lock_guard lock(self.Mutex);
                if (self.Disposed || !self.Enabled) return ERROR_SUCCESS;
                self.RefreshRequested = true;
            }
            self.Changed.notify_all();
            return ERROR_SUCCESS;
        }

        void Run(std::stop_token stop) noexcept
        {
            UniqueModule powerProfile{ LoadLibraryW(L"powrprof.dll") };
            const auto registerNotification = ResolvePowerFunction<RegisterPowerNotification>(
                powerProfile.Value, "PowerRegisterSuspendResumeNotification");
            const auto unregisterNotification = ResolvePowerFunction<UnregisterPowerNotification>(
                powerProfile.Value, "PowerUnregisterSuspendResumeNotification");
            HPOWERNOTIFY registration{};
            if (registerNotification && unregisterNotification)
            {
                PowerNotificationSubscription subscription{ &OnPowerNotification, this };
                const auto result = registerNotification(DEVICE_NOTIFY_CALLBACK, &subscription, &registration);
                if (result != ERROR_SUCCESS)
                {
                    registration = nullptr;
                    Log.Warn(std::format("Sleep prevention could not register resume events ({})", result));
                }
            }
            else Log.Warn("Sleep prevention could not load power notification APIs");

            PowerRequests requests;
            bool threadRequestHeld{};
            bool requestsAvailable{};
            std::optional<bool> allLayersAvailable;
            ULONGLONG nextRefresh{};
            BYTE lastPowerSource = std::numeric_limits<BYTE>::max();
            try
            {
                while (!stop.stop_requested())
                {
                    bool enabled{};
                    {
                        std::unique_lock lock(Mutex);
                        Changed.wait(lock, stop, [&]
                                     {
                                         return Disposed || Enabled;
                                     });
                        if (stop.stop_requested() || Disposed) break;
                        enabled = Enabled;
                    }
                    if (!enabled) continue;

                    const bool threadRequest = SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) != 0;
                    threadRequestHeld = threadRequestHeld || threadRequest;
                    const bool idleReset = SetThreadExecutionState(ES_SYSTEM_REQUIRED) != 0;
                    SYSTEM_POWER_STATUS powerStatus{};
                    const bool hasPowerStatus = TryReadPowerStatus(powerStatus);
                    const BYTE powerSource = hasPowerStatus ? powerStatus.ACLineStatus : std::numeric_limits<BYTE>::max();
                    const ULONGLONG now = GetTickCount64();
                    bool refresh{};
                    {
                        std::lock_guard lock(Mutex);
                        refresh = std::exchange(RefreshRequested, false);
                    }
                    if (refresh || powerSource != lastPowerSource || now >= nextRefresh)
                    {
                        auto next = CreatePowerRequests(Reason);
                        requestsAvailable = next.HasBoth();
                        if (next.IsActive()) requests = std::move(next);
                        lastPowerSource = powerSource;
                        nextRefresh = now + (requestsAvailable ? RequestRefreshIntervalMs : IdleResetIntervalMs);
                    }

                    const bool available = requestsAvailable && threadRequest && idleReset;
                    if (allLayersAvailable != available)
                    {
                        if (available) Log.Info("Sleep prevention requests active");
                        else Log.Warn(std::format("Sleep prevention partially unavailable (powerRequests={}, thread={}, idle={})",
                                                  requestsAvailable, threadRequest, idleReset));
                        allLayersAvailable = available;
                    }

                    std::unique_lock lock(Mutex);
                    Changed.wait_for(lock, stop, std::chrono::milliseconds(IdleResetIntervalMs),
                                     [&]
                                     {
                                         return Disposed || !Enabled || RefreshRequested;
                                     });
                    if (!Enabled)
                    {
                        requests.Dispose();
                        requestsAvailable = false;
                        if (threadRequestHeld) SetThreadExecutionState(ES_CONTINUOUS);
                        threadRequestHeld = false;
                        if (allLayersAvailable) Log.Info("Sleep prevention requests released");
                        allLayersAvailable.reset();
                        nextRefresh = 0;
                    }
                }
            }
            catch (std::exception const& error)
            {
                Log.Warn(std::format("Sleep prevention worker stopped: {}", error.what()));
            }
            catch (...)
            {
                Log.Warn("Sleep prevention worker stopped unexpectedly");
            }
            requests.Dispose();
            if (threadRequestHeld) SetThreadExecutionState(ES_CONTINUOUS);
            if (registration && unregisterNotification) unregisterNotification(registration);
        }

        std::wstring Reason;
        LoggingService& Log;
        std::mutex Mutex;
        std::condition_variable_any Changed;
        bool Enabled{}, RefreshRequested{}, Disposed{};
        std::jthread Worker;
    };

    WindowsSleepPrevention::WindowsSleepPrevention(std::wstring reason, LoggingService& logging)
        : impl_(std::make_unique<Impl>(std::move(reason), logging))
    {
    }

    WindowsSleepPrevention::~WindowsSleepPrevention() = default;

    void WindowsSleepPrevention::SetEnabled(bool enabled)
    {
        if (impl_) impl_->SetEnabled(enabled);
    }

    struct WindowsEnergySaverSession::Impl final
    {
        Impl(std::filesystem::path restorePath, GUID bootId, OverrideState current,
             std::optional<RestorePoint> restorePoint, BYTE powerSource, LoggingService& logging)
            : RestorePath(std::move(restorePath)), BootId(bootId), LastOverride(current),
            Restore(restorePoint), LastPowerSource(powerSource), Log(logging)
        {
        }

        ~Impl()
        {
            Worker.request_stop();
            Changed.notify_all();
            try
            {
                if (Worker.joinable() && Worker.get_id() != std::this_thread::get_id()) Worker.join();
            }
            catch (...)
            {
            }
            if (Restore) static_cast<void>(TryRestoreSafely(RestorePath, Log));
        }

        void Start()
        {
            Worker = std::jthread([this](std::stop_token stop)
                                  {
                                      MonitorPowerStatus(stop);
                                  });
        }

        void MonitorPowerStatus(std::stop_token stop) noexcept
        {
            bool retriedWhileActive{};
            try
            {
                while (!stop.stop_requested())
                {
                    std::unique_lock lock(Mutex);
                    Changed.wait_for(lock, stop, std::chrono::milliseconds(PowerStatusIntervalMs), []
                                     {
                                         return false;
                                     });
                    lock.unlock();
                    if (stop.stop_requested()) return;
                    SYSTEM_POWER_STATUS status{};
                    if (!TryReadPowerStatus(status)) continue;
                    const bool switchedToBattery = status.ACLineStatus == 0 && LastPowerSource == 1;
                    if (status.ACLineStatus != std::numeric_limits<BYTE>::max()) LastPowerSource = status.ACLineStatus;
                    const bool saverActivated = status.SystemStatusFlag == 1 && !retriedWhileActive;
                    retriedWhileActive = status.SystemStatusFlag == 1;
                    if (!saverActivated && !(switchedToBattery && IsModernEnergySaver())) continue;

                    OverrideState current{};
                    if (!TryReadOverride(Log, current)) continue;
                    if (current != LastOverride) return;
                    const auto previousMode = Restore ? Restore->Mode :
                        (IsModernEnergySaver() ? SaverMode::Automatic : current.Mode);
                    auto next = TryDisable(RestorePath, BootId, previousMode, current.Stamp, Restore, Log);
                    if (!next) continue;
                    Restore = *next;
                    LastOverride = { SaverMode::Off, next->Stamp };
                }
            }
            catch (std::exception const& error)
            {
                Log.Warn(std::format("Could not refresh the Windows energy saver override: {}", error.what()));
            }
            catch (...)
            {
                Log.Warn("Could not refresh the Windows energy saver override");
            }
        }

        std::filesystem::path RestorePath;
        GUID BootId{};
        OverrideState LastOverride{};
        std::optional<RestorePoint> Restore;
        BYTE LastPowerSource{};
        LoggingService& Log;
        std::mutex Mutex;
        std::condition_variable_any Changed;
        std::jthread Worker;
    };

    WindowsEnergySaverSession::WindowsEnergySaverSession(std::unique_ptr<Impl> impl) noexcept
        : impl_(std::move(impl))
    {
    }

    WindowsEnergySaverSession::~WindowsEnergySaverSession() = default;

    std::unique_ptr<WindowsEnergySaverSession> WindowsEnergySaverSession::TryStart(
        std::filesystem::path dataDirectory, LoggingService& logging)
    {
        const auto path = dataDirectory / RestoreFileName;
        try
        {
            if (!TryRestoreSafely(path, logging)) return nullptr;
            GUID bootId{};
            OverrideState previous{};
            if (!TryReadBootId(logging, bootId) || !TryReadOverride(logging, previous)) return nullptr;

            SYSTEM_POWER_STATUS status{};
            const bool hasPowerStatus = TryReadPowerStatus(status);
            const BYTE powerSource = hasPowerStatus ? status.ACLineStatus : std::numeric_limits<BYTE>::max();
            std::optional<RestorePoint> restorePoint;
            auto current = previous;
            if (previous.Mode != SaverMode::Off || (hasPowerStatus && status.SystemStatusFlag == 1))
            {
                const auto previousMode = previous.Mode == SaverMode::Off && IsModernEnergySaver()
                    ? SaverMode::Automatic : previous.Mode;
                restorePoint = TryDisable(path, bootId, previousMode, previous.Stamp, std::nullopt, logging);
                if (!restorePoint) return nullptr;
                current = { SaverMode::Off, restorePoint->Stamp };
                logging.Info("Windows energy saver override applied for the host session");
            }

            auto impl = std::make_unique<Impl>(path, bootId, current, restorePoint, powerSource, logging);
            impl->Start();
            return std::unique_ptr<WindowsEnergySaverSession>(new WindowsEnergySaverSession(std::move(impl)));
        }
        catch (std::exception const& error)
        {
            logging.Warn(std::format("Could not start the Windows energy saver override: {}", error.what()));
            static_cast<void>(TryRestoreSafely(path, logging));
            return nullptr;
        }
        catch (...)
        {
            logging.Warn("Could not start the Windows energy saver override");
            static_cast<void>(TryRestoreSafely(path, logging));
            return nullptr;
        }
    }

    void WindowsEnergySaverSession::RestorePending(std::filesystem::path const& dataDirectory,
                                                   LoggingService& logging) noexcept
    {
        try
        {
            static_cast<void>(TryRestoreSafely(dataDirectory / RestoreFileName, logging));
        }
        catch (std::exception const& error)
        {
            logging.Warn(std::format("Could not restore the Windows energy saver setting: {}", error.what()));
        }
        catch (...)
        {
            logging.Warn("Could not restore the Windows energy saver setting");
        }
    }
}
