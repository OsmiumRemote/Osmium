#include "XamlWorkaround.h"
#include "ViewModels/GamepadMapperViewModel.h"
#if __has_include("ViewModels/GamepadMapperViewModel.g.cpp")
#include "ViewModels/GamepadMapperViewModel.g.cpp"
#endif

import winrt.Windows.UI;
import winrt.Microsoft.UI.Xaml.Media;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.SettingsService;

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Microsoft::UI::Xaml::Media;
    using namespace Windows::Foundation;
    using ::Osmium::Core::Engine;
    using ::Osmium::Core::LocalizationService;
    using ::Osmium::Core::SettingsService;

    namespace
    {
        struct MappingEntry { std::wstring_view key, token, label; };
        constexpr std::array defaults{
            MappingEntry{L"a", L"b0", L"Gamepad_Part_A"},
            MappingEntry{L"b", L"b1", L"Gamepad_Part_B"},
            MappingEntry{L"x", L"b2", L"Gamepad_Part_X"},
            MappingEntry{L"y", L"b3", L"Gamepad_Part_Y"},
            MappingEntry{L"leftshoulder", L"b4", L"Gamepad_Part_LB"},
            MappingEntry{L"rightshoulder", L"b5", L"Gamepad_Part_RB"},
            MappingEntry{L"back", L"b6", L"Gamepad_Part_Back"},
            MappingEntry{L"start", L"b7", L"Gamepad_Part_Start"},
            MappingEntry{L"guide", L"b8", L"Gamepad_Part_Guide"},
            MappingEntry{L"leftstick", L"b9", L"Gamepad_Part_LS"},
            MappingEntry{L"rightstick", L"b10", L"Gamepad_Part_RS"},
            MappingEntry{L"dpup", L"h0.1", L"Gamepad_Part_Up"},
            MappingEntry{L"dpright", L"h0.2", L"Gamepad_Part_Right"},
            MappingEntry{L"dpdown", L"h0.4", L"Gamepad_Part_Down"},
            MappingEntry{L"dpleft", L"h0.8", L"Gamepad_Part_Left"},
            MappingEntry{L"leftx", L"a0", L"Gamepad_Part_LX"},
            MappingEntry{L"lefty", L"a1", L"Gamepad_Part_LY"},
            MappingEntry{L"rightx", L"a2", L"Gamepad_Part_RX"},
            MappingEntry{L"righty", L"a3", L"Gamepad_Part_RY"},
            MappingEntry{L"lefttrigger", L"a4", L"Gamepad_Part_LT"},
            MappingEntry{L"righttrigger", L"a5", L"Gamepad_Part_RT"}
        };

        std::wstring NativeText(char const* data, size_t capacity)
        {
            const auto end = std::find(data, data + capacity, '\0');
            return std::wstring(winrt::to_hstring(std::string_view(data, end)));
        }

        int Number(std::wstring_view text, int limit)
        {
            if (text.empty()) return -1;
            int value{};
            for (auto ch : text)
            {
                if (ch < L'0' || ch > L'9') return -1;
                value = value * 10 + static_cast<int>(ch - L'0');
                if (value >= limit) return -1;
            }
            return value;
        }

        bool ButtonDown(OsmiumGamepadLiveState const& state, int index)
        {
            return index >= 0 && (static_cast<uint32_t>(state.buttonsMask) & (uint32_t{1} << index)) != 0;
        }

        bool IsAxis(std::wstring_view key)
        {
            return key == L"leftx" || key == L"lefty" || key == L"rightx" || key == L"righty" || key == L"lefttrigger" || key == L"righttrigger";
        }

        std::wstring PartName(std::wstring_view key)
        {
            for (auto const& entry : defaults)
                if (entry.key == key) return LocalizationService::GetString(entry.label);
            return std::wstring(key);
        }

        Visibility Visible(bool value) { return value ? Visibility::Visible : Visibility::Collapsed; }
        Brush Color(uint8_t a, uint8_t r, uint8_t g, uint8_t b) { return SolidColorBrush(Windows::UI::Color{a, r, g, b}); }
    }

    GamepadMapperViewModel::GamepadMapperViewModel()
    {
        ResetDefaults();
        RebuildMapping();
        SetDarkTheme(false);
    }

    GamepadMapperViewModel::~GamepadMapperViewModel()
    {
        if (timer_) timer_.Stop();
    }

    void GamepadMapperViewModel::Notify(hstring const& name) { changed_(*this, PropertyChangedEventArgs{name}); }
    event_token GamepadMapperViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return changed_.add(handler); }
    void GamepadMapperViewModel::PropertyChanged(event_token const& token) noexcept { changed_.remove(token); }
    event_token GamepadMapperViewModel::BehaviorChanged(EventHandler<IInspectable> const& handler) { return behaviorChanged_.add(handler); }
    void GamepadMapperViewModel::BehaviorChanged(event_token const& token) noexcept { behaviorChanged_.remove(token); }

    Windows::Foundation::Collections::IObservableVector<IInspectable> GamepadMapperViewModel::Gamepads() const { return gamepads_; }
    hstring GamepadMapperViewModel::Localize(hstring const& key, int32_t) const { return hstring(LocalizationService::GetString(key)); }
    Visibility GamepadMapperViewModel::StatusVisibility() const { return Visible(!status_.empty()); }
    Visibility GamepadMapperViewModel::ListeningVisibility() const { return Visible(!listening_.empty()); }
    Visibility GamepadMapperViewModel::SwapVisibility() const { return Visible(settings_.SwapFaceButtons); }

    void GamepadMapperViewModel::SetStatus(std::wstring_view value)
    {
        status_ = hstring(value);
        Notify(L"Status");
        Notify(L"StatusVisibility");
    }

    void GamepadMapperViewModel::MappingText(hstring const& value)
    {
        if (mappingText_ == value) return;
        mappingText_ = value;
        Notify(L"MappingText");
    }

    hstring GamepadMapperViewModel::BindingHint() const
    {
        if (listening_.empty()) return hstring(LocalizationService::GetString(L"Gamepad_BindHintIdle"));
        const std::array args{PartName(listening_)};
        return hstring(LocalizationService::Format(L"Gamepad_BindListening", args));
    }

    OsmiumGamepadInfo const* GamepadMapperViewModel::SelectedGamepad() const noexcept
    {
        return selected_ >= 0 && static_cast<size_t>(selected_) < devices_.size() ? &devices_[selected_] : nullptr;
    }

    hstring GamepadMapperViewModel::SelectedGamepadDescription() const
    {
        auto device = SelectedGamepad();
        if (!device) return hstring(LocalizationService::GetString(L"Gamepad_NoPadTip"));
        const std::array args{NativeText(device->guid, std::size(device->guid)), std::to_wstring(device->buttonCount), std::to_wstring(device->axisCount), std::to_wstring(device->hatCount)};
        return hstring(LocalizationService::Format(L"Gamepad_MetaFmt", args));
    }

    void GamepadMapperViewModel::Activate()
    {
        if (active_) return;
        active_ = true;
        try
        {
            settings_ = SettingsService(::Osmium::Core::ExecutableDirectory()).ReadSettings();
            Notify(L"MultiController");
            Notify(L"SwapFaceButtons");
            Notify(L"GamepadMouse");
            Notify(L"BackgroundGamepad");
            Notify(L"SwapVisibility");
            ++languageRevision_;
            Notify(L"LanguageRevision");
            Notify(L"BindingHint");
            RefreshGamepads();
            if (!timer_)
            {
                timer_ = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
                timer_.Interval(std::chrono::milliseconds(25));
                timer_.IsRepeating(true);
                tickToken_ = timer_.Tick([weak = get_weak()](auto const&, auto const&)
                {
                    if (auto self = weak.get()) self->Poll();
                });
            }
            timer_.Start();
        }
        catch (...) { SetStatus(LocalizationService::GetString(L"Gamepad_ApplyFail")); }
    }

    void GamepadMapperViewModel::Deactivate()
    {
        active_ = false;
        if (timer_) timer_.Stop();
        SetListening({});
        UpdateVisuals({}, false);
    }

    void GamepadMapperViewModel::RefreshGamepads()
    {
        SetListening({});
        auto engine = Engine::Current();
        devices_ = engine ? engine->EnumerateGamepads() : std::vector<OsmiumGamepadInfo>{};
        refreshing_ = true;
        gamepads_.Clear();
        for (auto const& device : devices_)
        {
            auto name = L"#" + std::to_wstring(device.joystickIndex) + L" " + NativeText(device.name, std::size(device.name)) + L" - " +
                LocalizationService::GetString(device.isGameController ? L"Gamepad_TypeStd" : L"Gamepad_TypeRaw");
            gamepads_.Append(box_value(hstring(name)));
        }
        refreshing_ = false;
        SelectedIndex(devices_.empty() ? -1 : 0);
        Notify(L"SelectedGamepadDescription");
        RebuildMapping();
    }

    void GamepadMapperViewModel::SelectedIndex(int32_t value)
    {
        if (refreshing_) return;
        selected_ = value >= 0 && static_cast<size_t>(value) < devices_.size() ? value : -1;
        baseline_ = {};
        SetListening({});
        Notify(L"SelectedIndex");
        Notify(L"SelectedGamepadDescription");
        RebuildMapping();
        UpdateVisuals({}, false);
    }

    void GamepadMapperViewModel::SaveBehavior(bool ::Osmium::Core::OsmiumSettings::* field, bool value, hstring const& property)
    {
        if (settings_.*field == value || !active_) return;
        try
        {
            SettingsService service(::Osmium::Core::ExecutableDirectory());
            auto updated = service.ReadSettings();
            updated.*field = value;
            service.SaveSettings(updated);
            settings_ = std::move(updated);
            Notify(property);
            Notify(L"SwapVisibility");
            behaviorChanged_(*this, nullptr);
        }
        catch (...) { Notify(property); SetStatus(LocalizationService::GetString(L"Gamepad_ApplyFail")); }
    }

    void GamepadMapperViewModel::MultiController(bool value) { SaveBehavior(&::Osmium::Core::OsmiumSettings::MultiController, value, L"MultiController"); }
    void GamepadMapperViewModel::SwapFaceButtons(bool value) { SaveBehavior(&::Osmium::Core::OsmiumSettings::SwapFaceButtons, value, L"SwapFaceButtons"); }
    void GamepadMapperViewModel::GamepadMouse(bool value) { SaveBehavior(&::Osmium::Core::OsmiumSettings::GamepadMouse, value, L"GamepadMouse"); }
    void GamepadMapperViewModel::BackgroundGamepad(bool value) { SaveBehavior(&::Osmium::Core::OsmiumSettings::BackgroundGamepad, value, L"BackgroundGamepad"); }

    void GamepadMapperViewModel::SetListening(std::wstring_view key)
    {
        listening_ = key;
        Notify(L"ListeningVisibility");
        Notify(L"BindingHint");
    }

    void GamepadMapperViewModel::BeginBinding(hstring const& key)
    {
        if (!SelectedGamepad()) return;
        if (listening_ == std::wstring_view(key)) { CancelBinding(); return; }
        SetListening(key);
        baseline_ = {};
        if (auto engine = Engine::Current()) engine->PollGamepadState(SelectedGamepad()->joystickIndex, baseline_);
        UpdateVisuals(baseline_, baseline_.connected != 0);
    }

    void GamepadMapperViewModel::CancelBinding()
    {
        SetListening({});
        SetStatus({});
        Poll();
    }

    void GamepadMapperViewModel::ClearBinding()
    {
        if (listening_.empty()) return;
        const auto key = listening_;
        bindings_.erase(key);
        SetListening({});
        BindingsChanged();
        const std::array args{PartName(key)};
        SetStatus(LocalizationService::Format(L"Gamepad_ClearedFmt", args));
        Poll();
    }

    void GamepadMapperViewModel::ResetDefaults()
    {
        bindings_.clear();
        for (auto const& entry : defaults) bindings_.emplace(entry.key, entry.token);
    }

    bool GamepadMapperViewModel::ResetMapping()
    {
        SetListening({});
        ResetDefaults();
        BindingsChanged();
        SetStatus({});
        const bool result = !SelectedGamepad() || ApplyCurrentMapping();
        if (!result) SetStatus(LocalizationService::GetString(L"Gamepad_ApplyFail"));
        Poll();
        return result;
    }

    void GamepadMapperViewModel::BindingsChanged()
    {
        ++bindingRevision_;
        Notify(L"BindingRevision");
        RebuildMapping();
    }

    void GamepadMapperViewModel::RebuildMapping()
    {
        auto device = SelectedGamepad();
        auto guid = device ? NativeText(device->guid, std::size(device->guid)) : L"030000005e040000ea02000000000000";
        auto name = device ? NativeText(device->name, std::size(device->name)) : L"Xbox Controller";
        std::replace(name.begin(), name.end(), L',', L' ');
        std::wstring result = guid + L"," + name + L",";
        for (auto const& entry : defaults)
            if (auto it = bindings_.find(entry.key); it != bindings_.end())
                result += it->first + L":" + it->second + L",";
        result += L"platform:Windows,";
        MappingText(hstring(result));
    }

    bool GamepadMapperViewModel::ApplyCurrentMapping()
    {
        try
        {
            auto text = std::wstring_view(mappingText_);
            auto first = text.find_first_not_of(L" \t\r\n");
            if (first == std::wstring_view::npos) return false;
            text = text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1);
            auto engine = Engine::Current();
            return engine && engine->AddGamepadMapping(text);
        }
        catch (...) { return false; }
    }

    void GamepadMapperViewModel::ApplyMapping()
    {
        SetStatus(LocalizationService::GetString(ApplyCurrentMapping() ? L"Gamepad_ApplyOk" : L"Gamepad_ApplyFail"));
    }

    std::wstring_view GamepadMapperViewModel::Token(std::wstring_view key) const
    {
        auto it = bindings_.find(key);
        return it == bindings_.end() ? std::wstring_view{} : std::wstring_view(it->second);
    }

    hstring GamepadMapperViewModel::TokenLabel(hstring const& key, int32_t) const
    {
        std::wstring result;
        if (key == L"leftx") result = L"LX:";
        else if (key == L"lefty") result = L"LY:";
        else if (key == L"rightx") result = L"RX:";
        else if (key == L"righty") result = L"RY:";
        auto token = Token(key);
        result += token.empty() ? std::wstring_view(L"-") : token;
        return hstring(result);
    }

    hstring GamepadMapperViewModel::FaceLabel(hstring const& key, bool swapped, int32_t) const
    {
        std::wstring name(key);
        if (swapped)
        {
            if (name == L"A") name = L"B";
            else if (name == L"B") name = L"A";
            else if (name == L"X") name = L"Y";
            else if (name == L"Y") name = L"X";
        }
        return hstring(LocalizationService::GetString(L"Gamepad_Label" + name));
    }

    std::wstring GamepadMapperViewModel::Capture(OsmiumGamepadLiveState const& state) const
    {
        const auto buttons = static_cast<uint32_t>(state.buttonsMask) & ~static_cast<uint32_t>(baseline_.buttonsMask);
        if (buttons) return L"b" + std::to_wstring(std::countr_zero(buttons));
        if (!IsAxis(listening_))
        {
            const auto hat = state.hats[0] & ~baseline_.hats[0];
            for (int direction : {1, 2, 4, 8})
                if (hat & direction) return L"h0." + std::to_wstring(direction);
        }
        for (int axis = 0; axis < 8; ++axis)
        {
            if (std::abs(static_cast<int>(state.axes[axis]) - baseline_.axes[axis]) <= 14000) continue;
            if (IsAxis(listening_)) return L"a" + std::to_wstring(axis);
            if (std::abs(static_cast<int>(state.axes[axis])) > 18000)
                return (state.axes[axis] >= 0 ? L"+a" : L"-a") + std::to_wstring(axis);
        }
        return {};
    }

    double GamepadMapperViewModel::ReadAxis(std::wstring_view key, OsmiumGamepadLiveState const& state) const
    {
        auto token = Token(key);
        const auto index = token.starts_with(L"a") ? Number(token.substr(1), 8) : -1;
        return index < 0 ? 0 : std::clamp(state.axes[index] / 32767.0, -1.0, 1.0);
    }

    double GamepadMapperViewModel::ReadTrigger(std::wstring_view key, OsmiumGamepadLiveState const& state) const
    {
        auto token = Token(key);
        if (token.starts_with(L"b")) return ButtonDown(state, Number(token.substr(1), 32)) ? 1.0 : 0.0;
        const auto index = token.starts_with(L"a") ? Number(token.substr(1), 8) : -1;
        if (index < 0) return 0;
        const int raw = state.axes[index];
        if (baseline_.axes[index] < -20000 || raw < -1500) return std::clamp((raw + 32768) / 65535.0, 0.0, 1.0);
        return std::clamp(std::abs(raw) / 32767.0, 0.0, 1.0);
    }

    bool GamepadMapperViewModel::IsPressed(std::wstring_view key, OsmiumGamepadLiveState const& state) const
    {
        auto token = Token(key);
        if (token.starts_with(L"b")) return ButtonDown(state, Number(token.substr(1), 32));
        if (token.starts_with(L"h0."))
        {
            int mask = Number(token.substr(3), 256);
            return mask > 0 && (state.hats[0] & mask) != 0;
        }
        if (token.starts_with(L"+a") || token.starts_with(L"-a"))
        {
            int index = Number(token.substr(2), 8);
            return index >= 0 && (token.front() == L'+' ? state.axes[index] > 16000 : state.axes[index] < -16000);
        }
        if (!token.starts_with(L"a")) return false;
        int index = Number(token.substr(1), 8);
        if (index < 0) return false;
        if (key == L"lefttrigger" || key == L"righttrigger") return ReadTrigger(key, state) > 0.25;
        return std::abs(static_cast<int>(state.axes[index])) > 14000;
    }

    void GamepadMapperViewModel::Poll()
    {
        if (!active_) return;
        OsmiumGamepadLiveState state{};
        auto engine = Engine::Current();
        auto device = SelectedGamepad();
        const bool connected = engine && device && engine->PollGamepadState(device->joystickIndex, state);
        if (connected && !listening_.empty())
        {
            auto captured = Capture(state);
            if (!captured.empty())
            {
                auto key = listening_;
                bindings_[key] = captured;
                SetListening({});
                BindingsChanged();
                const std::array args{PartName(key), captured};
                auto message = LocalizationService::Format(L"Gamepad_BoundFmt", args);
                if (!ApplyCurrentMapping()) message += L" - " + LocalizationService::GetString(L"Gamepad_ApplyFail");
                SetStatus(message);
            }
        }
        UpdateVisuals(state, connected);
    }

    void GamepadMapperViewModel::UpdateVisuals(OsmiumGamepadLiveState const& state, bool connected)
    {
        bool changed{};
        for (auto const& entry : defaults)
        {
            int next = connected && IsPressed(entry.key, state) ? 2 : listening_ == entry.key ? 1 : 0;
            auto& previous = visualStates_[std::wstring(entry.key)];
            if (previous != next) { previous = next; changed = true; }
        }
        if (changed) { ++visualRevision_; Notify(L"VisualRevision"); }
        std::array<double, 6> motion{};
        if (connected)
            motion = {ReadAxis(L"leftx", state) * 18, ReadAxis(L"lefty", state) * 18, ReadAxis(L"rightx", state) * 18, ReadAxis(L"righty", state) * 18,
                ReadTrigger(L"lefttrigger", state) * 84, ReadTrigger(L"righttrigger", state) * 84};
        constexpr std::array names{L"LeftStickX", L"LeftStickY", L"RightStickX", L"RightStickY", L"LeftTriggerWidth", L"RightTriggerWidth"};
        for (size_t i = 0; i < motion.size(); ++i)
            if (motion_[i] != motion[i]) { motion_[i] = motion[i]; Notify(names[i]); }
    }

    void GamepadMapperViewModel::SetDarkTheme(bool dark)
    {
        if (dark_ == dark && card_) return;
        dark_ = dark;
        card_ = dark ? Color(14, 255, 255, 255) : Color(255, 255, 255, 255);
        border_ = dark ? Color(30, 255, 255, 255) : Color(20, 0, 0, 0);
        brand_ = dark ? Color(255, 96, 205, 255) : Color(255, 0, 103, 192);
        primary_ = dark ? Color(255, 255, 255, 255) : Color(255, 0, 0, 0);
        pressed_ = dark ? Color(255, 244, 246, 250) : Color(255, 24, 28, 36);
        pressedText_ = dark ? Color(255, 20, 22, 26) : Color(255, 255, 255, 255);
        ++visualRevision_;
        Notify(L"VisualRevision");
    }

    int GamepadMapperViewModel::PartState(std::wstring_view key) const
    {
        auto it = visualStates_.find(key);
        return it == visualStates_.end() ? 0 : it->second;
    }

    Brush GamepadMapperViewModel::PartBackground(hstring const& key, int32_t) const { return PartState(key) == 2 ? pressed_ : card_; }
    Brush GamepadMapperViewModel::PartBorder(hstring const& key, int32_t) const
    {
        int state = PartState(key);
        return state == 2 ? pressed_ : state == 1 ? brand_ : border_;
    }
    Brush GamepadMapperViewModel::PartForeground(hstring const& key, int32_t) const { return PartState(key) == 2 ? pressedText_ : primary_; }
}
