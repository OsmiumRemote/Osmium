export module Osmium.Core.WindowsPowerManagement;

import std;
export import Osmium.Core.LoggingService;

export namespace Osmium::Core
{
    // Calls LockWorkStation in the caller's interactive user session and returns ERROR_SUCCESS or GetLastError().
    // LockWorkStation is desktop/session scoped; the service supervisor launches its host worker in the active console session.
    // 交互式用户会话（interactive user session）决定锁定的是哪个桌面。
    std::uint32_t RequestWorkstationLock() noexcept;

    class WindowsSleepPrevention final
    {
    public:
        WindowsSleepPrevention(std::wstring reason, LoggingService& logging);
        ~WindowsSleepPrevention();
        WindowsSleepPrevention(WindowsSleepPrevention const&) = delete;
        WindowsSleepPrevention& operator=(WindowsSleepPrevention const&) = delete;

        void SetEnabled(bool enabled);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

    class WindowsEnergySaverSession final
    {
    public:
        static std::unique_ptr<WindowsEnergySaverSession> TryStart(
            std::filesystem::path dataDirectory, LoggingService& logging);
        static void RestorePending(std::filesystem::path const& dataDirectory, LoggingService& logging) noexcept;

        ~WindowsEnergySaverSession();
        WindowsEnergySaverSession(WindowsEnergySaverSession const&) = delete;
        WindowsEnergySaverSession& operator=(WindowsEnergySaverSession const&) = delete;

    private:
        struct Impl;
        explicit WindowsEnergySaverSession(std::unique_ptr<Impl> impl) noexcept;
        std::unique_ptr<Impl> impl_;
    };
}
