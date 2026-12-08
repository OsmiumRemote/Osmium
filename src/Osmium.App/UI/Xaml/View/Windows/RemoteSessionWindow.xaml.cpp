import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Input;
import winrt.Microsoft.UI.Windowing;
import winrt.Windows.System;
import winrt.Windows.UI.Core;
import winrt.Windows.Data.Json;
import Osmium.Core.NativeEngineApi;
import Osmium.Core.Engine;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.ClipboardService;
import Osmium.Core.SettingsService;
import Osmium.Core.WindowManagerService;
#include "UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h"
#if __has_include("UI/Xaml/View/Windows/RemoteSessionWindow.g.cpp")
#include "UI/Xaml/View/Windows/RemoteSessionWindow.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using namespace Microsoft::UI::Xaml::Input;
    using namespace Windows::Foundation;
    using Microsoft::UI::Input::PointerUpdateKind;
    namespace Core = ::Osmium::Core;

    namespace
    {
        int TagValue(IInspectable const& sender)
        {
            return std::stoi(std::wstring(unbox_value<hstring>(sender.as<FrameworkElement>().Tag())));
        }

        std::pair<uint8_t, bool> ButtonEdge(PointerUpdateKind kind) noexcept
        {
            switch (kind)
            {
            case PointerUpdateKind::LeftButtonPressed: return {1, true};
            case PointerUpdateKind::MiddleButtonPressed: return {2, true};
            case PointerUpdateKind::RightButtonPressed: return {3, true};
            case PointerUpdateKind::XButton1Pressed: return {4, true};
            case PointerUpdateKind::XButton2Pressed: return {5, true};
            case PointerUpdateKind::LeftButtonReleased: return {1, false};
            case PointerUpdateKind::MiddleButtonReleased: return {2, false};
            case PointerUpdateKind::RightButtonReleased: return {3, false};
            case PointerUpdateKind::XButton1Released: return {4, false};
            case PointerUpdateKind::XButton2Released: return {5, false};
            default: return {};
            }
        }

        std::wstring FormatRoute(int route)
        {
            switch (route)
            {
            case 1: return L"Direct LAN";
            case 2: return L"Public IPv6";
            case 3: return L"Direct P2P";
            case 4: return L"Cloud relay";
            default: return L"Connecting";
            }
        }
    }

    RemoteSessionWindow::RemoteSessionWindow()
    {
        InitializeComponent();
        Closed([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->Stop();
        });
        Activated([weak = get_weak()](auto const&, WindowActivatedEventArgs const& args)
        {
            if (auto self = weak.get())
            {
                self->focused_ = args.WindowActivationState() != WindowActivationState::Deactivated;
                if (!self->focused_) self->ReleaseInput();
            }
        });
        VideoPanel().CompositionScaleChanged([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->Resize();
        });
        timer_ = DispatcherQueue().CreateTimer();
        timer_.Interval(std::chrono::milliseconds(100));
        timer_.Tick([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get())
            {
                try { self->Tick(); }
                catch (...) { self->Close(); }
            }
        });
    }

    bool RemoteSessionWindow::AttachSession(hstring const& id)
    {
        if (session_ || closed_) return false;
        session_ = Core::EmbeddedClientSession::Find(id);
        if (!session_ || session_->StopRequested()) { session_.reset(); return false; }
        profile_ = session_->Profile();
        const auto& preferences = session_->Preferences();
        viewModel_.HostTitle(hstring(session_->DeviceId()));
        Title(L"Osmium · " + viewModel_.HostTitle());
        viewModel_.InputEnabled(!session_->ViewOnly());
        viewModel_.ShowStats(profile_.showPerformanceOverlay);
        viewModel_.Volume(preferences.ClientOutputVolume);
        viewModel_.Muted(viewModel_.Volume() == 0);
        previousVolume_ = viewModel_.Volume() > 0 ? static_cast<int>(viewModel_.Volume()) : 100;
        displayMode_ = static_cast<int>(preferences.DisplayMode);
        if (auto found = preferences.RemoteSessionProfiles.find(session_->DeviceId()); found != preferences.RemoteSessionProfiles.end())
        {
            keyboardMapping_ = static_cast<int>(found->second.KeyboardMapping);
            preferVirtualKeyboard_ = found->second.PreferVirtualKeyboard;
            savedDisplayIndex_ = found->second.DisplayIndex;
        }
        VsyncItem().IsChecked(profile_.enableVsync);
        HdrItem().IsChecked(profile_.enableHdr);
        YuvItem().IsChecked(profile_.enableYuv444);
        VirtualSpeakerItem().IsChecked(profile_.enableVirtualSpeaker);
        VirtualMicItem().IsChecked(profile_.enableVirtualMic);
        VirtualKeyboardItem().IsChecked(preferVirtualKeyboard_);
        Core::ResizeWindowWithDpi(AppWindow(), *this, 1280, 800);
        Core::CenterWindowOnScreen(AppWindow(), 1280, 800);
        if (loaded_) Start();
        return true;
    }

    void RemoteSessionWindow::Root_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        loaded_ = true;
        Start();
    }

    void RemoteSessionWindow::Start()
    {
        if (!session_ || started_ || closed_) return;
        const auto scale = std::max(0.1f, VideoPanel().CompositionScaleX());
        const auto width = std::max(64, static_cast<int>(std::ceil(std::max(320.0, VideoPanel().ActualWidth()) * scale)));
        const auto height = std::max(64, static_cast<int>(std::ceil(std::max(200.0, VideoPanel().ActualHeight()) * scale)));
        if (!session_->Start(get_abi(VideoPanel()), width, height, scale))
        {
            viewModel_.StatusText(L"Could not initialize the remote video pipeline");
            viewModel_.Waiting(false);
            session_->Finish();
            Close();
            return;
        }
        started_ = true;
        startTime_ = std::chrono::steady_clock::now();
        session_->Invoke<decltype(&Osmium_ClientSetDisplayMode)>("Osmium_ClientSetDisplayMode", displayMode_);
        session_->Invoke<decltype(&Osmium_ClientSetVirtualAudio)>("Osmium_ClientSetVirtualAudio",
            profile_.enableVirtualSpeaker ? 1 : 0, profile_.enableVirtualMic ? 1 : 0,
            profile_.localMicDeviceId.empty() ? nullptr : profile_.localMicDeviceId.c_str());
        ApplyVolume();
        Resize();
        InputSurface().Focus(FocusState::Programmatic);
        timer_.Start();
        if (profile_.windowMode == 0) Fullscreen_Click(nullptr, nullptr);
        else if (profile_.windowMode == 1)
            if (auto presenter = AppWindow().Presenter().try_as<Microsoft::UI::Windowing::OverlappedPresenter>()) presenter.Maximize();
    }

    void RemoteSessionWindow::Stop() noexcept
    {
        if (closed_) return;
        closed_ = true;
        try { if (timer_) timer_.Stop(); } catch (...) {}
        try { ReleaseInput(); } catch (...) {}
        if (started_) SaveProfile();
        if (session_) session_->Finish();
        session_.reset();
    }

    bool RemoteSessionWindow::CanInput() const noexcept
    {
        return started_ && focused_ && !closed_ && !menuOpen_ && session_ && !session_->StopRequested() && !session_->ViewOnly() && hostStatus_.InputAllowed;
    }

    void RemoteSessionWindow::Tick()
    {
        if (!session_ || closed_) return;
        auto snapshot = session_->ReadSnapshot();
        if (session_->StopRequested())
        {
            viewModel_.StatusText(snapshot.endReason.empty() ? L"Remote session ended" : to_hstring(snapshot.endReason));
            Close();
            return;
        }
        if (snapshot.firstFrame)
        {
            viewModel_.Waiting(false);
            viewModel_.StatusText(snapshot.stats.linkSilentMs > 2500 ? L"Connection interrupted" : L"Connected");
        }
        if (snapshot.stats.videoWidth > 0 && snapshot.stats.videoHeight > 0)
        {
            videoWidth_ = snapshot.stats.videoWidth;
            videoHeight_ = snapshot.stats.videoHeight;
        }
        if (snapshot.hostStatus != lastHostStatus_)
        {
            lastHostStatus_ = snapshot.hostStatus;
            if (auto status = Core::HostStatusJson::Parse(lastHostStatus_)) ApplyHostStatus(std::move(*status));
        }
        if (snapshot.systemDisplay != lastSystemDisplay_)
        {
            lastSystemDisplay_ = snapshot.systemDisplay;
            systemDisplay_ = Core::HostStatusJson::ParseSystemDisplay(lastSystemDisplay_);
            UpdateHostControlState();
        }
        if (pendingDisplayIndex_ >= 0 && std::chrono::steady_clock::now() - displaySwitchStarted_ > std::chrono::milliseconds(1200))
        {
            pendingDisplayIndex_ = -1;
            UpdateHostControlState();
        }
        if (!restoredDisplay_ && snapshot.firstFrame && hostStatusReceived_)
        {
            restoredDisplay_ = true;
            if (savedDisplayIndex_ >= 0 && savedDisplayIndex_ != hostStatus_.ActiveDisplayIndex &&
                std::ranges::find(hostStatus_.Displays, savedDisplayIndex_, &Core::HostDisplayStatus::Index) != hostStatus_.Displays.end())
                SwitchDisplay(savedDisplayIndex_);
        }
        if (!viewModel_.HostNotice().empty() && std::chrono::steady_clock::now() >= noticeExpires_)
            viewModel_.HostNotice(L"");
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - startTime_).count();
        const auto& stats = snapshot.stats;
        viewModel_.StatsText(hstring(std::format(L"{}  {}x{}  {:.1f} FPS\n{} ms RTT  {:.2f} Mbps  {:.2f}% loss\nDecode {:.2f} ms  Dropped {}  {:02}:{:02}:{:02}",
            FormatRoute(stats.transportRoute), stats.videoWidth, stats.videoHeight, stats.fps,
            stats.rttMs, stats.bitrateMbps, stats.packetLossPercent, stats.decodeLatencyMs, stats.droppedFrames,
            seconds / 3600, seconds / 60 % 60, seconds % 60)));
        session_->Invoke<decltype(&Osmium_ClientPollInput)>("Osmium_ClientPollInput", CanInput() ? 1 : 0);
    }

    void RemoteSessionWindow::Video_SizeChanged(IInspectable const&, SizeChangedEventArgs const&) { Resize(); }

    void RemoteSessionWindow::Resize()
    {
        if (!started_ || !session_ || closed_) return;
        const auto scale = std::max(0.1f, VideoPanel().CompositionScaleX());
        const auto width = std::max(64, static_cast<int>(std::ceil(VideoPanel().ActualWidth() * scale)));
        const auto height = std::max(64, static_cast<int>(std::ceil(VideoPanel().ActualHeight() * scale)));
        if (width == lastWidth_ && height == lastHeight_ && scale == lastScale_) return;
        lastWidth_ = width; lastHeight_ = height; lastScale_ = scale;
        session_->Invoke<decltype(&Osmium_ClientResize)>("Osmium_ClientResize", width, height, scale);
    }

    void RemoteSessionWindow::SessionMenu_Opening(IInspectable const&, IInspectable const&)
    {
        menuOpen_ = true;
        ReleaseInput();
        RefreshHostMenus();
        const std::array items{FitItem(), StretchItem(), OriginalItem(), FillItem(), ExpandItem(), TileItem()};
        for (std::size_t i = 0; i < items.size(); ++i) items[i].IsChecked(displayMode_ == static_cast<int>(i));
        PhysicalItem().IsChecked(keyboardMapping_ == 0);
        LayoutItem().IsChecked(keyboardMapping_ == 1);
        PhysicalItem().IsEnabled(physicalKeyboard_);
        LayoutItem().IsEnabled(physicalKeyboard_);
        VirtualKeyboardItem().IsEnabled(physicalKeyboard_ && hostStatus_.VirtualKeyboardAllowed);
    }

    void RemoteSessionWindow::DisplayMode_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        displayMode_ = std::clamp(TagValue(sender), 0, 5);
        ResetPan();
        if (session_) session_->Invoke<decltype(&Osmium_ClientSetDisplayMode)>("Osmium_ClientSetDisplayMode", displayMode_);
    }

    void RemoteSessionWindow::Rotate_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto delta = TagValue(sender);
        quarterTurns_ = delta == 0 ? 0 : (quarterTurns_ + delta + 4) % 4;
        ResetPan();
        if (session_) session_->Invoke<decltype(&Osmium_ClientSetViewRotation)>("Osmium_ClientSetViewRotation", quarterTurns_);
    }

    void RemoteSessionWindow::Vsync_Click(IInspectable const&, RoutedEventArgs const&)
    {
        profile_.enableVsync = VsyncItem().IsChecked();
        if (session_) session_->Invoke<decltype(&Osmium_ClientSetVsync)>("Osmium_ClientSetVsync", profile_.enableVsync ? 1 : 0);
    }

    void RemoteSessionWindow::ApplyVideoOptions()
    {
        if (!session_) return;
        session_->Invoke<decltype(&Osmium_ClientUpdateVideoParams)>("Osmium_ClientUpdateVideoParams",
            profile_.targetWidth, profile_.targetHeight, profile_.fps, profile_.bitrateKbps,
            profile_.enableHdr ? 1 : 0, profile_.enableYuv444 ? 1 : 0);
    }

    void RemoteSessionWindow::VideoOptions_Click(IInspectable const&, RoutedEventArgs const&)
    {
        profile_.enableHdr = HdrItem().IsChecked();
        profile_.enableYuv444 = YuvItem().IsChecked();
        ApplyVideoOptions();
    }

    void RemoteSessionWindow::Fps_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        profile_.fps = TagValue(sender);
        ApplyVideoOptions();
    }

    void RemoteSessionWindow::ApplyVolume()
    {
        if (!session_ || !started_) return;
        session_->Invoke<decltype(&Osmium_ClientSetOutputVolume)>("Osmium_ClientSetOutputVolume", static_cast<float>(viewModel_.Volume() / 100.0));
        session_->Invoke<decltype(&Osmium_ClientSetMute)>("Osmium_ClientSetMute", viewModel_.Muted() ? 1 : 0);
    }

    void RemoteSessionWindow::Volume_Changed(IInspectable const&, Controls::Primitives::RangeBaseValueChangedEventArgs const& args)
    {
        if (!started_) return;
        viewModel_.Volume(args.NewValue());
        if (viewModel_.Volume() > 0) previousVolume_ = static_cast<int>(viewModel_.Volume());
        viewModel_.Muted(viewModel_.Volume() == 0);
        ApplyVolume();
    }

    void RemoteSessionWindow::Mute_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto muted = sender.as<ToggleMenuFlyoutItem>().IsChecked();
        if (muted && viewModel_.Volume() > 0) previousVolume_ = static_cast<int>(viewModel_.Volume());
        viewModel_.Volume(muted ? 0 : previousVolume_);
        viewModel_.Muted(muted);
        ApplyVolume();
    }

    void RemoteSessionWindow::VirtualAudio_Click(IInspectable const&, RoutedEventArgs const&)
    {
        profile_.enableVirtualSpeaker = VirtualSpeakerItem().IsChecked();
        profile_.enableVirtualMic = VirtualMicItem().IsChecked();
        if (session_) session_->Invoke<decltype(&Osmium_ClientSetVirtualAudio)>("Osmium_ClientSetVirtualAudio",
            profile_.enableVirtualSpeaker ? 1 : 0, profile_.enableVirtualMic ? 1 : 0,
            profile_.localMicDeviceId.empty() ? nullptr : profile_.localMicDeviceId.c_str());
    }

    void RemoteSessionWindow::KeyboardMapping_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseInput();
        keyboardMapping_ = TagValue(sender);
    }

    void RemoteSessionWindow::VirtualKeyboard_Click(IInspectable const&, RoutedEventArgs const&)
    {
        preferVirtualKeyboard_ = VirtualKeyboardItem().IsChecked();
        if (session_ && physicalKeyboard_ && !session_->ViewOnly())
            session_->Invoke<decltype(&Osmium_ClientPreferVirtualKeyboard)>("Osmium_ClientPreferVirtualKeyboard", preferVirtualKeyboard_ ? 1 : 0);
    }

    void RemoteSessionWindow::SystemAction_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (!session_ || session_->ViewOnly() || !hostStatus_.InputAllowed) return;
        const auto action = TagValue(sender);
        if ((action == 4 || action == 5) && !hostStatus_.AllowDriverManagement) return;
        session_->Invoke<decltype(&Osmium_ClientSendSystemAction)>("Osmium_ClientSendSystemAction", action);
    }

    void RemoteSessionWindow::CopyStats_Click(IInspectable const&, RoutedEventArgs const&)
    {
        Core::ClipboardService::WriteText(viewModel_.StatsText());
    }

    void RemoteSessionWindow::Fullscreen_Click(IInspectable const&, RoutedEventArgs const&)
    {
        using namespace Microsoft::UI::Windowing;
        fullscreen_ = !fullscreen_;
        AppWindow().SetPresenter(fullscreen_ ? AppWindowPresenterKind::FullScreen : AppWindowPresenterKind::Overlapped);
    }

    void RemoteSessionWindow::Disconnect_Click(IInspectable const&, RoutedEventArgs const&) { Close(); }

    fire_and_forget RemoteSessionWindow::SendText_Click(IInspectable const&, RoutedEventArgs const&)
    {
        auto strong = get_strong();
        if (!session_ || session_->ViewOnly()) co_return;
        try
        {
        TextBox input;
        input.AcceptsReturn(true);
        input.TextWrapping(TextWrapping::Wrap);
        ContentDialog dialog;
        dialog.XamlRoot(Root().XamlRoot());
        dialog.Title(box_value(L"Send keyboard text"));
        dialog.Content(input);
        dialog.PrimaryButtonText(L"Send");
        dialog.CloseButtonText(L"Cancel");
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary || !session_ || closed_) co_return;
        const auto text = to_string(input.Text());
        if (!text.empty()) session_->Invoke<decltype(&Osmium_ClientSendUnicodeText)>("Osmium_ClientSendUnicodeText",
            reinterpret_cast<uint8_t const*>(text.data()), static_cast<int>(text.size()));
        }
        catch (...) {}
    }

    void RemoteSessionWindow::ForwardPointer(PointerRoutedEventArgs const& args)
    {
        if (!CanInput()) return;
        const auto point = args.GetCurrentPoint(InputSurface());
        const auto viewport = VideoViewport();
        const double left = viewport.X, top = viewport.Y, width = viewport.Width, height = viewport.Height;
        auto u = (point.Position().X - left) / std::max(1.0, width);
        auto v = (point.Position().Y - top) / std::max(1.0, height);
        float x = static_cast<float>(displayMode_ == 5 ? u - std::floor(u) : std::clamp(u, 0.0, 1.0));
        float y = static_cast<float>(displayMode_ == 5 ? v - std::floor(v) : std::clamp(v, 0.0, 1.0));
        switch (quarterTurns_) { case 1: { const auto old = x; x = y; y = 1 - old; break; } case 2: x = 1 - x; y = 1 - y; break;
            case 3: { const auto old = x; x = 1 - y; y = old; break; } }
        session_->Invoke<decltype(&Osmium_ClientSendMouseMove)>("Osmium_ClientSendMouseMove", 1, x, y);
        auto [button, down] = ButtonEdge(point.Properties().PointerUpdateKind());
        if (button)
        {
            if (profile_.swapMouseButtons && (button == 1 || button == 3)) button = button == 1 ? 3 : 1;
            session_->Invoke<decltype(&Osmium_ClientSendMouseButton)>("Osmium_ClientSendMouseButton", button, down ? 1 : 0);
        }
        args.Handled(true);
    }

    void RemoteSessionWindow::Input_PointerPressed(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (!CanInput()) return;
        InputSurface().Focus(FocusState::Programmatic);
        const auto point = args.GetCurrentPoint(InputSurface());
        using winrt::Windows::UI::Core::CoreVirtualKeyStates;
        const auto ctrl = Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(winrt::Windows::System::VirtualKey::Control);
        if ((ctrl & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down &&
            point.Properties().IsLeftButtonPressed() && BeginPan(point.Position()))
        {
            InputSurface().CapturePointer(args.Pointer());
            args.Handled(true);
            return;
        }
        InputSurface().CapturePointer(args.Pointer());
        ForwardPointer(args);
    }

    void RemoteSessionWindow::Input_PointerReleased(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (panning_) { panning_ = false; args.Handled(true); }
        else ForwardPointer(args);
        InputSurface().ReleasePointerCapture(args.Pointer());
    }

    void RemoteSessionWindow::Input_PointerMoved(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (ContinuePan(args.GetCurrentPoint(InputSurface()).Position())) args.Handled(true);
        else ForwardPointer(args);
    }

    void RemoteSessionWindow::Input_PointerWheelChanged(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (!CanInput()) return;
        auto properties = args.GetCurrentPoint(InputSurface()).Properties();
        const auto delta = properties.MouseWheelDelta();
        auto x = properties.IsHorizontalMouseWheel() ? delta : 0;
        auto y = properties.IsHorizontalMouseWheel() ? 0 : delta;
        if (profile_.reverseScrollDirection) y = -y;
        session_->Invoke<decltype(&Osmium_ClientSendMouseWheel)>("Osmium_ClientSendMouseWheel",
            static_cast<int16_t>(std::clamp(x, -32768, 32767)), static_cast<int16_t>(std::clamp(y, -32768, 32767)));
        args.Handled(true);
    }

    void RemoteSessionWindow::Input_PointerCaptureLost(IInspectable const&, PointerRoutedEventArgs const&) { ReleaseInput(); }
    void RemoteSessionWindow::Input_LostFocus(IInspectable const&, RoutedEventArgs const&) { ReleaseInput(); }

    void RemoteSessionWindow::ForwardKey(KeyRoutedEventArgs const& args, bool down)
    {
        if (!CanInput()) return;
        const auto status = args.KeyStatus();
        auto vk = static_cast<uint16_t>(args.Key());
        if (vk == 0 || vk >= 255 || vk == 0x5B || vk == 0x5C) return;
        auto scan = static_cast<uint16_t>(status.ScanCode | (status.IsExtendedKey ? 0xE000 : 0));
        if (vk == 0x13) scan = 0xE145;
        else if (vk == 0x2C) scan = 0xE037;
        else if (vk == 0x90) scan = 0xE045;
        const auto id = scan ? scan : static_cast<uint16_t>(0x300 + vk);
        auto found = pressedKeys_.find(id);
        if (!down && found == pressedKeys_.end()) return;
        const int edge = down ? (found == pressedKeys_.end() ? 1 : 3) : 2;
        if (down) pressedKeys_.try_emplace(id, scan, vk);
        else { scan = found->second.first; vk = found->second.second; pressedKeys_.erase(found); }
        if (physicalKeyboard_)
            session_->Invoke<decltype(&Osmium_ClientSendKeyboardKey)>("Osmium_ClientSendKeyboardKey", scan, vk, edge, keyboardMapping_);
        else
            session_->Invoke<decltype(&Osmium_ClientSendKey)>("Osmium_ClientSendKey", vk, static_cast<uint16_t>(scan & 0xff), down ? 1 : 0, scan >> 8 == 0xE0 ? 1 : 0);
        args.Handled(true);
    }

    void RemoteSessionWindow::Input_KeyDown(IInspectable const&, KeyRoutedEventArgs const& args) { ForwardKey(args, true); }
    void RemoteSessionWindow::Input_KeyUp(IInspectable const&, KeyRoutedEventArgs const& args) { ForwardKey(args, false); }

    void RemoteSessionWindow::ReleaseInput()
    {
        panning_ = false;
        pressedKeys_.clear();
        if (!session_ || !started_) return;
        session_->Invoke<decltype(&Osmium_ClientReleaseHeldInput)>("Osmium_ClientReleaseHeldInput", 1);
        session_->Invoke<decltype(&Osmium_ClientResetKeyboard)>("Osmium_ClientResetKeyboard");
    }

    void RemoteSessionWindow::SaveProfile() noexcept
    {
        try
        {
            if (!session_) return;
            Core::SettingsService service(Core::ExecutableDirectory());
            auto settings = service.ReadSettings();
            settings.DisplayMode = static_cast<Core::RemoteDisplayMode>(displayMode_);
            settings.ClientOutputVolume = static_cast<int>(viewModel_.Volume());
            settings.ShowPerformanceOverlay = viewModel_.ShowStats();
            auto& saved = settings.RemoteSessionProfiles[session_->DeviceId()];
            saved.TargetWidth = profile_.targetWidth;
            saved.TargetHeight = profile_.targetHeight;
            saved.Fps = profile_.fps;
            saved.BitrateKbps = profile_.bitrateKbps;
            saved.EnableHdr = profile_.enableHdr;
            saved.EnableYuv444 = profile_.enableYuv444;
            saved.EnableVsync = profile_.enableVsync;
            saved.KeyboardMapping = static_cast<Core::RemoteKeyboardMapping>(keyboardMapping_);
            saved.PreferVirtualKeyboard = preferVirtualKeyboard_;
            saved.VirtualSpeaker = profile_.enableVirtualSpeaker;
            saved.VirtualMic = profile_.enableVirtualMic;
            saved.LocalMicDeviceId = to_hstring(profile_.localMicDeviceId);
            saved.DisplayIndex = savedDisplayIndex_;
            service.SaveSettings(settings);
        }
        catch (...) {}
    }

    void RemoteSessionWindow::ApplyHostStatus(Core::HostSessionStatus status)
    {
        const bool wasAllowed = hostStatus_.InputAllowed;
        const bool keyboardChanged = !hostStatusReceived_ || status.PhysicalKeyboard != physicalKeyboard_;
        const bool actionChanged = !status.LastAction.empty() &&
            (status.LastActionSequence != hostStatus_.LastActionSequence || status.LastAction != hostStatus_.LastAction);
        hostStatus_ = std::move(status);
        hostStatusReceived_ = true;
        if (pendingDisplayIndex_ >= 0 && pendingDisplayIndex_ == hostStatus_.ActiveDisplayIndex)
            pendingDisplayIndex_ = -1;
        if (keyboardChanged)
        {
            ReleaseInput();
            physicalKeyboard_ = hostStatus_.PhysicalKeyboard;
            if (physicalKeyboard_ && hostStatus_.VirtualKeyboardAllowed)
                session_->Invoke<decltype(&Osmium_ClientPreferVirtualKeyboard)>("Osmium_ClientPreferVirtualKeyboard", preferVirtualKeyboard_ ? 1 : 0);
        }
        if (wasAllowed && !hostStatus_.InputAllowed) ReleaseInput();
        viewModel_.InputEnabled(hostStatus_.InputAllowed && !session_->ViewOnly());
        viewModel_.SecureDesktopText(hostStatus_.ScreenLocked ? L"Host locked" :
            hostStatus_.SecureDesktopActive ? L"Secure desktop" : L"");
        if (actionChanged)
        {
            const auto& action = hostStatus_.LastAction;
            std::wstring_view notice;
            if (action == L"SAS_SENT") notice = L"Ctrl+Alt+Del sent";
            else if (action == L"SAS_NEEDS_ADMIN") notice = L"The host needs the system service to send Ctrl+Alt+Del";
            else if (action == L"TASKMGR_OPENED") notice = L"Task Manager opened";
            else if (action == L"PRIVACY_SCREEN_UNAVAILABLE") notice = L"Privacy screen is unavailable";
            else if (action == L"DRIVER_INSTALLED") notice = L"Host drivers installed";
            else if (action == L"DRIVER_UNINSTALLED") notice = L"Host drivers uninstalled";
            else if (action == L"DRIVER_INSTALL_FAILED" || action == L"DRIVER_UNINSTALL_FAILED") notice = L"Host driver operation failed";
            else if (action == L"DRIVER_MGMT_DISABLED" || action == L"DRIVER_MGMT_DENIED") notice = L"Host driver management denied";
            else if (action == L"DISPLAY_SETTING_UPDATED") notice = L"Host display settings updated";
            else if (action == L"DISPLAY_SETTING_FAILED") notice = L"Host display settings could not be changed";
            else if (action == L"AUDIO_DRIVER_UNAVAILABLE" || action == L"VIRTUAL_AUDIO_ATTACH_FAILED" || action == L"VIRTUAL_SPEAKER_ROUTE_FAILED")
                notice = L"Virtual audio could not be enabled";
            if (action == L"AUDIO_UPDATED" || action == L"AUDIO_DRIVER_UNAVAILABLE" ||
                action == L"VIRTUAL_AUDIO_ATTACH_FAILED" || action == L"VIRTUAL_SPEAKER_ROUTE_FAILED")
            {
                profile_.enableVirtualSpeaker = hostStatus_.VirtualSpeakerActive;
                profile_.enableVirtualMic = hostStatus_.VirtualMicActive;
                VirtualSpeakerItem().IsChecked(profile_.enableVirtualSpeaker);
                VirtualMicItem().IsChecked(profile_.enableVirtualMic);
            }
            if (!notice.empty())
            {
                viewModel_.HostNotice(hstring(notice));
                noticeExpires_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            }
        }
        UpdateHostControlState();
    }

    bool RemoteSessionWindow::CanChangeHostDisplay() const noexcept
    {
        return session_ && !session_->ViewOnly() && hostStatus_.InputAllowed && !hostStatus_.RequiresSecureDesktopInput() &&
            systemDisplay_ && systemDisplay_->Token != 0 && systemDisplay_->Index == hostStatus_.ActiveDisplayIndex &&
            pendingDisplayIndex_ < 0 && !closed_;
    }

    void RemoteSessionWindow::UpdateHostControlState()
    {
        viewModel_.HostDisplayControlsEnabled(CanChangeHostDisplay());
        viewModel_.DisplaySwitchEnabled(!hostStatus_.Displays.empty() && !hostStatus_.ExtendedDisplay && pendingDisplayIndex_ < 0);
        viewModel_.DriverManagementAllowed(hostStatus_.AllowDriverManagement && hostStatus_.InputAllowed);
        viewModel_.HostPrivacyAllowed(hostStatus_.AllowPrivacyScreen &&
            (!hostStatus_.RequiresSecureDesktopInput() || hostStatus_.PrivacyScreenActive));
        viewModel_.HostPrivacyActive(hostStatus_.PrivacyScreenActive);
    }

    void RemoteSessionWindow::SwitchDisplay(int index)
    {
        if (!session_ || closed_ || hostStatus_.ExtendedDisplay ||
            std::ranges::find(hostStatus_.Displays, index, &Core::HostDisplayStatus::Index) == hostStatus_.Displays.end()) return;
        ReleaseInput();
        ResetPan();
        pendingDisplayIndex_ = index;
        displaySwitchStarted_ = std::chrono::steady_clock::now();
        savedDisplayIndex_ = index;
        UpdateHostControlState();
        session_->Invoke<decltype(&Osmium_ClientSwitchDisplay)>("Osmium_ClientSwitchDisplay", index);
        viewModel_.HostNotice(L"Switching remote display " + to_hstring(index + 1));
        noticeExpires_ = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }

    void RemoteSessionWindow::SetHostDisplaySetting(int setting, int value, std::uint32_t token, int index)
    {
        if (!CanChangeHostDisplay() || token != systemDisplay_->Token || index != systemDisplay_->Index) return;
        session_->Invoke<decltype(&Osmium_ClientSetHostDisplaySetting)>("Osmium_ClientSetHostDisplaySetting", token, index, setting, value);
    }

    void RemoteSessionWindow::RefreshHostMenus()
    {
        auto displayItems = DisplaySelectionMenu().Items();
        displayItems.Clear();
        for (auto const& display : hostStatus_.Displays)
        {
            RadioMenuFlyoutItem item;
            auto name = display.DeviceName.empty() ? display.Name : display.DeviceName;
            item.Text(std::format(L"{}. {}  {} × {}  {} Hz", display.Index + 1, name, display.Width, display.Height, display.RefreshRate));
            item.GroupName(L"HostDisplay");
            item.IsChecked(display.Index == (pendingDisplayIndex_ >= 0 ? pendingDisplayIndex_ : hostStatus_.ActiveDisplayIndex));
            item.Click([weak = get_weak(), index = display.Index](auto const&, auto const&)
            {
                if (auto self = weak.get()) self->SwitchDisplay(index);
            });
            displayItems.Append(item);
        }
        const auto build = [this](MenuFlyoutSubItem const& menu, std::span<int const> options, int selected, int setting, auto const& label)
        {
            menu.Items().Clear();
            menu.IsEnabled(!options.empty());
            if (!systemDisplay_) return;
            const auto token = systemDisplay_->Token;
            const auto index = systemDisplay_->Index;
            for (int option : options)
            {
                RadioMenuFlyoutItem item;
                item.Text(label(option));
                item.GroupName(L"HostDisplaySetting" + to_hstring(setting));
                item.IsChecked(option == selected);
                item.Click([weak = get_weak(), token, index, setting, option, selected](auto const& sender, auto const&)
                {
                    if (auto radio = sender.template try_as<RadioMenuFlyoutItem>()) radio.IsChecked(option == selected);
                    if (auto self = weak.get()) self->SetHostDisplaySetting(setting, option, token, index);
                });
                menu.Items().Append(item);
            }
        };
        if (systemDisplay_)
        {
            const auto& display = *systemDisplay_;
            build(HostScaleMenu(), display.Scales, display.Scale, 1, [](int n) { return to_hstring(n) + L"%"; });
            build(HostRefreshMenu(), display.RefreshRates, display.RefreshRate, 2, [](int n) { return to_hstring(n) + L" Hz"; });
            build(HostOrientationMenu(), display.Orientations, display.Orientation, 4, [](int n)
            {
                constexpr std::array labels{L"Landscape", L"Portrait", L"Landscape (flipped)", L"Portrait (flipped)"};
                return hstring(labels[static_cast<std::size_t>(std::clamp(n, 0, 3))]);
            });
            HostHdrItem().IsEnabled(display.HdrSupported);
            HostHdrItem().IsChecked(display.HdrEnabled);
        }
        else
        {
            HostScaleMenu().Items().Clear();
            HostRefreshMenu().Items().Clear();
            HostOrientationMenu().Items().Clear();
            HostHdrItem().IsEnabled(false);
        }
    }

    void RemoteSessionWindow::HostHdr_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!systemDisplay_ || !systemDisplay_->HdrSupported) return;
        HostHdrItem().IsChecked(systemDisplay_->HdrEnabled);
        SetHostDisplaySetting(3, systemDisplay_->HdrEnabled ? 0 : 1, systemDisplay_->Token, systemDisplay_->Index);
    }

    void RemoteSessionWindow::PrivacyScreen_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        sender.as<ToggleMenuFlyoutItem>().IsChecked(hostStatus_.PrivacyScreenActive);
        if (!session_ || session_->ViewOnly() || !hostStatus_.InputAllowed || !viewModel_.HostPrivacyAllowed()) return;
        session_->Invoke<decltype(&Osmium_ClientSendSystemAction)>("Osmium_ClientSendSystemAction", hostStatus_.PrivacyScreenActive ? 7 : 6);
    }

    void RemoteSessionWindow::SessionMenu_Closed(IInspectable const&, IInspectable const&)
    {
        menuOpen_ = false;
        if (!closed_) InputSurface().Focus(FocusState::Programmatic);
    }

    Rect RemoteSessionWindow::VideoViewport() const
    {
        const double sw = std::max(1.0, InputSurface().ActualWidth()), sh = std::max(1.0, InputSurface().ActualHeight());
        const auto srcW = videoWidth_ > 0 ? videoWidth_ : hostStatus_.StreamWidth;
        const auto srcH = videoHeight_ > 0 ? videoHeight_ : hostStatus_.StreamHeight;
        if (srcW <= 0 || srcH <= 0 || displayMode_ == 1) return {0, 0, static_cast<float>(sw), static_cast<float>(sh)};
        const double scale = std::max(0.1f, VideoPanel().CompositionScaleX());
        const double vw = (quarterTurns_ % 2 ? srcH : srcW) / scale, vh = (quarterTurns_ % 2 ? srcW : srcH) / scale;
        if (displayMode_ == 5) return {0, 0, static_cast<float>(vw), static_cast<float>(vh)};
        const auto fit = std::min(sw / vw, sh / vh);
        const auto zoom = displayMode_ == 2 ? 1.0 : displayMode_ == 3 ? std::max(sw / vw, sh / vh) :
            displayMode_ == 4 ? std::max(1.0, fit) : fit;
        const auto w = vw * zoom, h = vh * zoom;
        return {static_cast<float>((sw - w - panX_ * std::max(0.0, w - sw)) * 0.5),
            static_cast<float>((sh - h - panY_ * std::max(0.0, h - sh)) * 0.5),
            static_cast<float>(w), static_cast<float>(h)};
    }

    bool RemoteSessionWindow::BeginPan(Point point)
    {
        if (displayMode_ != 2 && displayMode_ != 3 && displayMode_ != 4) return false;
        const auto viewport = VideoViewport();
        if (viewport.Width <= InputSurface().ActualWidth() + 0.5 && viewport.Height <= InputSurface().ActualHeight() + 0.5) return false;
        ReleaseInput();
        panLast_ = point;
        panning_ = true;
        return true;
    }

    bool RemoteSessionWindow::ContinuePan(Point point)
    {
        if (!panning_ || !session_) return false;
        const auto viewport = VideoViewport();
        const auto overflowX = std::max(0.0, viewport.Width - InputSurface().ActualWidth());
        const auto overflowY = std::max(0.0, viewport.Height - InputSurface().ActualHeight());
        panX_ = overflowX > 0.5 ? static_cast<float>(std::clamp(panX_ - 2.0 * (point.X - panLast_.X) / overflowX, -1.0, 1.0)) : 0;
        panY_ = overflowY > 0.5 ? static_cast<float>(std::clamp(panY_ - 2.0 * (point.Y - panLast_.Y) / overflowY, -1.0, 1.0)) : 0;
        panLast_ = point;
        session_->Invoke<decltype(&Osmium_ClientSetViewPan)>("Osmium_ClientSetViewPan", panX_, panY_);
        return true;
    }

    void RemoteSessionWindow::ResetPan()
    {
        panX_ = panY_ = 0;
        panning_ = false;
        if (session_) session_->Invoke<decltype(&Osmium_ClientSetViewPan)>("Osmium_ClientSetViewPan", 0.0f, 0.0f);
    }

}
