export module Osmium.Core.QuickLaunchLocalCatalog;

import std;
export import Osmium.Core.AccountModels;

export namespace Osmium::Core
{
    QuickLaunchBrowseResult BrowseLocalDirectory(std::optional<std::wstring_view> path) noexcept;
    QuickLaunchValidateResult ValidateLocalExecutablePath(std::wstring_view path) noexcept;
    bool LaunchLocalExecutable(std::wstring_view path, void** processHandle, std::uint32_t* processId,
        std::wstring* errorMessage) noexcept;
}
