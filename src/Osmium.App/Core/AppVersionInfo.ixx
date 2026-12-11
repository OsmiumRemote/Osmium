export module Osmium.Core.AppVersionInfo;

import std;

export namespace Osmium::Core
{
    struct FourPartVersion
    {
        int major{};
        int minor{};
        int build{};
        int revision{};

        friend auto operator<=>(FourPartVersion const&, FourPartVersion const&) = default;
        std::wstring ToString() const;
    };

    class AppVersionInfo final
    {
    public:
        static constexpr std::wstring_view MinimumSupported = L"1.3.1.0";
        static std::wstring Current();
        static std::wstring GitBranch();
        static std::wstring GitCommitHash();
        static std::wstring BuildIdentifier();
        static std::optional<FourPartVersion> ParseFourPart(std::wstring_view raw);
        static bool IsVersionSupported(std::wstring_view raw);
    };
}
