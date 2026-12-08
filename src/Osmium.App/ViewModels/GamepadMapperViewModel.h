#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Microsoft.UI.Dispatching;
import Osmium.Core.NativeEngineApi;
import Osmium.Core.OsmiumSettings;
#include "ViewModels/GamepadMapperViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct GamepadMapperViewModel : GamepadMapperViewModelT<GamepadMapperViewModel>
    {
        GamepadMapperViewModel();
        ~GamepadMapperViewModel();
        Windows::Foundation::Collections::IObservableVector<Windows::Foundation::IInspectable> Gamepads() const;
        int32_t SelectedIndex() const noexcept { return m_selected; }
        void SelectedIndex(int32_t value);
        hstring SelectedGamepadDescription() const;
        hstring MappingText() const { return m_mappingText; }
        void MappingText(hstring const& value);
        hstring Status() const { return m_status; }
        Microsoft::UI::Xaml::Visibility StatusVisibility() const;
        hstring BindingHint() const;
        Microsoft::UI::Xaml::Visibility ListeningVisibility() const;
        Microsoft::UI::Xaml::Visibility SwapVisibility() const;
        int32_t LanguageRevision() const noexcept { return m_languageRevision; }
        int32_t BindingRevision() const noexcept { return m_bindingRevision; }
        int32_t VisualRevision() const noexcept { return m_visualRevision; }
        bool MultiController() const noexcept { return m_settings.MultiController; }
        void MultiController(bool value);
        bool SwapFaceButtons() const noexcept { return m_settings.SwapFaceButtons; }
        void SwapFaceButtons(bool value);
        bool GamepadMouse() const noexcept { return m_settings.GamepadMouse; }
        void GamepadMouse(bool value);
        bool BackgroundGamepad() const noexcept { return m_settings.BackgroundGamepad; }
        void BackgroundGamepad(bool value);
        double LeftStickX() const noexcept { return m_motion[0]; }
        double LeftStickY() const noexcept { return m_motion[1]; }
        double RightStickX() const noexcept { return m_motion[2]; }
        double RightStickY() const noexcept { return m_motion[3]; }
        double LeftTriggerWidth() const noexcept { return m_motion[4]; }
        double RightTriggerWidth() const noexcept { return m_motion[5]; }
        hstring Localize(hstring const& key, int32_t revision) const;
        hstring TokenLabel(hstring const& key, int32_t revision) const;
        hstring FaceLabel(hstring const& key, bool swapped, int32_t revision) const;
        Microsoft::UI::Xaml::Media::Brush PartBackground(hstring const& key, int32_t revision) const;
        Microsoft::UI::Xaml::Media::Brush PartBorder(hstring const& key, int32_t revision) const;
        Microsoft::UI::Xaml::Media::Brush PartForeground(hstring const& key, int32_t revision) const;
        void Activate();
        void Deactivate();
        void RefreshGamepads();
        void SetDarkTheme(bool dark);
        void BeginBinding(hstring const& key);
        void CancelBinding();
        void ClearBinding();
        void ApplyMapping();
        bool ResetMapping();
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
        event_token BehaviorChanged(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void BehaviorChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        void SetStatus(std::wstring_view value);
        void SetListening(std::wstring_view key);
        void RebuildMapping();
        void ResetDefaults();
        void BindingsChanged();
        void Poll();
        void UpdateVisuals(OsmiumGamepadLiveState const& state, bool connected);
        void SaveBehavior(bool ::Osmium::Core::OsmiumSettings::* field, bool value, hstring const& property);
        bool ApplyCurrentMapping();
        OsmiumGamepadInfo const* SelectedGamepad() const noexcept;
        std::wstring Capture(OsmiumGamepadLiveState const& state) const;
        double ReadAxis(std::wstring_view key, OsmiumGamepadLiveState const& state) const;
        double ReadTrigger(std::wstring_view key, OsmiumGamepadLiveState const& state) const;
        bool IsPressed(std::wstring_view key, OsmiumGamepadLiveState const& state) const;
        int PartState(std::wstring_view key) const;
        std::wstring_view Token(std::wstring_view key) const;

        ::Osmium::Core::OsmiumSettings m_settings{};
        Windows::Foundation::Collections::IObservableVector<Windows::Foundation::IInspectable> m_gamepads{single_threaded_observable_vector<Windows::Foundation::IInspectable>()};
        std::vector<OsmiumGamepadInfo> m_devices;
        std::map<std::wstring, std::wstring, std::less<>> m_bindings;
        std::map<std::wstring, int, std::less<>> m_visualStates;
        std::array<double, 6> m_motion{};
        OsmiumGamepadLiveState m_baseline{};
        hstring m_mappingText;
        hstring m_status;
        std::wstring m_listening;
        int32_t m_selected{-1};
        int32_t m_languageRevision{};
        int32_t m_bindingRevision{};
        int32_t m_visualRevision{};
        bool m_refreshing{};
        bool m_active{};
        bool m_dark{};
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_timer{nullptr};
        event_token m_tickToken{};
        Microsoft::UI::Xaml::Media::Brush m_card{nullptr}, m_border{nullptr}, m_brand{nullptr}, m_primary{nullptr}, m_pressed{nullptr}, m_pressedText{nullptr};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_changed;
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_behaviorChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct GamepadMapperViewModel : GamepadMapperViewModelT<GamepadMapperViewModel, implementation::GamepadMapperViewModel> {};
}
