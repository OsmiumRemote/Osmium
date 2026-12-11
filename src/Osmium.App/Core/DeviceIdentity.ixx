export module Osmium.Core.DeviceIdentity;

import std;

export namespace Osmium::Core
{
    enum class AccessCodeRefreshPolicy
    {
        ManualOnly = 0,
        AfterEachSession = 1,
        OnAppStartup = 2,
    };

    struct DeviceIdentity
    {
        std::wstring deviceId;
        std::wstring deviceSecret;
        std::wstring deviceName;
        std::wstring temporaryAccessCode;
        std::wstring fixedAccessCode;
        bool useFixedAccessCode{};
        AccessCodeRefreshPolicy refreshPolicy{AccessCodeRefreshPolicy::AfterEachSession};

        std::wstring FormattedDeviceId() const;
        static std::wstring FormatDeviceId(std::wstring_view raw);
        static std::wstring NormalizeDeviceId(std::wstring_view input);
        static std::wstring GenerateDeviceId();
        static std::wstring GenerateDeviceSecret();
        static std::wstring GenerateAccessCode(std::size_t length = 6);
        void EnsureValid();
    };
}
