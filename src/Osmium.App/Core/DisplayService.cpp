module;
#include <windows.h>
#include <winuser.h>
module Osmium.Core.DisplayService;

import std;
import Osmium.Core.LocalizationService;
import Osmium.Core.NativeEngineApi;

namespace Osmium::Core
{
    namespace
    {
        bool EqualInsensitive(std::wstring_view a, std::wstring_view b)
        {
            if (a.size() != b.size()) return false;
            for (std::size_t i = 0; i < a.size(); ++i)
                if (std::towlower(a[i]) != std::towlower(b[i])) return false;
            return true;
        }

        std::wstring DecodeUtf8(char const* value, std::size_t capacity)
        {
            const auto end = std::find(value, value + capacity, '\0');
            if (end == value) return {};
            const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value,
                static_cast<int>(end - value), nullptr, 0);
            if (!length) return std::wstring(value, value + (end - value));
            std::wstring result(static_cast<std::size_t>(length), L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value, static_cast<int>(end - value), result.data(), length);
            return result;
        }

        std::wstring ExtractGdiDeviceName(std::wstring_view displayName)
        {
            constexpr std::wstring_view prefix = L"\\\\.\\DISPLAY";
            for (std::size_t i = 0; i + prefix.size() < displayName.size(); ++i)
            {
                if (!EqualInsensitive(displayName.substr(i, prefix.size()), prefix)) continue;
                auto end = i + prefix.size();
                while (end < displayName.size() && displayName[end] >= L'0' && displayName[end] <= L'9') ++end;
                if (end > i + prefix.size()) return std::wstring(displayName.substr(i, end - i));
            }
            return std::wstring(displayName);
        }
    }

    FriendlyMonitorNames GetFriendlyMonitorNamesByGdiDevice()
    {
        FriendlyMonitorNames result;
        UINT32 pathCount{}, modeCount{};
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || !pathCount || !modeCount)
            return result;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
            return result;
        for (UINT32 i = 0; i < pathCount; ++i)
        {
            const auto& path = paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof(source);
            source.header.adapterId = path.sourceInfo.adapterId;
            source.header.id = path.sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) continue;
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            target.header.size = sizeof(target);
            target.header.adapterId = path.targetInfo.adapterId;
            target.header.id = path.targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) continue;
            std::wstring friendly(target.monitorFriendlyDeviceName);
            const auto trim = friendly.find_first_not_of(L" \t\r\n");
            if (trim == std::wstring::npos) continue;
            const auto end = friendly.find_last_not_of(L" \t\r\n");
            friendly = friendly.substr(trim, end - trim + 1);
            if (friendly.find(L"Generic") != std::wstring::npos) continue;
            result.emplace_back(std::wstring(source.viewGdiDeviceName), std::move(friendly));
        }
        return result;
    }

    std::wstring FormatDisplayOption(OsmiumDisplayInfo const& display, FriendlyMonitorNames const& friendlyNames)
    {
        std::wstring name = DecodeUtf8(display.name, sizeof(display.name));
        const auto gdiName = ExtractGdiDeviceName(name);
        std::wstring friendly;
        for (auto const& [device, value] : friendlyNames)
            if (EqualInsensitive(device, gdiName)) { friendly = value; break; }
        const std::wstring number = std::to_wstring(display.index + 1);
        const std::wstring width = std::to_wstring(display.width);
        const std::wstring height = std::to_wstring(display.height);
        const std::wstring refresh = std::to_wstring(display.refreshRate);
        const std::wstring primary = display.isPrimary ? LocalizationService::GetString(L"Host_PrimaryTag") : L"";
        if (!friendly.empty())
        {
            const std::array<std::wstring, 6> args{number, friendly, width, height, refresh, primary};
            return LocalizationService::Format(L"Host_DisplayItemNamedFmt", args);
        }
        const std::array<std::wstring, 5> args{number, width, height, refresh, primary};
        return LocalizationService::Format(L"Host_DisplayItemSimpleFmt", args);
    }
}
