import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Input;
import winrt.Microsoft.UI.Windowing;
import winrt.Windows.System;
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
        return started_ && focused_ && !closed_ && session_ && !session_->StopRequested() && !session_->ViewOnly();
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
            Windows::Data::Json::JsonObject status{nullptr};
            if (Windows::Data::Json::JsonObject::TryParse(to_hstring(lastHostStatus_), status))
            {
                auto keyboard = status.GetNamedObject(L"keyboard", nullptr);
                physicalKeyboard_ = keyboard && keyboard.GetNamedNumber(L"protocol", 0) == 1;
                if (physicalKeyboard_)
                    session_->Invoke<decltype(&Osmium_ClientPreferVirtualKeyboard)>("Osmium_ClientPreferVirtualKeyboard", preferVirtualKeyboard_ ? 1 : 0);
            }
        }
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
        ReleaseInput();
        const std::array items{FitItem(), StretchItem(), OriginalItem(), FillItem(), ExpandItem(), TileItem()};
        for (std::size_t i = 0; i < items.size(); ++i) items[i].IsChecked(displayMode_ == static_cast<int>(i));
        PhysicalItem().IsChecked(keyboardMapping_ == 0);
        LayoutItem().IsChecked(keyboardMapping_ == 1);
        PhysicalItem().IsEnabled(physicalKeyboard_);
        LayoutItem().IsEnabled(physicalKeyboard_);
        VirtualKeyboardItem().IsEnabled(physicalKeyboard_);
    }

    void RemoteSessionWindow::DisplayMode_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        displayMode_ = std::clamp(TagValue(sender), 0, 5);
        if (session_) session_->Invoke<decltype(&Osmium_ClientSetDisplayMode)>("Osmium_ClientSetDisplayMode", displayMode_);
    }

    void RemoteSessionWindow::Rotate_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto delta = TagValue(sender);
        quarterTurns_ = delta == 0 ? 0 : (quarterTurns_ + delta + 4) % 4;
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
        if (session_ && !session_->ViewOnly())
            session_->Invoke<decltype(&Osmium_ClientSendSystemAction)>("Osmium_ClientSendSystemAction", TagValue(sender));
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
        const double sw = std::max(1.0, InputSurface().ActualWidth());
        const double sh = std::max(1.0, InputSurface().ActualHeight());
        double width = sw, height = sh;
        if (videoWidth_ > 0 && videoHeight_ > 0 && displayMode_ != 1)
        {
            const double scale = std::max(0.1f, VideoPanel().CompositionScaleX());
            double vw = (quarterTurns_ % 2 ? videoHeight_ : videoWidth_) / scale;
            double vh = (quarterTurns_ % 2 ? videoWidth_ : videoHeight_) / scale;
            const auto fit = std::min(sw / vw, sh / vh);
            const auto zoom = displayMode_ == 2 || displayMode_ == 5 ? 1.0 : displayMode_ == 3 ? std::max(sw / vw, sh / vh) :
                displayMode_ == 4 ? std::max(1.0, fit) : fit;
            width = vw * zoom; height = vh * zoom;
        }
        const double left = displayMode_ == 5 ? 0 : (sw - width) * 0.5;
        const double top = displayMode_ == 5 ? 0 : (sh - height) * 0.5;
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
        InputSurface().CapturePointer(args.Pointer());
        ForwardPointer(args);
    }

    void RemoteSessionWindow::Input_PointerReleased(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        ForwardPointer(args);
        InputSurface().ReleasePointerCapture(args.Pointer());
    }

    void RemoteSessionWindow::Input_PointerMoved(IInspectable const&, PointerRoutedEventArgs const& args) { ForwardPointer(args); }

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
            service.SaveSettings(settings);
        }
        catch (...) {}
    }
}
