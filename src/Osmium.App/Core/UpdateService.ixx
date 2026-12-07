export module Osmium.Update.UpdateService;

import std;
import Osmium.Core.AppVersionInfo;

export namespace Osmium::Update
{
    struct UpdateRelease final
    {
        std::wstring Version;
        std::optional<std::wstring> Notes;
        std::map<std::wstring, std::wstring, std::less<>> Downloads;

        std::optional<std::wstring> GetDownloadUri(std::wstring_view kind) const;
    };

    std::optional<UpdateRelease> CheckForUpdate(std::wstring_view endpoint, std::wstring_view currentVersion);
}
