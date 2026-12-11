export module Osmium.Core.HostSessionStatus;

import std;
import winrt_base;
import winrt.Windows.Data.Json;

export namespace Osmium::Core
{
    struct HostDisplayStatus final
    {
        int Index{-1}, Width{}, Height{}, RefreshRate{};
        std::optional<int> Left, Top;
        bool IsPrimary{};
        std::wstring Name, DeviceName;
        bool operator==(HostDisplayStatus const&) const = default;
    };

    struct HostSystemDisplayStatus final
    {
        int Index{-1}, Scale{}, RefreshRate{}, Orientation{};
        std::uint32_t Token{};
        bool HdrSupported{}, HdrEnabled{};
        std::vector<int> Scales, RefreshRates, Orientations;
        bool operator==(HostSystemDisplayStatus const&) const = default;
    };

    struct HostSmartMouseStatus final
    {
        std::uint64_t Sequence{};
        int DisplayIndex{-1}, Mode{}, Visibility{};
        std::optional<float> X, Y;
    };

    enum class SessionVirtualDisplayResult : int
    {
        None = 0, Created, Removed, InvalidMode, DriverUnavailable, Failed, Restricted
    };

    struct HostSessionVirtualDisplayStatus final
    {
        int Index{-1}, Width{}, Height{}, RefreshRate{};
        std::uint32_t RequestId{};
        SessionVirtualDisplayResult Result{};
        bool Ready{}, StreamFailed{};
    };

    struct HostDesktopPairStatus final
    {
        bool Available{}, Active{};
        std::uint32_t RequestId{};
    };

    struct HostSessionStatus final
    {
        int ActiveDisplayIndex{-1}, NativeWidth{}, NativeHeight{}, StreamWidth{}, StreamHeight{};
        int Fps{}, BitrateKbps{}, MouseMode{}, TransportRoute{};
        bool ScreenLocked{}, SecureDesktopActive{}, HostHdrEnabled{}, Hdr{}, Yuv444{};
        bool InputAllowed{true}, PhysicalKeyboard{}, VirtualKeyboardAllowed{};
        bool VirtualSpeakerActive{}, VirtualMicActive{}, TouchInput{}, ExtendedDisplay{};
        bool AllowDriverManagement{}, AllowPrivacyScreen{}, PrivacyScreenActive{}, HasUsbIpDriver{};
        std::uint32_t LastActionSequence{};
        std::wstring LastAction;
        std::vector<HostDisplayStatus> Displays;
        std::optional<HostSmartMouseStatus> SmartMouse;
        std::optional<HostDesktopPairStatus> DesktopPair;
        std::optional<HostSessionVirtualDisplayStatus> SessionVirtualDisplay;
        bool RequiresSecureDesktopInput() const noexcept { return ScreenLocked || SecureDesktopActive; }
    };

    namespace HostStatusJson
    {
        using winrt::Windows::Data::Json::JsonObject;
        using winrt::Windows::Data::Json::JsonValueType;

        inline int Number(JsonObject const& object, std::wstring_view name, int fallback = 0)
        {
            const auto n = object.GetNamedNumber(winrt::hstring(name), fallback);
            return std::isfinite(n) && n >= std::numeric_limits<int>::min() && n <= std::numeric_limits<int>::max()
                ? static_cast<int>(n) : fallback;
        }

        inline std::uint32_t UInt32(JsonObject const& object, std::wstring_view name)
        {
            const auto n = object.GetNamedNumber(winrt::hstring(name), 0);
            return std::isfinite(n) && n >= 0 && n <= std::numeric_limits<std::uint32_t>::max() ? static_cast<std::uint32_t>(n) : 0;
        }

        inline std::vector<int> Options(JsonObject const& object, std::wstring_view key, int low, int high)
        {
            std::vector<int> result;
            auto array = object.GetNamedArray(winrt::hstring(key), nullptr);
            if (!array) return result;
            for (auto const& entry : array)
            {
                if (entry.ValueType() != JsonValueType::Number) continue;
                const auto n = entry.GetNumber();
                if (!std::isfinite(n) || n < low || n > high || std::trunc(n) != n) continue;
                const auto value = static_cast<int>(n);
                if (std::ranges::find(result, value) == result.end()) result.push_back(value);
            }
            std::ranges::sort(result);
            return result;
        }

        inline std::optional<HostSystemDisplayStatus> ParseSystemDisplay(std::string_view json)
        {
            try
            {
                JsonObject root{nullptr};
                if (!JsonObject::TryParse(winrt::to_hstring(json), root)) return std::nullopt;
                auto object = root.GetNamedObject(L"systemDisplay", nullptr);
                if (!object) return std::nullopt;
                HostSystemDisplayStatus result;
                result.Index = Number(object, L"index", -1);
                result.Token = UInt32(object, L"token");
                result.Scale = Number(object, L"scale");
                result.RefreshRate = Number(object, L"refreshRate");
                result.Orientation = Number(object, L"orientation");
                result.HdrSupported = object.GetNamedBoolean(L"hdrSupported", false);
                result.HdrEnabled = object.GetNamedBoolean(L"hdrEnabled", false);
                result.Scales = Options(object, L"scales", 50, 1000);
                result.RefreshRates = Options(object, L"refreshRates", 1, 1000);
                result.Orientations = Options(object, L"orientations", 0, 3);
                return result;
            }
            catch (...) { return std::nullopt; }
        }

        inline std::optional<HostSessionStatus> Parse(std::string_view json)
        {
            try
            {
                JsonObject root{nullptr};
                if (!JsonObject::TryParse(winrt::to_hstring(json), root) || !root.HasKey(L"activeDisplayIndex")) return std::nullopt;
                HostSessionStatus result;
                result.ActiveDisplayIndex = Number(root, L"activeDisplayIndex", -1);
                result.NativeWidth = Number(root, L"nativeWidth");
                result.NativeHeight = Number(root, L"nativeHeight");
                result.StreamWidth = Number(root, L"streamWidth");
                result.StreamHeight = Number(root, L"streamHeight");
                result.Fps = Number(root, L"fps");
                result.BitrateKbps = Number(root, L"bitrateKbps");
                result.MouseMode = Number(root, L"mouseMode");
                result.TransportRoute = Number(root, L"transportRoute");
                result.ScreenLocked = root.GetNamedBoolean(L"screenLocked", false);
                result.SecureDesktopActive = root.GetNamedBoolean(L"secureDesktopActive", false);
                result.HostHdrEnabled = root.GetNamedBoolean(L"hostHdrEnabled", false);
                result.Hdr = root.GetNamedBoolean(L"hdr", false);
                result.Yuv444 = root.GetNamedBoolean(L"yuv444", false);
                result.VirtualSpeakerActive = root.GetNamedBoolean(L"virtualSpeakerActive", false);
                result.VirtualMicActive = root.GetNamedBoolean(L"virtualMicActive", false);
                result.TouchInput = root.GetNamedBoolean(L"touchInput", false);
                result.ExtendedDisplay = root.GetNamedBoolean(L"extendedDisplay", false);
                result.AllowDriverManagement = root.GetNamedBoolean(L"allowRemoteDriverMgmt", false);
                result.AllowPrivacyScreen = root.GetNamedBoolean(L"allowPrivacyScreen", false);
                result.PrivacyScreenActive = root.GetNamedBoolean(L"privacyScreenActive", false);
                result.HasUsbIpDriver = root.GetNamedBoolean(L"hasUsbIpDriver", false);
                result.LastActionSequence = UInt32(root, L"lastActionSeq");
                result.LastAction = root.GetNamedString(L"lastAction", L"");
                if (auto pair = root.GetNamedObject(L"desktopPair", nullptr))
                {
                    HostDesktopPairStatus state;
                    state.Available = pair.GetNamedBoolean(L"available", false);
                    state.Active = pair.GetNamedBoolean(L"active", false);
                    state.RequestId = UInt32(pair, L"requestId");
                    result.DesktopPair = state;
                }
                if (auto keyboard = root.GetNamedObject(L"keyboard", nullptr))
                {
                    result.PhysicalKeyboard = Number(keyboard, L"protocol") == 1;
                    result.InputAllowed = keyboard.GetNamedBoolean(L"inputAllowed", true);
                    result.VirtualKeyboardAllowed = keyboard.GetNamedBoolean(L"virtualAllowed", false);
                }
                if (auto display = root.GetNamedObject(L"sessionVirtualDisplay", nullptr))
                {
                    HostSessionVirtualDisplayStatus info;
                    info.Index = Number(display, L"index", -1);
                    info.Width = Number(display, L"width");
                    info.Height = Number(display, L"height");
                    info.RefreshRate = Number(display, L"refreshRate");
                    info.RequestId = UInt32(display, L"requestId");
                    const auto code = Number(display, L"result");
                    if (code >= 0 && code <= static_cast<int>(SessionVirtualDisplayResult::Restricted))
                        info.Result = static_cast<SessionVirtualDisplayResult>(code);
                    info.Ready = display.GetNamedBoolean(L"ready", false);
                    info.StreamFailed = display.GetNamedBoolean(L"streamFailed", false);
                    result.SessionVirtualDisplay = info;
                }
                if (auto smart = root.GetNamedObject(L"smartMouse", nullptr))
                {
                    HostSmartMouseStatus mouse;
                    const auto sequence = smart.GetNamedNumber(L"sequence", 0);
                    if (std::isfinite(sequence) && sequence >= 0 && sequence <= 9007199254740991.0)
                        mouse.Sequence = static_cast<std::uint64_t>(sequence);
                    mouse.DisplayIndex = Number(smart, L"displayIndex", -1);
                    mouse.Mode = Number(smart, L"mode", -1);
                    mouse.Visibility = Number(smart, L"visibility", -1);
                    const auto x = smart.GetNamedNumber(L"x", -1), y = smart.GetNamedNumber(L"y", -1);
                    if (std::isfinite(x) && std::isfinite(y) && x >= 0 && x <= 1 && y >= 0 && y <= 1)
                    {
                        mouse.X = static_cast<float>(x);
                        mouse.Y = static_cast<float>(y);
                    }
                    if (mouse.DisplayIndex >= 0 && mouse.Mode >= 0 && mouse.Mode <= 2 &&
                        mouse.Visibility >= 0 && mouse.Visibility <= 2) result.SmartMouse = mouse;
                }
                if (auto displays = root.GetNamedArray(L"displays", nullptr))
                {
                    for (auto const& value : displays)
                    {
                        if (result.Displays.size() >= 8 || value.ValueType() != JsonValueType::Object) break;
                        auto display = value.GetObject();
                        HostDisplayStatus item;
                        item.Index = Number(display, L"index", -1);
                        item.Width = Number(display, L"width");
                        item.Height = Number(display, L"height");
                        item.RefreshRate = Number(display, L"refreshRate");
                        if (display.HasKey(L"left")) item.Left = Number(display, L"left");
                        if (display.HasKey(L"top")) item.Top = Number(display, L"top");
                        item.IsPrimary = display.GetNamedBoolean(L"isPrimary", false);
                        item.Name = display.GetNamedString(L"name", L"");
                        item.DeviceName = display.GetNamedString(L"deviceName", L"");
                        if (item.Index >= 0 && item.Width > 0 && item.Height > 0) result.Displays.push_back(std::move(item));
                    }
                }
                return result;
            }
            catch (...) { return std::nullopt; }
        }
    }
}
