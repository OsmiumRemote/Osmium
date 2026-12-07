export module Osmium.Core.ServerAnnouncement;

import std;
import winrt.Windows.Data.Json;

export namespace Osmium::Core
{
    struct ServerAnnouncement final
    {
        std::wstring id;
        std::wstring title;
        std::wstring content;
        bool important{};
        int closeDelaySec{};
        std::int64_t createdAt{};
        std::int64_t updatedAt{};

        static ServerAnnouncement FromJson(winrt::Windows::Data::Json::JsonObject const& value);
    };
}
