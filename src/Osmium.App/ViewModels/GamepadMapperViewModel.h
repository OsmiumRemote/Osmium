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
        int32_t SelectedIndex() const noexcept { return selected_; }
        void SelectedIndex(int32_t value);
        hstring SelectedGamepadDescription() const;
        hstring MappingText() const { return mappingText_; }
        void MappingText(hstring const& value);
        hstring Status() const { return status_; }
        Microsoft::UI::Xaml::Visibility StatusVisibility() const;
        hstring BindingHint() const;
        Microsoft::UI::Xaml::Visibility ListeningVisibility() const;
        Microsoft::UI::Xaml::Visibility SwapVisibility() const;
        int32_t LanguageRevision() const noexcept { return languageRevision_; }
        int32_t BindingRevision() const noexcept { return bindingRevision_; }
        int32_t VisualRevision() const noexcept { return visualRevision_; }
        bool MultiController() const noexcept { return settings_.MultiController; }
        void MultiController(bool value);
        bool SwapFaceButtons() const noexcept { return settings_.SwapFaceButtons; }
        void SwapFaceButtons(bool value);
        bool GamepadMouse() const noexcept { return settings_.GamepadMouse; }
        void GamepadMouse(bool value);
        bool BackgroundGamepad() const noexcept { return settings_.BackgroundGamepad; }
        void BackgroundGamepad(bool value);
        double LeftStickX() const noexcept { return motion_[0]; }
        double LeftStickY() const noexcept { return motion_[1]; }
        double RightStickX() const noexcept { return motion_[2]; }
        double RightStickY() const noexcept { return motion_[3]; }
        double LeftTriggerWidth() const noexcept { return motion_[4]; }
        double RightTriggerWidth() const noexcept { return motion_[5]; }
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

        ::Osmium::Core::OsmiumSettings settings_{};
        Windows::Foundation::Collections::IObservableVector<Windows::Foundation::IInspectable> gamepads_{single_threaded_observable_vector<Windows::Foundation::IInspectable>()};
        std::vector<OsmiumGamepadInfo> devices_;
        std::map<std::wstring, std::wstring, std::less<>> bindings_;
        std::map<std::wstring, int, std::less<>> visualStates_;
        std::array<double, 6> motion_{};
        OsmiumGamepadLiveState baseline_{};
        hstring mappingText_;
        hstring status_;
        std::wstring listening_;
        int32_t selected_{-1};
        int32_t languageRevision_{};
        int32_t bindingRevision_{};
        int32_t visualRevision_{};
        bool refreshing_{};
        bool active_{};
        bool dark_{};
        Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
        event_token tickToken_{};
        Microsoft::UI::Xaml::Media::Brush card_{nullptr}, border_{nullptr}, brand_{nullptr}, primary_{nullptr}, pressed_{nullptr}, pressedText_{nullptr};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> changed_;
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> behaviorChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct GamepadMapperViewModel : GamepadMapperViewModelT<GamepadMapperViewModel, implementation::GamepadMapperViewModel> {};
}
