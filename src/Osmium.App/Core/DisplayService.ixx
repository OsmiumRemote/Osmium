export module Osmium.Core.DisplayService;

import std;
import Osmium.Core.NativeEngineApi;

export namespace Osmium::Core
{
    using FriendlyMonitorNames = std::vector<std::pair<std::wstring, std::wstring>>;
    FriendlyMonitorNames GetFriendlyMonitorNamesByGdiDevice();
    std::wstring FormatDisplayOption(OsmiumDisplayInfo const& display, FriendlyMonitorNames const& friendlyNames);
}
