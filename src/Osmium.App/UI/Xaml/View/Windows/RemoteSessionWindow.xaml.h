#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Controls.Primitives;
import winrt.Microsoft.UI.Xaml.Input;
import winrt.Osmium.ViewModels;
import winrt.Osmium.UI.Xaml.Control;
import Osmium.Core.EmbeddedClientSession;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.HostSessionStatus;
import Osmium.Core.SessionMouseCapture;
import winrt.Microsoft.UI.Input;
#include "UI/Xaml/View/Windows/RemoteSessionWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct RemoteSessionWindow : RemoteSessionWindowT<RemoteSessionWindow>
    {
        RemoteSessionWindow();
        bool AttachSession(hstring const& sessionId);
        winrt::Osmium::ViewModels::RemoteSessionViewModel ViewModel() const
        {
            return viewModel_;
        }

        void Root_Loaded(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Video_SizeChanged(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::SizeChangedEventArgs const&);
        void SessionMenu_Opening(winrt::Windows::Foundation::IInspectable const&, winrt::Windows::Foundation::IInspectable const&);
        void SessionMenu_Closed(winrt::Windows::Foundation::IInspectable const&, winrt::Windows::Foundation::IInspectable const&);
        void AuxFeatures_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void MouseMode_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ToggleCapture_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Input_PointerEntered(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void HostHdr_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void PrivacyScreen_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void DisplayMode_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Rotate_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Vsync_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void VideoOptions_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Fps_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Mute_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void VirtualAudio_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void KeyboardMapping_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void VirtualKeyboard_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void SystemAction_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void CopyStats_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Fullscreen_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void FullscreenReveal_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void FullscreenCollapse_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void FullscreenCorner_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void FullscreenBar_PointerEntered(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void FullscreenBar_PointerExited(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Disconnect_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        winrt::fire_and_forget SendText_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Volume_Changed(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs const&);
        void Input_PointerPressed(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerReleased(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerMoved(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerWheelChanged(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerCaptureLost(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_KeyDown(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void Input_KeyUp(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void Input_LostFocus(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        void Start();
        void Stop() noexcept;
        void Tick();
        void Resize();
        bool RestoreWindowPlacement(::Osmium::Core::RemoteSessionWindowSize const& placement, bool recenter);
        void CaptureWindowPlacement();
        void CollapseFullscreenBar();
        void UpdateFullscreenBarCorner();
        void ScheduleFullscreenBarHide();
        void ApplyVolume();
        void ApplyVirtualAudio();
        void RefreshLocalMicMenu();
        void ApplyVideoOptions();
        void RefreshFrameRateMenu();
        void RefreshResolutionMenu();
        void UpdateNativeResolution(int width, int height);
        void UpdateEffectiveFps();
        void ReleaseInput();
        void UpdateMouseCapture();
        void UpdateAuxFeatures(::Osmium::Core::EmbeddedClientSession::Snapshot const& snapshot);
        void ReleaseMouseCapture(bool pause = false);
        void ApplyRemoteCursor();
        void RestoreSmartCursor();
        void ApplyMouseMode();
        bool HandleShortcut(std::uint16_t key, bool down);
        bool HasInputFocus();
        void ForwardPointer(Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void ForwardKey(Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&, bool down);
        void SaveProfile(bool rememberLocalMic = false, bool rememberScale = false) noexcept;
        void ApplyHostStatus(::Osmium::Core::HostSessionStatus status);
        void RefreshHostMenus();
        void UpdateHostControlState();
        bool CanChangeHostDisplay() const noexcept;
        void SwitchDisplay(int index);
        void SetHostDisplaySetting(int setting, int value, std::uint32_t token, int index);
        winrt::Windows::Foundation::Rect VideoViewport();
        bool BeginPan(winrt::Windows::Foundation::Point point);
        bool ContinuePan(winrt::Windows::Foundation::Point point);
        void ResetPan();
        bool CanInput() const noexcept;

        winrt::Osmium::ViewModels::RemoteSessionViewModel viewModel_;
        std::shared_ptr<::Osmium::Core::EmbeddedClientSession> session_;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{ nullptr };
        ::Osmium::Core::Engine::ClientProfile profile_;
        std::chrono::steady_clock::time_point startTime_;
        std::map<uint16_t, std::pair<uint16_t, uint16_t>> pressedKeys_;
        ::Osmium::Core::SessionMouseCapture mouseCapture_;
        std::chrono::steady_clock::time_point smartMouseReceived_{};
        std::uint64_t smartMouseSequence_{};
        std::uint64_t transferRevision_{};
        std::chrono::steady_clock::time_point transferExpires_{};
        std::map<int, winrt::Microsoft::UI::Input::InputCursor> cursorCache_;
        winrt::Microsoft::UI::Input::InputCursor blankCursor_{ nullptr };
        std::set<std::uint16_t> shortcutKeys_;
        int cursorShape_{ -1 }, appliedCursorShape_{ -2 };
        bool capturePaused_{}, captureVisualActive_{}, firstFrame_{}, linkInterrupted_{};
        std::string lastHostStatus_, lastSystemDisplay_;
        ::Osmium::Core::HostSessionStatus hostStatus_;
        std::optional<::Osmium::Core::HostSystemDisplayStatus> systemDisplay_;
        std::chrono::steady_clock::time_point displaySwitchStarted_{}, noticeExpires_{};
        int pendingDisplayIndex_{ -1 }, savedDisplayIndex_{ -1 };
        float panX_{}, panY_{};
        winrt::Windows::Foundation::Point panLast_{};
        bool panning_{}, menuOpen_{}, restoredDisplay_{};
        bool hostStatusReceived_{};
        int displayMode_{};
        int quarterTurns_{};
        int keyboardMapping_{};
        int videoWidth_{};
        int videoHeight_{};
        int previousVolume_{ 100 };
        int fpsPreference_{ 60 };
        int scalePercent_{ 100 };
        int nativeWidth_{ 1920 };
        int nativeHeight_{ 1080 };
        bool nativeResolutionKnown_{};
        bool hasFpsOverride_{};
        bool autoAdjustBitrate_{};
        int preferredBitrateKbps_{};
        int localRefreshRate_{};
        std::chrono::steady_clock::time_point localRefreshUntil_{};
        float lastScale_{};
        int lastWidth_{};
        int lastHeight_{};
        bool loaded_{};
        bool started_{};
        bool closed_{};
        bool focused_{ true };
        bool fullscreen_{};
        bool trackingWindowPlacement_{};
        bool fullscreenBarOnLeft_{};
        bool pointerInFullscreenBar_{};
        std::optional<std::chrono::steady_clock::time_point> fullscreenBarHideAt_;
        std::optional<::Osmium::Core::RemoteSessionWindowSize> lastWindowPlacement_;
        bool physicalKeyboard_{};
        bool preferVirtualKeyboard_{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct RemoteSessionWindow : RemoteSessionWindowT<RemoteSessionWindow, implementation::RemoteSessionWindow>
    {
    };
}
