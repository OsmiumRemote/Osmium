module Osmium.Core.ServerAnnouncement;

import std;
import winrt.Windows.Data.Json;

using namespace winrt::Windows::Data::Json;

namespace Osmium::Core
{
    ServerAnnouncement ServerAnnouncement::FromJson(JsonObject const& value)
    {
        ServerAnnouncement result;
        if (!value) return result;
        auto readString = [&value](wchar_t const* key)
        {
            const auto name = winrt::hstring(key);
            return value.HasKey(name) && value.GetNamedValue(name).ValueType() == JsonValueType::String
                ? std::wstring(value.GetNamedString(name)) : std::wstring{};
        };
        auto readInteger = [&value](wchar_t const* key)
        {
            const auto name = winrt::hstring(key);
            if (!value.HasKey(name) || value.GetNamedValue(name).ValueType() != JsonValueType::Number) return std::int64_t{};
            return static_cast<std::int64_t>(value.GetNamedNumber(name));
        };
        const auto importantKey = winrt::hstring(L"important");
        result.id = readString(L"id");
        result.title = readString(L"title");
        result.content = readString(L"content");
        result.important = value.HasKey(importantKey) && value.GetNamedValue(importantKey).ValueType() == JsonValueType::Boolean
            && value.GetNamedBoolean(importantKey);
        result.closeDelaySec = static_cast<int>(readInteger(L"closeDelaySec"));
        result.createdAt = readInteger(L"createdAt");
        result.updatedAt = readInteger(L"updatedAt");
        return result;
    }
}
