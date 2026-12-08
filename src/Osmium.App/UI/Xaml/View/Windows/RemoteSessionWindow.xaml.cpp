#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h"
#include "Generated Files/UI/Xaml/View/Windows/RemoteSessionWindow.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Windows/RemoteSessionWindow.g.cpp")
#include "UI/Xaml/View/Windows/RemoteSessionWindow.g.cpp"
#endif

import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Input;
import winrt.Microsoft.UI.Windowing;
import winrtplus.Microsoft.UI.Interop;
import winrt.Microsoft.UI.Xaml.Automation;
import winrt.Windows.Foundation;
import winrt.Windows.Graphics;
import winrt.Windows.System;
import winrt.Windows.UI.Core;
import winrt.Windows.Data.Json;
import Osmium.Core.NativeEngineApi;
import Osmium.Core.Engine;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.ClipboardService;
import Osmium.Core.SettingsService;
import Osmium.Core.WindowManagerService;
import Osmium.Core.LocalizationService;

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Input;
using namespace winrt::Windows::Foundation;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using Microsoft::UI::Input::PointerUpdateKind;
    namespace Core = ::Osmium::Core;

    namespace
    {
        std::pair<int, int> ScaledVideoSize(int width, int height, double scale)
        {
            return { std::max(2, static_cast<int>(std::nearbyint(width * scale)) & ~1),
                std::max(2, static_cast<int>(std::nearbyint(height * scale)) & ~1) };
        }

        std::pair<int, int> FitVideoSize(int nativeWidth, int nativeHeight, int limitWidth, int limitHeight)
        {
            if (limitWidth <= 0 || limitHeight <= 0) return { nativeWidth, nativeHeight };
            if (nativeWidth != nativeHeight && (limitWidth < limitHeight) != (nativeWidth < nativeHeight))
                std::swap(limitWidth, limitHeight);
            return ScaledVideoSize(nativeWidth, nativeHeight, std::min({ 1.0,
                static_cast<double>(limitWidth) / nativeWidth, static_cast<double>(limitHeight) / nativeHeight }));
        }

        int TagValue(IInspectable const& sender)
        {
            return std::stoi(std::wstring(unbox_value<hstring>(sender.as<FrameworkElement>().Tag())));
        }

        std::pair<uint8_t, bool> ButtonEdge(PointerUpdateKind kind) noexcept
        {
            switch (kind)
            {
                case PointerUpdateKind::LeftButtonPressed: return { static_cast<std::uint8_t>(1), true };
                case PointerUpdateKind::MiddleButtonPressed: return { static_cast<std::uint8_t>(2), true };
                case PointerUpdateKind::RightButtonPressed: return { static_cast<std::uint8_t>(3), true };
                case PointerUpdateKind::XButton1Pressed: return { static_cast<std::uint8_t>(4), true };
                case PointerUpdateKind::XButton2Pressed: return { static_cast<std::uint8_t>(5), true };
                case PointerUpdateKind::LeftButtonReleased: return { static_cast<std::uint8_t>(1), false };
                case PointerUpdateKind::MiddleButtonReleased: return { static_cast<std::uint8_t>(2), false };
                case PointerUpdateKind::RightButtonReleased: return { static_cast<std::uint8_t>(3), false };
                case PointerUpdateKind::XButton1Released: return { static_cast<std::uint8_t>(4), false };
                case PointerUpdateKind::XButton2Released: return { static_cast<std::uint8_t>(5), false };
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
        using Core::LocalizationService;
        const auto showBar = hstring(LocalizationService::GetString(L"Session_FullscreenBarShow"));
        const auto hideBar = hstring(LocalizationService::GetString(L"Session_FullscreenBarHide"));
        winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(FullscreenRevealButton(), box_value(showBar));
        winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(FullscreenCollapseButton(), box_value(hideBar));
        winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(FullscreenRevealButton(), showBar);
        winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(FullscreenCollapseButton(), hideBar);
        FullscreenCornerMenu().Text(LocalizationService::GetString(L"Session_FullscreenBarCorner"));
        FullscreenLeftItem().Text(LocalizationService::GetString(L"Session_FullscreenBarLeft"));
        FullscreenRightItem().Text(LocalizationService::GetString(L"Session_FullscreenBarRight"));
        FullscreenMenuItem().Text(LocalizationService::GetString(L"Session_FullscreenEnter"));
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
        AppWindow().Changed([weak = get_weak()](auto const&, Microsoft::UI::Windowing::AppWindowChangedEventArgs const& args)
                            {
                                if (auto self = weak.get(); self && self->trackingWindowPlacement_ &&
                                    (args.DidSizeChange() || args.DidPresenterChange()))
                                    self->CaptureWindowPlacement();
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
                            try
                            {
                                self->Tick();
                            }
                            catch (...)
                            {
                                self->Close();
                            }
                        }
                    });
    }

    bool RemoteSessionWindow::AttachSession(hstring const& id)
    {
        if (session_ || closed_) return false;
        session_ = Core::EmbeddedClientSession::Find(id);
        if (!session_ || session_->StopRequested())
        {
            session_.reset(); return false;
        }
        profile_ = session_->Profile();
        const auto& preferences = session_->Preferences();
        fpsPreference_ = preferences.Fps;
        scalePercent_ = std::clamp(preferences.ClientScalePercent, 25, 100);
        autoAdjustBitrate_ = preferences.AutoAdjustBitrate;
        preferredBitrateKbps_ = preferences.BitrateKbps;
        fullscreenBarOnLeft_ = preferences.FullscreenBarOnLeft;
        UpdateFullscreenBarCorner();
        viewModel_.HostTitle(hstring(session_->DeviceId()));
        Title(L"Osmium · " + viewModel_.HostTitle());
        viewModel_.InputEnabled(!session_->ViewOnly());
        viewModel_.ShowStats(profile_.showPerformanceOverlay);
        viewModel_.SharedClipboard(preferences.EnableSharedClipboard);
        viewModel_.FileTransfer(preferences.EnableFileTransfer);
        viewModel_.Volume(preferences.ClientOutputVolume);
        viewModel_.Muted(viewModel_.Volume() == 0);
        previousVolume_ = viewModel_.Volume() > 0 ? static_cast<int>(viewModel_.Volume()) : 100;
        displayMode_ = static_cast<int>(preferences.DisplayMode);
        if (auto found = preferences.RemoteSessionProfiles.find(session_->DeviceId()); found != preferences.RemoteSessionProfiles.end())
        {
            scalePercent_ = std::clamp(found->second.ScalePercent, 25, 100);
            hasFpsOverride_ = found->second.Fps != 0;
            if (hasFpsOverride_) fpsPreference_ = found->second.Fps;
            autoAdjustBitrate_ = found->second.AutoAdjustBitrate;
            if (found->second.BitrateKbps > 0) preferredBitrateKbps_ = found->second.BitrateKbps;
            keyboardMapping_ = static_cast<int>(found->second.KeyboardMapping);
            preferVirtualKeyboard_ = found->second.PreferVirtualKeyboard;
            savedDisplayIndex_ = found->second.DisplayIndex;
            viewModel_.SharedClipboard(found->second.SharedClipboard);
            viewModel_.FileTransfer(found->second.FileTransfer);
        }
        VsyncItem().IsChecked(profile_.enableVsync);
        HdrItem().IsChecked(profile_.enableHdr);
        YuvItem().IsChecked(profile_.enableYuv444);
        VirtualSpeakerItem().IsChecked(profile_.enableVirtualSpeaker);
        VirtualMicItem().IsChecked(profile_.enableVirtualMic);
        VirtualKeyboardItem().IsChecked(preferVirtualKeyboard_);
        const auto remembered = preferences.RemoteSessionWindowSizes.find(session_->DeviceId());
        if (remembered == preferences.RemoteSessionWindowSizes.end() || !RestoreWindowPlacement(remembered->second, true))
        {
            Core::ResizeWindowWithDpi(AppWindow(), *this, 1280, 800);
            Core::CenterWindowOnScreen(AppWindow(), 1280, 800);
        }
        CaptureWindowPlacement();
        if (profile_.windowMode == 1 || remembered == preferences.RemoteSessionWindowSizes.end() || remembered->second.IsMaximized)
        {
            if (auto presenter = AppWindow().Presenter().try_as<Microsoft::UI::Windowing::OverlappedPresenter>())
                presenter.Maximize();
            CaptureWindowPlacement();
        }
        trackingWindowPlacement_ = true;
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
        UpdateEffectiveFps();
        startTime_ = std::chrono::steady_clock::now();
        session_->Invoke<decltype(&Osmium_ClientSetDisplayMode)>("Osmium_ClientSetDisplayMode", displayMode_);
        RefreshLocalMicMenu();
        ApplyVirtualAudio();
        ApplyVolume();
        ApplyMouseMode();
        Resize();
        InputSurface().Focus(FocusState::Programmatic);
        timer_.Start();
        if (profile_.windowMode == 0) Fullscreen_Click(nullptr, nullptr);
    }

    void RemoteSessionWindow::Stop() noexcept
    {
        if (closed_) return;
        closed_ = true;
        try
        {
            if (timer_) timer_.Stop();
        }
        catch (...)
        {
        }
        try
        {
            ReleaseInput();
        }
        catch (...)
        {
        }
        mouseCapture_.Release();
        try
        {
            InputSurface().CustomCursor(nullptr);
        }
        catch (...)
        {
        }
        cursorCache_.clear();
        blankCursor_ = nullptr;
        if (started_) SaveProfile();
        if (session_) session_->Finish();
        session_.reset();
    }

    bool RemoteSessionWindow::CanInput() const noexcept
    {
        return started_ && focused_ && !closed_ && !menuOpen_ && !(fullscreen_ && pointerInFullscreenBar_) && !linkInterrupted_ && session_ && !session_->StopRequested() && !session_->ViewOnly() && hostStatus_.InputAllowed;
    }

    void RemoteSessionWindow::Tick()
    {
        if (!session_ || closed_) return;
        if (fullscreenBarHideAt_ && std::chrono::steady_clock::now() >= *fullscreenBarHideAt_)
        {
            fullscreenBarHideAt_.reset();
            if (fullscreen_ && !pointerInFullscreenBar_ && !menuOpen_) CollapseFullscreenBar();
        }
        auto snapshot = session_->ReadSnapshot();
        if (session_->StopRequested())
        {
            viewModel_.StatusText(snapshot.endReason.empty() ? L"Remote session ended" : to_hstring(snapshot.endReason));
            Close();
            return;
        }
        if (fpsPreference_ == Core::OsmiumSettings::LocalDisplayFps && std::chrono::steady_clock::now() >= localRefreshUntil_)
            UpdateEffectiveFps();
        firstFrame_ = snapshot.firstFrame;
        if (hostStatus_.NativeWidth <= 0 || hostStatus_.NativeHeight <= 0)
            UpdateNativeResolution(snapshot.stats.nativeWidth, snapshot.stats.nativeHeight);
        const bool interrupted = snapshot.stats.linkSilentMs > 2500;
        if (!linkInterrupted_ && interrupted) ReleaseInput();
        linkInterrupted_ = interrupted;
        cursorShape_ = snapshot.cursorShape;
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
        UpdateAuxFeatures(snapshot);
        UpdateMouseCapture();
        ApplyRemoteCursor();
        session_->Invoke<decltype(&Osmium_ClientPollInput)>("Osmium_ClientPollInput", CanInput() && HasInputFocus() ? 1 : 0);
    }

    void RemoteSessionWindow::Video_SizeChanged(IInspectable const&, SizeChangedEventArgs const&)
    {
        Resize();
    }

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
        fullscreenBarHideAt_.reset();
        ReleaseInput();
        RefreshHostMenus();
        RefreshLocalMicMenu();
        RefreshFrameRateMenu();
        RefreshResolutionMenu();
        ControllerMouseItem().IsChecked(profile_.mouseMode == 0);
        VirtualMouseItem().IsChecked(profile_.mouseMode == 1);
        SmartMouseItem().IsChecked(profile_.mouseMode == 2);
        const std::array items{ FitItem(), StretchItem(), OriginalItem(), FillItem(), ExpandItem(), TileItem() };
        for (std::size_t i = 0; i < items.size(); ++i) items[i].IsChecked(displayMode_ == static_cast<int>(i));
        PhysicalItem().IsChecked(keyboardMapping_ == 0);
        LayoutItem().IsChecked(keyboardMapping_ == 1);
        PhysicalItem().IsEnabled(physicalKeyboard_);
        LayoutItem().IsEnabled(physicalKeyboard_);
        VirtualKeyboardItem().IsEnabled(physicalKeyboard_ && hostStatus_.VirtualKeyboardAllowed);
    }

    void RemoteSessionWindow::DisplayMode_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseMouseCapture();
        displayMode_ = std::clamp(TagValue(sender), 0, 5);
        ResetPan();
        if (session_) session_->Invoke<decltype(&Osmium_ClientSetDisplayMode)>("Osmium_ClientSetDisplayMode", displayMode_);
    }

    void RemoteSessionWindow::Rotate_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseMouseCapture();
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
        if (!session_ || !started_ || closed_) return;
        const bool useNative = profile_.targetWidth <= 0 || profile_.targetHeight <= 0;
        const auto [effectiveWidth, effectiveHeight] = FitVideoSize(nativeWidth_, nativeHeight_, profile_.targetWidth, profile_.targetHeight);
        if (autoAdjustBitrate_)
            profile_.bitrateKbps = Core::OsmiumSettings::GetDefaultBitrateKbps(effectiveWidth, effectiveHeight, profile_.fps, profile_.enableYuv444);
        else if (preferredBitrateKbps_ > 0)
            profile_.bitrateKbps = preferredBitrateKbps_;
        const int maxBitrate = session_->Preferences().UnlockBitrate ? 500000 : 150000;
        profile_.bitrateKbps = std::clamp(profile_.bitrateKbps, 500, maxBitrate);
        session_->Invoke<decltype(&Osmium_ClientUpdateVideoParams)>("Osmium_ClientUpdateVideoParams",
                                                                    useNative ? 0 : effectiveWidth, useNative ? 0 : effectiveHeight, profile_.fps, profile_.bitrateKbps,
                                                                    profile_.enableHdr ? 1 : 0, profile_.enableYuv444 ? 1 : 0);
    }

    void RemoteSessionWindow::VideoOptions_Click(IInspectable const&, RoutedEventArgs const&)
    {
        profile_.enableHdr = HdrItem().IsChecked();
        profile_.enableYuv444 = YuvItem().IsChecked();
        ApplyVideoOptions();
    }

    void RemoteSessionWindow::UpdateNativeResolution(int width, int height)
    {
        if (width <= 0 || height <= 0) return;
        if (nativeResolutionKnown_ && nativeWidth_ == width && nativeHeight_ == height) return;
        nativeWidth_ = width;
        nativeHeight_ = height;
        nativeResolutionKnown_ = true;
        ApplyVideoOptions();
    }

    void RemoteSessionWindow::RefreshResolutionMenu()
    {
        using Core::LocalizationService;
        struct ScaleOption
        {
            std::wstring label;
            int percent;
            int width;
            int height;
        };

        auto const w = nativeWidth_;
        auto const h = nativeHeight_;
        const std::array nativeArgs{ std::to_wstring(w), std::to_wstring(h) };
        NativeResolutionItem().Text(nativeResolutionKnown_ ? LocalizationService::Format(L"Session_NativeResFmt", nativeArgs)
                                    : LocalizationService::GetString(L"Session_NativeResUnknown"));
        std::vector<ScaleOption> choices{ { std::wstring(LocalizationService::Format(L"Session_ScaleNativeFmt", nativeArgs)), 100, w, h } };
        for (int percent : {85, 75, 60, 50, 35})
        {
            auto const [sw, sh] = ScaledVideoSize(w, h, percent / 100.0);
            if (sw >= w || sh >= h) continue;
            const std::array args{ std::to_wstring(percent), std::to_wstring(sw), std::to_wstring(sh) };
            choices.push_back({ std::wstring(LocalizationService::Format(L"Session_ScalePercentFmt", args)), percent, sw, sh });
        }

        auto addBox = [&](int rw, int rh, int fw, int fh)
            {
                const std::array args{ std::to_wstring(rw), std::to_wstring(rh), std::to_wstring(fw), std::to_wstring(fh) };
                choices.push_back({ std::wstring(LocalizationService::Format(L"Session_ScaleBoxFmt", args)), 0, fw, fh });
            };

        constexpr std::array<std::pair<int, int>, 4> presets{ { { 2560, 1440 },{ 1920, 1080 },{ 1600, 900 },{ 1280, 720 } } };
        for (auto [rw, rh] : presets)
        {
            if (w < h) std::swap(rw, rh);
            auto const [fw, fh] = FitVideoSize(w, h, rw, rh);
            if (fw < w && fh < h && !std::ranges::any_of(choices, [&](auto const& option)
                                                         {
                                                             return option.width == fw && option.height == fh;
                                                         }))
                addBox(rw, rh, fw, fh);
        }

        std::size_t selected{};
        if (profile_.targetWidth > 0 && profile_.targetHeight > 0)
        {
            auto const [fw, fh] = FitVideoSize(w, h, profile_.targetWidth, profile_.targetHeight);
            const auto match = std::ranges::find_if(choices, [&](auto const& option)
                                                    {
                                                        return std::abs(option.width - fw) <= 8 && std::abs(option.height - fh) <= 8;
                                                    });
            if (match != choices.end()) selected = static_cast<std::size_t>(std::distance(choices.begin(), match));
            else if (fw < w || fh < h)
            {
                selected = choices.size();
                addBox(profile_.targetWidth, profile_.targetHeight, fw, fh);
            }
        }
        else
        {
            const auto match = std::ranges::find(choices, scalePercent_, &ScaleOption::percent);
            if (match != choices.end()) selected = static_cast<std::size_t>(std::distance(choices.begin(), match));
        }

        auto menu = ResolutionMenu();
        menu.Items().Clear();
        for (std::size_t index = 0; index < choices.size(); ++index)
        {
            auto const& option = choices[index];
            RadioMenuFlyoutItem item;
            item.GroupName(L"ResolutionScale");
            item.Text(option.label);
            item.IsChecked(index == selected);
            item.Click([weak = get_weak(), percent = option.percent, width = option.width, height = option.height](auto const&, auto const&)
                       {
                           if (auto self = weak.get())
                           {
                               self->scalePercent_ = percent > 0 ? percent : 100;
                               self->profile_.targetWidth = percent == 100 ? 0 : width;
                               self->profile_.targetHeight = percent == 100 ? 0 : height;
                               self->SaveProfile(false, true);
                               self->ApplyVideoOptions();
                           }
                       });
            menu.Items().Append(item);
        }
    }

    void RemoteSessionWindow::RefreshFrameRateMenu()
    {
        using Core::OsmiumSettings;
        using Core::LocalizationService;
        auto menu = FrameRateMenu();
        menu.Items().Clear();
        std::vector<int> choices{ OsmiumSettings::FollowHostFps, OsmiumSettings::LocalDisplayFps };
        choices.insert(choices.end(), OsmiumSettings::StreamFpsPresets.begin(), OsmiumSettings::StreamFpsPresets.end());
        if (fpsPreference_ > 0 && std::ranges::find(choices, fpsPreference_) == choices.end())
            choices.push_back(fpsPreference_);

        for (const int fps : choices)
        {
            RadioMenuFlyoutItem item;
            item.GroupName(L"FrameRate");
            item.Tag(box_value(to_hstring(fps)));
            item.IsChecked(fps == fpsPreference_);
            if (fps == OsmiumSettings::FollowHostFps)
                item.Text(LocalizationService::GetString(L"Set_FpsFollowHost"));
            else if (fps == OsmiumSettings::LocalDisplayFps)
                item.Text(LocalizationService::GetString(L"Set_FpsLocalDisplay"));
            else
            {
                const std::array arguments{ std::to_wstring(fps) };
                item.Text(LocalizationService::Format(L"Settings_FrameRateFmt", arguments));
            }
            item.Click([weak = get_weak()](IInspectable const& sender, RoutedEventArgs const& args)
                       {
                           if (auto self = weak.get()) self->Fps_Click(sender, args);
                       });
            menu.Items().Append(item);
        }
    }

    void RemoteSessionWindow::UpdateEffectiveFps()
    {
        using Core::OsmiumSettings;
        if (!session_ || !started_ || closed_) return;
        int hostHz{};
        if (const auto display = std::ranges::find(hostStatus_.Displays, hostStatus_.ActiveDisplayIndex, &Core::HostDisplayStatus::Index);
            display != hostStatus_.Displays.end())
            hostHz = display->RefreshRate;
        if (fpsPreference_ == OsmiumSettings::LocalDisplayFps && std::chrono::steady_clock::now() >= localRefreshUntil_)
        {
            localRefreshRate_ = Core::WindowRefreshRate(AppWindow());
            localRefreshUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        }
        const int fps = OsmiumSettings::ResolveStreamFps(fpsPreference_, localRefreshRate_, hostHz);
        if (profile_.fps == fps) return;
        profile_.fps = fps;
        ApplyVideoOptions();
    }

    void RemoteSessionWindow::Fps_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        fpsPreference_ = TagValue(sender);
        hasFpsOverride_ = true;
        localRefreshUntil_ = {};
        UpdateEffectiveFps();
        SaveProfile();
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

    void RemoteSessionWindow::ApplyVirtualAudio()
    {
        if (!session_ || !started_ || closed_) return;
        session_->Invoke<decltype(&Osmium_ClientSetVirtualAudio)>("Osmium_ClientSetVirtualAudio",
                                                                  profile_.enableVirtualSpeaker ? 1 : 0, profile_.enableVirtualMic ? 1 : 0,
                                                                  profile_.localMicDeviceId.empty() ? nullptr : profile_.localMicDeviceId.c_str());
    }

    void RemoteSessionWindow::RefreshLocalMicMenu()
    {
        auto menu = LocalMicMenu();
        menu.Text(Core::LocalizationService::GetString(L"Session_LocalMicHeader"));
        menu.Items().Clear();

        auto const* engine = Core::Engine::Current();
        const auto devices = engine ? engine->EnumerateMicrophones() : std::vector<OsmiumAudioDeviceInfo>{};
        if (devices.empty())
        {
            MenuFlyoutItem unavailable;
            unavailable.Text(Core::LocalizationService::GetString(L"Session_NoLocalMic"));
            unavailable.IsEnabled(false);
            menu.Items().Append(unavailable);
            VirtualMicItem().IsEnabled(false);
            return;
        }

        VirtualMicItem().IsEnabled(true);
        const auto deviceId = [](OsmiumAudioDeviceInfo const& device)
            {
                return std::string(device.id, std::find(std::begin(device.id), std::end(device.id), '\0'));
            };
        auto selected = std::ranges::find_if(devices, [&](auto const& device)
                                             {
                                                 return deviceId(device) == profile_.localMicDeviceId;
                                             });
        if (selected == devices.end())
            selected = std::ranges::find_if(devices, [](auto const& device)
                                            {
                                                return device.isDefault != 0;
                                            });
        if (selected == devices.end()) selected = devices.begin();
        const auto selectedId = deviceId(*selected);
        const bool changed = profile_.localMicDeviceId != selectedId;
        profile_.localMicDeviceId = selectedId;

        for (auto const& device : devices)
        {
            const auto id = deviceId(device);
            const auto name = to_hstring(std::string_view(device.name, std::find(std::begin(device.name), std::end(device.name), '\0')));
            RadioMenuFlyoutItem item;
            if (device.isDefault)
            {
                const std::array arguments{ std::wstring(name) };
                item.Text(Core::LocalizationService::Format(L"Session_MicDefaultFmt", arguments));
            }
            else
            {
                item.Text(name);
            }
            item.GroupName(L"LocalMicGroup");
            item.Tag(box_value(to_hstring(id)));
            item.IsChecked(id == selectedId);
            item.Click([weak = get_weak()](IInspectable const& sender, RoutedEventArgs const&)
                       {
                           if (auto self = weak.get(); self && self->session_ && !self->closed_)
                           {
                               self->profile_.localMicDeviceId = to_string(unbox_value<hstring>(sender.as<RadioMenuFlyoutItem>().Tag()));
                               self->SaveProfile(true);
                               if (self->profile_.enableVirtualMic) self->ApplyVirtualAudio();
                           }
                       });
            menu.Items().Append(item);
        }

        if (changed && menuOpen_ && profile_.enableVirtualMic) ApplyVirtualAudio();
    }

    void RemoteSessionWindow::VirtualAudio_Click(IInspectable const&, RoutedEventArgs const&)
    {
        profile_.enableVirtualSpeaker = VirtualSpeakerItem().IsChecked();
        profile_.enableVirtualMic = VirtualMicItem().IsChecked();
        ApplyVirtualAudio();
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

    bool RemoteSessionWindow::RestoreWindowPlacement(Core::RemoteSessionWindowSize const& placement, bool recenter)
    {
        if (placement.Width < 360 || placement.Height < 320) return false;
        const auto window = AppWindow();
        const auto display = winrt::Microsoft::UI::Windowing::DisplayArea::GetFromWindowId(window.Id(),
                                                                                           winrt::Microsoft::UI::Windowing::DisplayAreaFallback::Primary);
        if (!display) return false;
        const auto area = display.WorkArea();
        const auto scale = Core::WindowDpiScale(window);
        const auto width = static_cast<int>(std::min(static_cast<double>(area.Width), std::nearbyint(placement.Width * scale)));
        const auto height = static_cast<int>(std::min(static_cast<double>(area.Height), std::nearbyint(placement.Height * scale)));
        if (width <= 0 || height <= 0) return false;
        window.Resize(winrt::Windows::Graphics::SizeInt32{ width, height });
        if (recenter) Core::CenterWindowOnScreen(window, width, height);
        return true;
    }

    void RemoteSessionWindow::CaptureWindowPlacement()
    {
        using namespace Microsoft::UI::Windowing;
        if (fullscreen_ || closed_) return;
        const auto window = AppWindow();
        const auto presenter = window.Presenter().try_as<OverlappedPresenter>();
        if (!presenter) return;
        if (presenter.State() == OverlappedPresenterState::Maximized)
        {
            if (lastWindowPlacement_) lastWindowPlacement_->IsMaximized = true;
            return;
        }
        if (presenter.State() != OverlappedPresenterState::Restored) return;
        const auto size = window.Size();
        const auto scale = Core::WindowDpiScale(window);
        const auto width = static_cast<int>(std::nearbyint(size.Width / scale));
        const auto height = static_cast<int>(std::nearbyint(size.Height / scale));
        if (width >= 360 && height >= 320)
            lastWindowPlacement_ = Core::RemoteSessionWindowSize{ width, height, false };
    }

    void RemoteSessionWindow::Fullscreen_Click(IInspectable const&, RoutedEventArgs const&)
    {
        using namespace Microsoft::UI::Windowing;
        const auto window = AppWindow();
        if (!fullscreen_)
        {
            CaptureWindowPlacement();
            fullscreen_ = true;
            window.SetPresenter(AppWindowPresenterKind::FullScreen);
            Grid::SetRow(SessionToolbar(), 1);
            SessionToolbar().VerticalAlignment(VerticalAlignment::Top);
            FullscreenCollapseButton().Visibility(Visibility::Visible);
            FullscreenCornerMenu().Visibility(Visibility::Visible);
            UpdateFullscreenBarCorner();
            CollapseFullscreenBar();
        }
        else
        {
            window.SetPresenter(AppWindowPresenterKind::Overlapped);
            if (lastWindowPlacement_ && !lastWindowPlacement_->IsMaximized)
                RestoreWindowPlacement(*lastWindowPlacement_, false);
            else if (auto presenter = window.Presenter().try_as<OverlappedPresenter>())
                presenter.Maximize();
            fullscreen_ = false;
            fullscreenBarHideAt_.reset();
            pointerInFullscreenBar_ = false;
            FullscreenRevealButton().Visibility(Visibility::Collapsed);
            FullscreenCollapseButton().Visibility(Visibility::Collapsed);
            FullscreenCornerMenu().Visibility(Visibility::Collapsed);
            Grid::SetRow(SessionToolbar(), 0);
            SessionToolbar().VerticalAlignment(VerticalAlignment::Stretch);
            SessionToolbar().Visibility(Visibility::Visible);
            CaptureWindowPlacement();
        }
        FullscreenMenuItem().Text(Core::LocalizationService::GetString(fullscreen_ ? L"Session_FullscreenExit" : L"Session_FullscreenEnter"));
    }

    void RemoteSessionWindow::CollapseFullscreenBar()
    {
        if (!fullscreen_ || closed_) return;
        fullscreenBarHideAt_.reset();
        pointerInFullscreenBar_ = false;
        SessionToolbar().Visibility(Visibility::Collapsed);
        FullscreenRevealButton().Visibility(Visibility::Visible);
        InputSurface().Focus(FocusState::Programmatic);
    }

    void RemoteSessionWindow::UpdateFullscreenBarCorner()
    {
        FullscreenRevealButton().HorizontalAlignment(fullscreenBarOnLeft_ ? HorizontalAlignment::Left : HorizontalAlignment::Right);
        FullscreenLeftItem().IsChecked(fullscreenBarOnLeft_);
        FullscreenRightItem().IsChecked(!fullscreenBarOnLeft_);
    }

    void RemoteSessionWindow::ScheduleFullscreenBarHide()
    {
        if (fullscreen_ && !pointerInFullscreenBar_ && !menuOpen_ && SessionToolbar().Visibility() == Visibility::Visible)
            fullscreenBarHideAt_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
    }

    void RemoteSessionWindow::FullscreenReveal_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!fullscreen_ || closed_) return;
        fullscreenBarHideAt_.reset();
        pointerInFullscreenBar_ = true;
        ReleaseInput();
        SessionToolbar().Visibility(Visibility::Visible);
        FullscreenRevealButton().Visibility(Visibility::Collapsed);
        SessionMenuButton().Focus(FocusState::Programmatic);
    }

    void RemoteSessionWindow::FullscreenCollapse_Click(IInspectable const&, RoutedEventArgs const&)
    {
        CollapseFullscreenBar();
    }

    void RemoteSessionWindow::FullscreenCorner_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        fullscreenBarOnLeft_ = unbox_value<hstring>(sender.as<RadioMenuFlyoutItem>().Tag()) == L"Left";
        try
        {
            Core::SettingsService service(Core::ExecutableDirectory());
            auto settings = service.ReadSettings();
            settings.FullscreenBarOnLeft = fullscreenBarOnLeft_;
            service.SaveSettings(settings);
        }
        catch (...)
        {
        }
        UpdateFullscreenBarCorner();
        CollapseFullscreenBar();
    }

    void RemoteSessionWindow::FullscreenBar_PointerEntered(IInspectable const&, PointerRoutedEventArgs const&)
    {
        if (!fullscreen_) return;
        pointerInFullscreenBar_ = true;
        fullscreenBarHideAt_.reset();
        ReleaseInput();
    }

    void RemoteSessionWindow::FullscreenBar_PointerExited(IInspectable const&, PointerRoutedEventArgs const&)
    {
        if (!fullscreen_) return;
        pointerInFullscreenBar_ = false;
        ScheduleFullscreenBarHide();
    }

    void RemoteSessionWindow::Disconnect_Click(IInspectable const&, RoutedEventArgs const&)
    {
        Close();
    }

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
        catch (...)
        {
        }
    }

    void RemoteSessionWindow::ForwardPointer(PointerRoutedEventArgs const& args)
    {
        if (!CanInput() || mouseCapture_.Active()) return;
        const auto point = args.GetCurrentPoint(InputSurface());
        const auto viewport = VideoViewport();
        const double left = viewport.X, top = viewport.Y, width = viewport.Width, height = viewport.Height;
        auto u = (point.Position().X - left) / std::max(1.0, width);
        auto v = (point.Position().Y - top) / std::max(1.0, height);
        float x = static_cast<float>(displayMode_ == 5 ? u - std::floor(u) : std::clamp(u, 0.0, 1.0));
        float y = static_cast<float>(displayMode_ == 5 ? v - std::floor(v) : std::clamp(v, 0.0, 1.0));
        switch (quarterTurns_)
        {
            case 1:
            {
                const auto old = x; x = y; y = 1 - old; break;
            } case 2: x = 1 - x; y = 1 - y; break;
            case 3:
            {
                const auto old = x; x = 1 - y; y = old; break;
            }
        }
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
        if (mouseCapture_.Active())
        {
            args.Handled(true); return;
        }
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
        if (mouseCapture_.Active())
        {
            args.Handled(true); return;
        }
        if (panning_)
        {
            panning_ = false; args.Handled(true);
        }
        else ForwardPointer(args);
        InputSurface().ReleasePointerCapture(args.Pointer());
    }

    void RemoteSessionWindow::Input_PointerMoved(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (mouseCapture_.Active())
        {
            args.Handled(true); return;
        }
        if (ContinuePan(args.GetCurrentPoint(InputSurface()).Position())) args.Handled(true);
        else ForwardPointer(args);
    }

    void RemoteSessionWindow::Input_PointerWheelChanged(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (!CanInput()) return;
        if (mouseCapture_.Active())
        {
            args.Handled(true); return;
        }
        auto properties = args.GetCurrentPoint(InputSurface()).Properties();
        const auto delta = properties.MouseWheelDelta();
        auto x = properties.IsHorizontalMouseWheel() ? delta : 0;
        auto y = properties.IsHorizontalMouseWheel() ? 0 : delta;
        if (profile_.reverseScrollDirection) y = -y;
        session_->Invoke<decltype(&Osmium_ClientSendMouseWheel)>("Osmium_ClientSendMouseWheel",
                                                                 static_cast<int16_t>(std::clamp(x, -32768, 32767)), static_cast<int16_t>(std::clamp(y, -32768, 32767)));
        args.Handled(true);
    }

    void RemoteSessionWindow::Input_PointerCaptureLost(IInspectable const&, PointerRoutedEventArgs const&)
    {
        if (!mouseCapture_.Active()) ReleaseInput();
    }
    void RemoteSessionWindow::Input_LostFocus(IInspectable const&, RoutedEventArgs const&)
    {
        ReleaseInput();
    }

    void RemoteSessionWindow::ForwardKey(KeyRoutedEventArgs const& args, bool down)
    {
        const auto key = static_cast<std::uint16_t>(args.Key());
        if (HandleShortcut(key, down))
        {
            args.Handled(true); return;
        }
        if (!CanInput() || !HasInputFocus()) return;
        const auto status = args.KeyStatus();
        auto vk = key;
        if (vk == 0 || vk >= 255 || vk == 0x5B || vk == 0x5C) return;
        auto scan = static_cast<uint16_t>((status.ScanCode & 0xff) | (status.IsExtendedKey ? 0xE000 : 0));
        vk = Core::SessionMouseCapture::ExactVirtualKey(vk, scan);
        if (scan == 0xE02A || scan == 0xE036) return;
        if (vk == 0x13) scan = 0xE145;
        else if (vk == 0x2C) scan = 0xE037;
        else if (vk == 0x90) scan = 0xE045;
        const auto id = scan ? scan : static_cast<uint16_t>(0x300 + vk);
        auto found = pressedKeys_.find(id);
        if (!down && found == pressedKeys_.end()) return;
        if (down && found != pressedKeys_.end() && ((vk >= 0xA0 && vk <= 0xA5) || vk == 0x14 || vk == 0x90 || vk == 0x91))
        {
            args.Handled(true); return;
        }
        const int edge = down ? (found == pressedKeys_.end() ? 1 : 3) : 2;
        if (down) pressedKeys_.try_emplace(id, scan, vk);
        else
        {
            scan = found->second.first; vk = found->second.second; pressedKeys_.erase(found);
        }
        if (physicalKeyboard_)
            session_->Invoke<decltype(&Osmium_ClientSendKeyboardKey)>("Osmium_ClientSendKeyboardKey", scan, vk, edge, keyboardMapping_);
        else
            session_->Invoke<decltype(&Osmium_ClientSendKey)>("Osmium_ClientSendKey", vk, static_cast<uint16_t>(scan & 0xff), down ? 1 : 0, scan >> 8 == 0xE0 ? 1 : 0);
        if (down && vk == 0x13)
        {
            if (physicalKeyboard_) session_->Invoke<decltype(&Osmium_ClientSendKeyboardKey)>("Osmium_ClientSendKeyboardKey", scan, vk, 2, keyboardMapping_);
            else session_->Invoke<decltype(&Osmium_ClientSendKey)>("Osmium_ClientSendKey", vk, static_cast<uint16_t>(scan & 0xff), 0, 1);
            pressedKeys_.erase(id);
        }
        args.Handled(true);
    }

    void RemoteSessionWindow::Input_KeyDown(IInspectable const&, KeyRoutedEventArgs const& args)
    {
        ForwardKey(args, true);
    }
    void RemoteSessionWindow::Input_KeyUp(IInspectable const&, KeyRoutedEventArgs const& args)
    {
        ForwardKey(args, false);
    }

    void RemoteSessionWindow::ReleaseInput()
    {
        panning_ = false;
        ReleaseMouseCapture();
        pressedKeys_.clear();
        if (!session_ || !started_) return;
        session_->Invoke<decltype(&Osmium_ClientReleaseHeldInput)>("Osmium_ClientReleaseHeldInput", 1);
        session_->Invoke<decltype(&Osmium_ClientResetKeyboard)>("Osmium_ClientResetKeyboard");
    }

    void RemoteSessionWindow::SaveProfile(bool rememberLocalMic, bool rememberScale) noexcept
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
            saved.ScalePercent = scalePercent_;
            if (rememberScale) settings.ClientScalePercent = scalePercent_;
            saved.Fps = hasFpsOverride_ ? fpsPreference_ : 0;
            saved.AutoAdjustBitrate = autoAdjustBitrate_;
            saved.BitrateKbps = preferredBitrateKbps_;
            saved.EnableHdr = profile_.enableHdr;
            saved.EnableYuv444 = profile_.enableYuv444;
            saved.EnableVsync = profile_.enableVsync;
            saved.KeyboardMapping = static_cast<Core::RemoteKeyboardMapping>(keyboardMapping_);
            saved.PreferVirtualKeyboard = preferVirtualKeyboard_;
            saved.VirtualSpeaker = profile_.enableVirtualSpeaker;
            saved.VirtualMic = profile_.enableVirtualMic;
            saved.LocalMicDeviceId = to_hstring(profile_.localMicDeviceId);
            if (rememberLocalMic) settings.PreferredLocalMicDeviceId = saved.LocalMicDeviceId;
            saved.DisplayIndex = savedDisplayIndex_;
            saved.SharedClipboard = viewModel_.SharedClipboard();
            saved.FileTransfer = viewModel_.FileTransfer();
            saved.MouseMode = static_cast<Core::RemoteMouseMode>(profile_.mouseMode);
            if (lastWindowPlacement_) settings.RemoteSessionWindowSizes[session_->DeviceId()] = *lastWindowPlacement_;
            settings.PreferredMouseMode = static_cast<Core::RemoteMouseMode>(profile_.mouseMode);
            service.SaveSettings(settings);
        }
        catch (...)
        {
        }
    }

    void RemoteSessionWindow::ApplyHostStatus(Core::HostSessionStatus status)
    {
        const bool wasAllowed = hostStatus_.InputAllowed;
        const bool wasSecure = hostStatus_.RequiresSecureDesktopInput();
        const bool keyboardChanged = !hostStatusReceived_ || status.PhysicalKeyboard != physicalKeyboard_;
        const bool actionChanged = !status.LastAction.empty() &&
            (status.LastActionSequence != hostStatus_.LastActionSequence || status.LastAction != hostStatus_.LastAction);
        if (status.SmartMouse && status.SmartMouse->Sequence != smartMouseSequence_)
        {
            smartMouseSequence_ = status.SmartMouse->Sequence;
            smartMouseReceived_ = std::chrono::steady_clock::now();
        }
        hostStatus_ = std::move(status);
        hostStatusReceived_ = true;
        UpdateNativeResolution(hostStatus_.NativeWidth, hostStatus_.NativeHeight);
        UpdateEffectiveFps();
        if (pendingDisplayIndex_ >= 0 && pendingDisplayIndex_ == hostStatus_.ActiveDisplayIndex)
            pendingDisplayIndex_ = -1;
        if (keyboardChanged)
        {
            ReleaseInput();
            physicalKeyboard_ = hostStatus_.PhysicalKeyboard;
            if (physicalKeyboard_ && hostStatus_.VirtualKeyboardAllowed)
                session_->Invoke<decltype(&Osmium_ClientPreferVirtualKeyboard)>("Osmium_ClientPreferVirtualKeyboard", preferVirtualKeyboard_ ? 1 : 0);
        }
        if ((wasAllowed && !hostStatus_.InputAllowed) || (!wasSecure && hostStatus_.RequiresSecureDesktopInput())) ReleaseInput();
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
            build(HostScaleMenu(), display.Scales, display.Scale, 1, [](int n)
                  {
                      return to_hstring(n) + L"%";
                  });
            build(HostRefreshMenu(), display.RefreshRates, display.RefreshRate, 2, [](int n)
                  {
                      return to_hstring(n) + L" Hz";
                  });
            build(HostOrientationMenu(), display.Orientations, display.Orientation, 4, [](int n)
                  {
                      constexpr std::array labels{ L"Landscape", L"Portrait", L"Landscape (flipped)", L"Portrait (flipped)" };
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
        if (!closed_)
        {
            if (!fullscreen_ || !pointerInFullscreenBar_) InputSurface().Focus(FocusState::Programmatic);
            ScheduleFullscreenBarHide();
        }
    }

    Rect RemoteSessionWindow::VideoViewport()
    {
        const double sw = std::max(1.0, InputSurface().ActualWidth()), sh = std::max(1.0, InputSurface().ActualHeight());
        const auto srcW = videoWidth_ > 0 ? videoWidth_ : hostStatus_.StreamWidth;
        const auto srcH = videoHeight_ > 0 ? videoHeight_ : hostStatus_.StreamHeight;
        if (srcW <= 0 || srcH <= 0 || displayMode_ == 1) return { 0, 0, static_cast<float>(sw), static_cast<float>(sh) };
        const double scale = std::max(0.1f, VideoPanel().CompositionScaleX());
        const double vw = (quarterTurns_ % 2 ? srcH : srcW) / scale, vh = (quarterTurns_ % 2 ? srcW : srcH) / scale;
        if (displayMode_ == 5) return { 0, 0, static_cast<float>(vw), static_cast<float>(vh) };
        const auto fit = std::min(sw / vw, sh / vh);
        const auto zoom = displayMode_ == 2 ? 1.0 : displayMode_ == 3 ? std::max(sw / vw, sh / vh) :
            displayMode_ == 4 ? std::max(1.0, fit) : fit;
        const auto w = vw * zoom, h = vh * zoom;
        return { static_cast<float>((sw - w - panX_ * std::max(0.0, w - sw)) * 0.5),
            static_cast<float>((sh - h - panY_ * std::max(0.0, h - sh)) * 0.5),
            static_cast<float>(w), static_cast<float>(h) };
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


    void RemoteSessionWindow::AuxFeatures_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!session_ || closed_) return;
        const auto clipboard = SharedClipboardItem().IsChecked();
        const auto files = FileTransferItem().IsChecked();
        session_->SetAuxFeatures(clipboard, files);
        viewModel_.SharedClipboard(clipboard);
        viewModel_.FileTransfer(files);
        if (!files) viewModel_.TransferStatus(L"");
        SaveProfile();
        viewModel_.HostNotice(clipboard || files ? L"Session transfer options updated" : L"Clipboard and file transfer disabled");
        noticeExpires_ = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }

    void RemoteSessionWindow::UpdateAuxFeatures(Core::EmbeddedClientSession::Snapshot const& snapshot)
    {
        const auto features = session_->ReadAuxFeatures();
        if (!features) return;
        viewModel_.SharedClipboard(features->Local.SharedClipboardEnabled);
        viewModel_.FileTransfer(features->Local.FileTransferEnabled);
        if (snapshot.transferRevision != transferRevision_)
        {
            transferRevision_ = snapshot.transferRevision;
            if (snapshot.transferProgress)
            {
                const auto& progress = *snapshot.transferProgress;
                if (progress.TransferType == Core::AuxTransferType::FileBatch || progress.TransferType == Core::AuxTransferType::FileWorkspaceData)
                {
                    using State = Core::AuxTransferState;
                    const auto percent = progress.TotalBytes > 0 ?
                        std::clamp(100.0 * progress.TransferredBytes / progress.TotalBytes, 0.0, 100.0) : 0.0;
                    const auto state = progress.State == State::Completed ? L"Completed" : progress.State == State::Failed ? L"Failed" :
                        progress.State == State::Rejected ? L"Rejected" : progress.State == State::Cancelled ? L"Cancelled" : L"Transferring";
                    viewModel_.TransferStatus(hstring(std::format(L"{}: {} — {} ({:.0f}%)", progress.IsOutgoing ? L"Sending" : L"Receiving",
                                                                  progress.SummaryName, state, progress.State == State::Completed ? 100.0 : percent)));
                    transferExpires_ = std::chrono::steady_clock::now() +
                        ((progress.State == State::Started || progress.State == State::Progress) ? std::chrono::seconds(30) : std::chrono::seconds(5));
                }
                else if (progress.State == Core::AuxTransferState::Rejected)
                {
                    viewModel_.HostNotice(L"Clipboard transfer was rejected by the peer");
                    noticeExpires_ = std::chrono::steady_clock::now() + std::chrono::seconds(4);
                }
            }
        }
        if (features->Local.FileTransferEnabled && features->ConfigAcknowledged && !features->HostAllowsFileTransfer)
        {
            viewModel_.TransferStatus(L"The host has disabled file transfer");
            transferExpires_ = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        }
        else if (!viewModel_.TransferStatus().empty() && std::chrono::steady_clock::now() >= transferExpires_)
            viewModel_.TransferStatus(L"");
    }

    bool RemoteSessionWindow::HasInputFocus()
    {
        auto root = Root().XamlRoot();
        if (!root) return false;
        auto focused = FocusManager::GetFocusedElement(root);
        return focused == InputSurface();
    }

    bool RemoteSessionWindow::HandleShortcut(std::uint16_t key, bool down)
    {
        if (!down) return shortcutKeys_.erase(key) != 0;
        if (shortcutKeys_.contains(key)) return true;
        if (!focused_ || menuOpen_ || !HasInputFocus() ||
            !Core::SessionMouseCapture::KeyDown(0x11) || !Core::SessionMouseCapture::KeyDown(0x12) ||
            !Core::SessionMouseCapture::KeyDown(0x10)) return false;
        if (key != 'M' && key != 'Q' && key != 'F' && key != 'O') return false;
        shortcutKeys_.insert(key);
        ReleaseInput();
        switch (key)
        {
            case 'M': ToggleCapture_Click(nullptr, nullptr); break;
            case 'Q': DispatcherQueue().TryEnqueue([weak = get_weak()]
                                                   {
                                                       if (auto self = weak.get()) self->Close();
                                                   }); break;
            case 'F': Fullscreen_Click(nullptr, nullptr); break;
            case 'O': viewModel_.ShowStats(!viewModel_.ShowStats()); break;
        }
        return true;
    }

    void RemoteSessionWindow::ApplyMouseMode()
    {
        if (!session_ || !started_) return;
        session_->Invoke<decltype(&Osmium_ClientSetMouseMode)>("Osmium_ClientSetMouseMode", profile_.mouseMode, profile_.mouseMode != 1 ? 1 : 0);
        appliedCursorShape_ = -2;
        ApplyRemoteCursor();
    }

    void RemoteSessionWindow::MouseMode_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseMouseCapture();
        profile_.mouseMode = std::clamp(TagValue(sender), 0, 2);
        capturePaused_ = false;
        smartMouseReceived_ = {};
        ApplyMouseMode();
    }

    void RemoteSessionWindow::ToggleCapture_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (profile_.mouseMode == 0) return;
        if (mouseCapture_.Active() || !capturePaused_) ReleaseMouseCapture(true);
        else
        {
            capturePaused_ = false; UpdateMouseCapture();
        }
    }

    void RemoteSessionWindow::Input_PointerEntered(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        ForwardPointer(args);
        UpdateMouseCapture();
    }

    void RemoteSessionWindow::UpdateMouseCapture()
    {
        const bool smartFresh = hostStatus_.SmartMouse && hostStatus_.MouseMode == 2 &&
            hostStatus_.SmartMouse->DisplayIndex == hostStatus_.ActiveDisplayIndex &&
            std::chrono::steady_clock::now() - smartMouseReceived_ <= std::chrono::milliseconds(3500);
        const bool wantsRelative = profile_.mouseMode == 1 || (profile_.mouseMode == 2 && smartFresh && hostStatus_.SmartMouse->Mode == 2);
        const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(AppWindow().Id());
        if (!CanInput() || !firstFrame_ || !HasInputFocus() || pendingDisplayIndex_ >= 0 ||
            hostStatus_.RequiresSecureDesktopInput() || capturePaused_ || panning_ ||
            !Core::SessionMouseCapture::IsForeground(hwnd) || !wantsRelative)
        {
            const bool restore = mouseCapture_.Active() && profile_.mouseMode == 2 && smartFresh && !wantsRelative;
            ReleaseMouseCapture();
            if (restore) RestoreSmartCursor();
            return;
        }
        if (mouseCapture_.Active()) return;
        if (Core::SessionMouseCapture::AnyButtonDown()) return;
        auto root = InputSurface().XamlRoot();
        if (!root) return;
        const auto scale = root.RasterizationScale();
        if (scale <= 0 || InputSurface().ActualWidth() < 16 || InputSurface().ActualHeight() < 16) return;
        const auto topLeft = InputSurface().TransformToVisual(nullptr).TransformPoint({ 0, 0 });
        const auto point = Core::SessionMouseCapture::CursorInClient(hwnd);
        if (!point) return;
        const double x = point->first / scale - topLeft.X, y = point->second / scale - topLeft.Y;
        const auto viewport = VideoViewport();
        if (x < 0 || y < 0 || x >= InputSurface().ActualWidth() || y >= InputSurface().ActualHeight() ||
            x < viewport.X || y < viewport.Y || x >= viewport.X + viewport.Width || y >= viewport.Y + viewport.Height) return;
        const auto centerX = static_cast<int>(std::lround((topLeft.X + InputSurface().ActualWidth() * 0.5) * scale));
        const auto centerY = static_cast<int>(std::lround((topLeft.Y + InputSurface().ActualHeight() * 0.5) * scale));
        if (mouseCapture_.Capture(hwnd, centerX, centerY, session_, quarterTurns_, profile_.swapMouseButtons, profile_.reverseScrollDirection))
        {
            captureVisualActive_ = true;
            appliedCursorShape_ = -2;
            ApplyRemoteCursor();
        }
    }

    void RemoteSessionWindow::ReleaseMouseCapture(bool pause)
    {
        if (pause) capturePaused_ = true;
        mouseCapture_.Release();
        if (captureVisualActive_)
        {
            captureVisualActive_ = false;
            appliedCursorShape_ = -2;
        }
        ApplyRemoteCursor();
    }

    void RemoteSessionWindow::RestoreSmartCursor()
    {
        if (!hostStatus_.SmartMouse || !hostStatus_.SmartMouse->X || !hostStatus_.SmartMouse->Y) return;
        auto root = InputSurface().XamlRoot();
        if (!root) return;
        auto x = *hostStatus_.SmartMouse->X, y = *hostStatus_.SmartMouse->Y;
        switch (quarterTurns_)
        {
            case 1:
            {
                auto old = x; x = 1 - y; y = old; break;
            }
            case 2: x = 1 - x; y = 1 - y; break;
            case 3:
            {
                auto old = x; x = y; y = 1 - old; break;
            }
        }
        const auto viewport = VideoViewport();
        const double localX = viewport.X + x * viewport.Width, localY = viewport.Y + y * viewport.Height;
        if (localX < 0 || localY < 0 || localX >= InputSurface().ActualWidth() || localY >= InputSurface().ActualHeight()) return;
        const auto origin = InputSurface().TransformToVisual(nullptr).TransformPoint({ 0, 0 });
        const auto scale = root.RasterizationScale();
        Core::SessionMouseCapture::MoveCursorInClient(winrt::Microsoft::UI::GetWindowFromWindowId(AppWindow().Id()),
                                                      static_cast<int>(std::lround((origin.X + localX) * scale)), static_cast<int>(std::lround((origin.Y + localY) * scale)));
    }

    void RemoteSessionWindow::ApplyRemoteCursor()
    {
        if (closed_) return;
        using namespace Microsoft::UI::Input;
        const bool captured = mouseCapture_.Active();
        const bool hide = captured || (!capturePaused_ && focused_ && !menuOpen_ && firstFrame_ && !linkInterrupted_ && profile_.mouseMode == 2 && hostStatus_.SmartMouse &&
                                       hostStatus_.SmartMouse->DisplayIndex == hostStatus_.ActiveDisplayIndex &&
                                       hostStatus_.SmartMouse->Visibility == 2 && std::chrono::steady_clock::now() - smartMouseReceived_ < std::chrono::milliseconds(3500));
        const int shape = hide ? -3 : cursorShape_;
        viewModel_.MouseStatus(captured ? L"Mouse captured · Ctrl+Alt+Shift+M" : capturePaused_ ? L"Mouse capture paused" :
                               profile_.mouseMode == 0 ? L"Controller mouse" : profile_.mouseMode == 1 ? L"Virtual mouse" : L"Smart mouse");
        if (appliedCursorShape_ == shape) return;
        appliedCursorShape_ = shape;
        try
        {
            if (hide)
            {
                if (!blankCursor_) blankCursor_ = InputDesktopResourceCursor::CreateFromModule(L"OsmiumEngine.dll", 101);
                InputSurface().CustomCursor(blankCursor_);
                return;
            }
            if (shape <= 0 || shape == 32512)
            {
                InputSurface().CustomCursor(nullptr);
                return;
            }
            auto it = cursorCache_.find(shape);
            if (it == cursorCache_.end())
            {
                auto systemShape = InputSystemCursorShape::Arrow;
                switch (shape)
                {
                    case 32513: systemShape = InputSystemCursorShape::IBeam; break;
                    case 32514: systemShape = InputSystemCursorShape::Wait; break;
                    case 32515: systemShape = InputSystemCursorShape::Cross; break;
                    case 32516: systemShape = InputSystemCursorShape::UpArrow; break;
                    case 32642: systemShape = InputSystemCursorShape::SizeNorthwestSoutheast; break;
                    case 32643: systemShape = InputSystemCursorShape::SizeNortheastSouthwest; break;
                    case 32644: systemShape = InputSystemCursorShape::SizeWestEast; break;
                    case 32645: systemShape = InputSystemCursorShape::SizeNorthSouth; break;
                    case 32646: systemShape = InputSystemCursorShape::SizeAll; break;
                    case 32648: systemShape = InputSystemCursorShape::UniversalNo; break;
                    case 32649: systemShape = InputSystemCursorShape::Hand; break;
                    case 32650: systemShape = InputSystemCursorShape::AppStarting; break;
                    case 32651: systemShape = InputSystemCursorShape::Help; break;
                }
                it = cursorCache_.emplace(shape, InputSystemCursor::Create(systemShape)).first;
            }
            InputSurface().CustomCursor(it->second);
        }
        catch (...)
        {
            InputSurface().CustomCursor(nullptr);
        }
    }

}
