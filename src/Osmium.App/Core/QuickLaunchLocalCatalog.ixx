export module Osmium.Core.QuickLaunchLocalCatalog;

import std;
import Osmium.Core.AccountModels;

export namespace Osmium::Core
{
    struct QuickLaunchBrowseEntry final
    {
        std::wstring Name;
        std::wstring Path;
    };

    struct QuickLaunchBrowseResult final
    {
        std::wstring RequestId;
        std::wstring HostDeviceId;
        bool Ok{};
        int Code{OsmiumErrorCode::InternalError};
        std::wstring Reason;
        std::wstring CurrentPath;
        std::wstring ParentPath;
        std::vector<QuickLaunchBrowseEntry> Directories;
        std::vector<QuickLaunchBrowseEntry> Executables;
    };

    struct QuickLaunchValidateResult final
    {
        std::wstring RequestId;
        std::wstring HostDeviceId;
        bool Ok{};
        int Code{OsmiumErrorCode::InternalError};
        std::wstring Reason;
        bool NeedsExeSelection{};
        std::wstring DirectoryPath;
        std::wstring ResolvedExePath;
        std::wstring SuggestedName;
        std::vector<QuickLaunchBrowseEntry> Candidates;
    };

    struct QuickLaunchStartResponse final
    {
        std::wstring RequestId;
        std::wstring HostDeviceId;
        std::wstring Status;
        bool Ok{};
        int Code{OsmiumErrorCode::InternalError};
        std::wstring Reason;
        std::uint32_t ProcessId{};
    };

    QuickLaunchBrowseResult BrowseLocalDirectory(std::optional<std::wstring_view> path) noexcept;
    QuickLaunchValidateResult ValidateLocalExecutablePath(std::wstring_view path) noexcept;
    bool LaunchLocalExecutable(std::wstring_view path, void** processHandle, std::uint32_t* processId,
        std::wstring* errorMessage) noexcept;
}
