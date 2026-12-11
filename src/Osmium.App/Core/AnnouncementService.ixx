export module Osmium.Core.AnnouncementService;

import std;
import Osmium.Core.AccountHttpClient;
import Osmium.Core.AppVersionInfo;
import Osmium.Core.ServerAnnouncement;
import Osmium.Core.SettingsService;

export namespace Osmium::Core
{
    class AnnouncementService final
    {
    public:
        static std::vector<ServerAnnouncement> FetchActive(SettingsService const& settings);
    };
}
