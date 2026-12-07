module Osmium.Core.AnnouncementService;

import std;
import winrt.Windows.Data.Json;
import Osmium.Core.AccountHttpClient;
import Osmium.Core.AppVersionInfo;
import Osmium.Core.ServerAnnouncement;
import Osmium.Core.SettingsService;
import Osmium.AppRuntime;

namespace Osmium::Core
{
    std::vector<ServerAnnouncement> AnnouncementService::FetchActive(SettingsService const& settings)
    {
        const auto profile = settings.ReadLocalProfile();
        const auto base = profile.signalingServerOverride.empty()
            ? std::wstring_view(Osmium::AppRuntime::DefaultSignalingServer)
            : std::wstring_view(profile.signalingServerOverride);
        AccountHttpClient client(base, AppVersionInfo::Current(), profile.bypassLocalProxy);
        const auto response = client.SendAnonymous(L"GET", L"/api/announcements/active");
        if (response.statusCode < 200 || response.statusCode >= 300 || response.body.empty()) return {};
        winrt::Windows::Data::Json::JsonObject root{nullptr};
        if (!winrt::Windows::Data::Json::JsonObject::TryParse(winrt::to_hstring(response.body), root) || !root) return {};
        if (!root.HasKey(L"ok") || root.GetNamedValue(L"ok").ValueType() !=
            winrt::Windows::Data::Json::JsonValueType::Boolean || !root.GetNamedBoolean(L"ok") || !root.HasKey(L"data")) return {};
        const auto dataValue = root.GetNamedValue(L"data");
        if (dataValue.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) return {};
        const auto data = dataValue.GetObject();
        if (!data.HasKey(L"announcements") || data.GetNamedValue(L"announcements").ValueType() !=
            winrt::Windows::Data::Json::JsonValueType::Array) return {};
        std::vector<ServerAnnouncement> result;
        for (auto const& item : data.GetNamedArray(L"announcements"))
        {
            if (item.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
            auto announcement = ServerAnnouncement::FromJson(item.GetObject());
            if (!announcement.id.empty() && !announcement.title.empty()) result.push_back(std::move(announcement));
        }
        return result;
    }
}
