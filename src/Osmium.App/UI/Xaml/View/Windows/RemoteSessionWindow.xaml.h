#pragma once

import std;
import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Controls.Primitives;
import winrt.Microsoft.UI.Xaml.Input;
import winrt.Osmium.ViewModels;
import winrt.Osmium.UI.Xaml.Control;
import Osmium.Core.EmbeddedClientSession;
#include "UI/Xaml/View/Windows/RemoteSessionWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct RemoteSessionWindow : RemoteSessionWindowT<RemoteSessionWindow>
    {
        RemoteSessionWindow();
        bool AttachSession(hstring const& sessionId);
        winrt::Osmium::ViewModels::RemoteSessionViewModel ViewModel() const { return viewModel_; }

        void Root_Loaded(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Video_SizeChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::SizeChangedEventArgs const&);
        void SessionMenu_Opening(Windows::Foundation::IInspectable const&, Windows::Foundation::IInspectable const&);
        void DisplayMode_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Rotate_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Vsync_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void VideoOptions_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Fps_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Mute_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void VirtualAudio_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void KeyboardMapping_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void VirtualKeyboard_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void SystemAction_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void CopyStats_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Fullscreen_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Disconnect_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        winrt::fire_and_forget SendText_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Volume_Changed(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs const&);
        void Input_PointerPressed(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerReleased(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerMoved(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerWheelChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_PointerCaptureLost(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void Input_KeyDown(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void Input_KeyUp(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void Input_LostFocus(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        void Start();
        void Stop() noexcept;
        void Tick();
        void Resize();
        void ApplyVolume();
        void ApplyVideoOptions();
        void ReleaseInput();
        void ForwardPointer(Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void ForwardKey(Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&, bool down);
        void SaveProfile() noexcept;
        bool CanInput() const noexcept;

        winrt::Osmium::ViewModels::RemoteSessionViewModel viewModel_;
        std::shared_ptr<::Osmium::Core::EmbeddedClientSession> session_;
        Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
        ::Osmium::Core::Engine::ClientProfile profile_;
        std::chrono::steady_clock::time_point startTime_;
        std::map<uint16_t, std::pair<uint16_t, uint16_t>> pressedKeys_;
        std::string lastHostStatus_;
        int displayMode_{};
        int quarterTurns_{};
        int keyboardMapping_{};
        int videoWidth_{};
        int videoHeight_{};
        int previousVolume_{100};
        float lastScale_{};
        int lastWidth_{};
        int lastHeight_{};
        bool loaded_{};
        bool started_{};
        bool closed_{};
        bool focused_{true};
        bool fullscreen_{};
        bool physicalKeyboard_{};
        bool preferVirtualKeyboard_{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct RemoteSessionWindow : RemoteSessionWindowT<RemoteSessionWindow, implementation::RemoteSessionWindow> {};
}
