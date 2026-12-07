export module Osmium.Core.ServiceAutoStart;

import std;

export namespace Osmium::Core
{
    inline constexpr wchar_t ServiceHostStopEventName[] = L"Global\\OsmiumServiceHostStop";
    inline constexpr wchar_t ServiceHostYieldEventName[] = L"Global\\OsmiumServiceHostYield";
    inline constexpr wchar_t ServiceHostForceYieldEventName[] = L"Global\\OsmiumServiceHostForceYield";
    inline constexpr wchar_t ServiceHostStreamingEventName[] = L"Global\\OsmiumServiceHostStreaming";
    inline constexpr wchar_t DesktopUiActiveMutexName[] = L"Global\\OsmiumDesktopUiActive";
    bool EnableServiceAutoStart(std::filesystem::path const& sourceDataDirectory = {});
    bool DisableServiceAutoStart();
    bool IsServiceAutoStartEnabled() noexcept;
    bool IsCurrentProcessElevated() noexcept;
    std::filesystem::path GetServiceProfileDirectory();
    bool IsDesktopUiActive() noexcept;
    bool IsServiceHostStreaming() noexcept;
    void SignalServiceHostYield(bool force) noexcept;
    void* AcquireDesktopUiActiveMutex() noexcept;
    void* CreateSharedEvent(std::wstring_view name, bool manualReset, bool initialState) noexcept;
    void SetNativeEventState(void* handle, bool signaled) noexcept;
    bool IsNativeEventSignaled(void* handle) noexcept;
    void CloseNativeHandle(void* handle) noexcept;
    void SyncProfileFileToService(std::filesystem::path const& source, std::wstring_view targetName) noexcept;
    void WriteServiceIdentityBytes(std::span<std::byte const> bytes) noexcept;
    void WriteServiceSessionBytes(std::span<std::byte const> bytes) noexcept;
    void RemoveServiceIdentityFile() noexcept;
    void RemoveServiceSessionFile() noexcept;
}
