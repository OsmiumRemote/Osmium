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
import Osmium.Core.Win32CursorHelper;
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
        InitializeNetworkOsd();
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
        ImmersiveFullscreenMenuItem().Text(LocalizationService::GetString(L"Session_ImmersiveFullscreen"));
        Closed([weak = get_weak()](auto const&, auto const&)
               {
                   if (auto self = weak.get()) self->Stop();
               });
        Activated([weak = get_weak()](auto const&, WindowActivatedEventArgs const& args)
                  {
                      if (auto self = weak.get())
                      {
                          self->m_focused = args.WindowActivationState() != WindowActivationState::Deactivated;
                          if (!self->m_focused) self->ReleaseInput();
                      }
                  });
        AppWindow().Changed([weak = get_weak()](auto const&, Microsoft::UI::Windowing::AppWindowChangedEventArgs const& args)
                            {
                                if (auto self = weak.get(); self && self->m_trackingWindowPlacement &&
                                    (args.DidSizeChange() || args.DidPresenterChange()))
                                    self->CaptureWindowPlacement();
                            });
        VideoPanel().CompositionScaleChanged([weak = get_weak()](auto const&, auto const&)
                                             {
                                                 if (auto self = weak.get()) self->Resize();
                                             });
        m_timer = DispatcherQueue().CreateTimer();
        m_timer.Interval(std::chrono::milliseconds(100));
        m_timer.Tick([weak = get_weak()](auto const&, auto const&)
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

    void RemoteSessionWindow::BeginConnection(hstring const& targetName)
    {
        if (m_session || m_closed) return;
        m_connectionPending = true;
        m_connectionFailed = false;
        m_viewModel.HostTitle(targetName.empty() ? L"Osmium" : targetName);
        m_viewModel.StatusText(Core::LocalizationService::GetString(L"Assist_Connecting"));
        m_viewModel.Waiting(true);
        ConnectionProgressRing().IsActive(true);
        ConnectionCancelButton().Content(box_value(hstring(Core::LocalizationService::GetString(L"Assist_CancelBtn"))));
        ConnectionCancelButton().Visibility(Visibility::Visible);
        SessionToolbar().Visibility(Visibility::Collapsed);
        Title(L"Osmium · " + m_viewModel.HostTitle());
    }

    void RemoteSessionWindow::ReportConnectionStage(hstring const& stage)
    {
        if (!m_connectionPending || m_connectionFailed || m_closed) return;
        m_viewModel.Waiting(true);
        m_viewModel.StatusText(stage);
    }

    void RemoteSessionWindow::ShowConnectionFailure(hstring const& message)
    {
        if (!m_connectionPending || m_closed) return;
        m_connectionFailed = true;
        m_viewModel.Waiting(true);
        m_viewModel.StatusText(message);
        ConnectionProgressRing().IsActive(false);
        ConnectionCancelButton().Content(box_value(hstring(Core::LocalizationService::GetString(L"Dialog_Close"))));
    }

    void RemoteSessionWindow::CancelConnection_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_connectionPending) Close();
    }

    bool RemoteSessionWindow::AttachSession(hstring const& id)
    {
        if (m_session || m_closed) return false;
        m_connectionPending = false;
        m_connectionFailed = false;
        ConnectionCancelButton().Visibility(Visibility::Collapsed);
        SessionToolbar().Visibility(Visibility::Visible);
        m_session = Core::EmbeddedClientSession::Find(id);
        if (!m_session || m_session->StopRequested())
        {
            m_session.reset(); return false;
        }
        m_isLan = m_session->IsLan();
        m_profile = m_session->Profile();
        const auto& preferences = m_session->Preferences();
        m_fpsPreference = preferences.Fps;
        m_scalePercent = std::clamp(preferences.ClientScalePercent, 25, 100);
        m_autoAdjustBitrate = preferences.AutoAdjustBitrate;
        m_preferredBitrateKbps = preferences.BitrateKbps;
        m_fullscreenBarOnLeft = preferences.FullscreenBarOnLeft;
        UpdateFullscreenBarCorner();
        m_automaticRelayFallback = preferences.AutomaticRelayFallback;
        m_showNetworkOsd = preferences.ShowNetworkOsd;
        m_networkOsdSize = preferences.NetworkOverlaySize;
        try
        {
            const auto persisted = Core::SettingsService(Core::ExecutableDirectory()).ReadSettings();
            m_showNetworkOsd = persisted.ShowNetworkOsd;
            m_networkOsdSize = persisted.NetworkOverlaySize;
        }
        catch (...)
        {
        }
        UpdateNetworkOsdMenu();
        m_viewModel.HostTitle(hstring(m_session->HostName()));
        Title(L"Osmium · " + m_viewModel.HostTitle());
        m_viewModel.InputEnabled(!m_session->ViewOnly());
        m_viewModel.ShowStats(m_profile.showPerformanceOverlay);
        m_viewModel.SharedClipboard(preferences.EnableSharedClipboard);
        m_viewModel.FileTransfer(preferences.EnableFileTransfer);
        m_viewModel.Volume(preferences.ClientOutputVolume);
        m_viewModel.Muted(m_viewModel.Volume() == 0);
        m_previousVolume = m_viewModel.Volume() > 0 ? static_cast<int>(m_viewModel.Volume()) : 100;
        m_displayMode = static_cast<int>(preferences.DisplayMode);
        if (auto found = preferences.RemoteSessionProfiles.find(m_session->DeviceId()); found != preferences.RemoteSessionProfiles.end())
        {
            m_scalePercent = std::clamp(found->second.ScalePercent, 25, 100);
            m_hasFpsOverride = found->second.Fps != 0;
            if (m_hasFpsOverride) m_fpsPreference = found->second.Fps;
            m_autoAdjustBitrate = found->second.AutoAdjustBitrate;
            if (found->second.BitrateKbps > 0) m_preferredBitrateKbps = found->second.BitrateKbps;
            m_keyboardMapping = static_cast<int>(found->second.KeyboardMapping);
            m_preferVirtualKeyboard = found->second.PreferVirtualKeyboard;
            m_savedDisplayIndex = found->second.DisplayIndex;
            m_viewModel.SharedClipboard(found->second.SharedClipboard);
            m_viewModel.FileTransfer(found->second.FileTransfer);
        }
        if (m_isLan)
        {
            ClipboardFilesMenu().Visibility(Visibility::Collapsed);
            InstallHostDriversItem().Visibility(Visibility::Collapsed);
            UninstallHostDriversItem().Visibility(Visibility::Collapsed);
            AutomaticRelayFallbackItem().Visibility(Visibility::Collapsed);
            m_viewModel.SharedClipboard(false);
            m_viewModel.FileTransfer(false);
        }
        else
        {
            ClipboardFilesMenu().Visibility(Visibility::Visible);
            InstallHostDriversItem().Visibility(Visibility::Visible);
            UninstallHostDriversItem().Visibility(Visibility::Visible);
            AutomaticRelayFallbackItem().Visibility(Visibility::Visible);
        }
        VsyncItem().IsChecked(m_profile.enableVsync);
        HdrItem().IsChecked(m_profile.enableHdr);
        YuvItem().IsChecked(m_profile.enableYuv444);
        VirtualSpeakerItem().IsChecked(m_profile.enableVirtualSpeaker);
        VirtualMicItem().IsChecked(m_profile.enableVirtualMic);
        VirtualKeyboardItem().IsChecked(m_preferVirtualKeyboard);
        const auto remembered = preferences.RemoteSessionWindowSizes.find(m_session->DeviceId());
        if (remembered == preferences.RemoteSessionWindowSizes.end() || !RestoreWindowPlacement(remembered->second, true))
        {
            Core::ResizeWindowWithDpi(AppWindow(), *this, 1280, 800);
            Core::CenterWindowOnScreen(AppWindow(), 1280, 800);
        }
        CaptureWindowPlacement();
        if (m_profile.windowMode == 1 || remembered == preferences.RemoteSessionWindowSizes.end() || remembered->second.IsMaximized)
        {
            if (auto presenter = AppWindow().Presenter().try_as<Microsoft::UI::Windowing::OverlappedPresenter>())
                presenter.Maximize();
            CaptureWindowPlacement();
        }
        m_trackingWindowPlacement = true;
        if (m_loaded) Start();
        return true;
    }

    void RemoteSessionWindow::Root_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        m_loaded = true;
        Start();
    }

    void RemoteSessionWindow::Start()
    {
        if (!m_session || m_started || m_closed) return;
        const auto scale = std::max(0.1f, VideoPanel().CompositionScaleX());
        const auto width = std::max(64, static_cast<int>(std::ceil(std::max(320.0, VideoPanel().ActualWidth()) * scale)));
        const auto height = std::max(64, static_cast<int>(std::ceil(std::max(200.0, VideoPanel().ActualHeight()) * scale)));
        ConnectionProgressRing().IsActive(true);
        if (!m_session->Start(get_abi(VideoPanel()), width, height, scale))
        {
            m_viewModel.StatusText(L"Could not initialize the remote video pipeline");
            m_viewModel.Waiting(false);
            m_session->Finish();
            Close();
            return;
        }
        m_started = true;
        UpdateEffectiveFps();
        m_startTime = std::chrono::steady_clock::now();
        m_session->Invoke<decltype(&Osmium_ClientSetDisplayMode)>("Osmium_ClientSetDisplayMode", m_displayMode);
        RefreshLocalMicMenu();
        ApplyVirtualAudio();
        ApplyVolume();
        ApplyMouseMode();
        Resize();
        InputSurface().Focus(FocusState::Programmatic);
        m_timer.Start();
        if (m_profile.windowMode == 0) Fullscreen_Click(nullptr, nullptr);
    }

    void RemoteSessionWindow::Stop() noexcept
    {
        if (m_closed) return;
        StopDesktopPair(false);
        m_closed = true;
        try
        {
            if (m_timer) m_timer.Stop();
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
        m_mouseCapture.Release();
        try
        {
            InputSurface().CustomCursor(nullptr);
        }
        catch (...)
        {
        }
        m_cursorCache.clear();
        m_remoteCursorImage = nullptr;
        Core::DestroyCursorHandle(std::exchange(m_remoteCursorImageHandle, nullptr));
        m_remoteCursorImageShape = -1;
        m_blankCursor = nullptr;
        if (m_started) SaveProfile();
        if (m_session) m_session->Finish();
        m_session.reset();
    }

    bool RemoteSessionWindow::CanInput() const noexcept
    {
        return m_started && m_focused && !m_closed && !m_menuOpen && !m_virtualDisplayDialogOpen && !(m_fullscreen && m_pointerInFullscreenBar) && !m_linkInterrupted && !m_bossKeyHidden && m_session && !m_session->StopRequested() && !m_session->ViewOnly() && m_hostStatus.InputAllowed;
    }

    void RemoteSessionWindow::Tick()
    {
        if (!m_session || m_closed) return;
        CheckSessionVirtualDisplayRequestTimeout();
        UpdateDesktopPair();
        if (m_fullscreenBarHideAt && std::chrono::steady_clock::now() >= *m_fullscreenBarHideAt)
        {
            m_fullscreenBarHideAt.reset();
            if (m_fullscreen && !m_pointerInFullscreenBar && !m_menuOpen && !m_virtualDisplayDialogOpen) CollapseFullscreenBar();
        }
        auto snapshot = m_session->ReadSnapshot();
        if (m_session->StopRequested())
        {
            m_viewModel.StatusText(snapshot.endReason.empty() ? L"Remote session ended" : to_hstring(snapshot.endReason));
            Close();
            return;
        }
        if (m_fpsPreference == Core::OsmiumSettings::LocalDisplayFps && std::chrono::steady_clock::now() >= m_localRefreshUntil)
            UpdateEffectiveFps();
        m_firstFrame = snapshot.firstFrame;
        if (m_hostStatus.NativeWidth <= 0 || m_hostStatus.NativeHeight <= 0)
            UpdateNativeResolution(snapshot.stats.nativeWidth, snapshot.stats.nativeHeight);
        const bool interrupted = snapshot.stats.linkSilentMs > 2500;
        if (!m_linkInterrupted && interrupted) ReleaseInput();
        m_linkInterrupted = interrupted;
        m_cursorShape = snapshot.cursorShape;
        if (snapshot.cursorImageRevision != m_cursorImageRevision)
        {
            m_cursorImageRevision = snapshot.cursorImageRevision;
            auto previousCursor = std::move(m_remoteCursorImage);
            void* previousHandle = std::exchange(m_remoteCursorImageHandle, nullptr);
            m_remoteCursorImageShape = snapshot.cursorImageShape;
            if (snapshot.cursorImage)
            {
                auto cursor = Core::CreateBitmapCursor(std::span<std::uint8_t const>(*snapshot.cursorImage),
                                                       snapshot.cursorImageWidth, snapshot.cursorImageHeight, snapshot.cursorImageHotX,
                                                       snapshot.cursorImageHotY, snapshot.cursorImageHasColor, &m_remoteCursorImageHandle);
                if (cursor) m_remoteCursorImage = *cursor;
            }
            else m_remoteCursorImage = nullptr;
            ApplyRemoteCursor();
            previousCursor = nullptr;
            Core::DestroyCursorHandle(previousHandle);
        }
        if (snapshot.firstFrame)
        {
            m_viewModel.Waiting(false);
            ConnectionProgressRing().IsActive(false);
            m_viewModel.StatusText(snapshot.stats.linkSilentMs > 2500 ? L"Connection interrupted" : L"Connected");
        }
        if (snapshot.stats.videoWidth > 0 && snapshot.stats.videoHeight > 0)
        {
            m_videoWidth = snapshot.stats.videoWidth;
            m_videoHeight = snapshot.stats.videoHeight;
        }
        if (snapshot.hostStatus != m_lastHostStatus)
        {
            m_lastHostStatus = snapshot.hostStatus;
            if (auto status = Core::HostStatusJson::Parse(m_lastHostStatus)) ApplyHostStatus(std::move(*status));
        }
        if (snapshot.systemDisplay != m_lastSystemDisplay)
        {
            m_lastSystemDisplay = snapshot.systemDisplay;
            m_systemDisplay = Core::HostStatusJson::ParseSystemDisplay(m_lastSystemDisplay);
            UpdateHostControlState();
        }
        if (m_pendingDisplayIndex >= 0 && std::chrono::steady_clock::now() - m_displaySwitchStarted > std::chrono::milliseconds(1200))
        {
            m_pendingDisplayIndex = -1;
            UpdateHostControlState();
        }
        if (!m_restoredDisplay && snapshot.firstFrame && m_hostStatusReceived)
        {
            m_restoredDisplay = true;
            const auto& virtualDisplay = m_hostStatus.SessionVirtualDisplay;
            const bool viewingVirtual = virtualDisplay && virtualDisplay->Index >= 0 && virtualDisplay->Index == m_hostStatus.ActiveDisplayIndex;
            const bool savedIsVirtual = virtualDisplay && virtualDisplay->Index == m_savedDisplayIndex;
            if (!viewingVirtual && !savedIsVirtual && m_savedDisplayIndex >= 0 && m_savedDisplayIndex != m_hostStatus.ActiveDisplayIndex &&
                std::ranges::find(m_hostStatus.Displays, m_savedDisplayIndex, &Core::HostDisplayStatus::Index) != m_hostStatus.Displays.end())
                SwitchDisplay(m_savedDisplayIndex);
        }
        if (!m_viewModel.HostNotice().empty() && std::chrono::steady_clock::now() >= m_noticeExpires)
            m_viewModel.HostNotice(L"");
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - m_startTime).count();
        const auto& stats = snapshot.stats;
        m_viewModel.StatsText(hstring(std::format(L"{}  {}x{}  {:.1f} FPS\n{} ms RTT  {:.2f} Mbps  {:.2f}% loss\nDecode {:.2f} ms  Dropped {}  {:02}:{:02}:{:02}",
                                                  FormatRoute(stats.transportRoute), stats.videoWidth, stats.videoHeight, stats.fps,
                                                  stats.rttMs, stats.bitrateMbps, stats.packetLossPercent, stats.decodeLatencyMs, stats.droppedFrames,
                                                  seconds / 3600, seconds / 60 % 60, seconds % 60)));
        UpdateAuxFeatures(snapshot);
        SampleNetworkOsd(stats);
        UpdateMouseCapture();
        ApplyRemoteCursor();
        m_session->Invoke<decltype(&Osmium_ClientPollInput)>("Osmium_ClientPollInput", CanInput() && HasInputFocus() ? 1 : 0);
    }

    void RemoteSessionWindow::Video_SizeChanged(IInspectable const&, SizeChangedEventArgs const&)
    {
        Resize();
    }

    void RemoteSessionWindow::Resize()
    {
        if (!m_started || !m_session || m_closed) return;
        const auto scale = std::max(0.1f, VideoPanel().CompositionScaleX());
        const auto width = std::max(64, static_cast<int>(std::ceil(VideoPanel().ActualWidth() * scale)));
        const auto height = std::max(64, static_cast<int>(std::ceil(VideoPanel().ActualHeight() * scale)));
        if (width == m_lastWidth && height == m_lastHeight && scale == m_lastScale) return;
        m_lastWidth = width; m_lastHeight = height; m_lastScale = scale;
        m_session->Invoke<decltype(&Osmium_ClientResize)>("Osmium_ClientResize", width, height, scale);
    }

    void RemoteSessionWindow::SessionMenu_Opening(IInspectable const&, IInspectable const&)
    {
        m_menuOpen = true;
        m_fullscreenBarHideAt.reset();
        ReleaseInput();
        RefreshHostMenus();
        AutomaticRelayFallbackItem().Text(Core::LocalizationService::GetString(L"Session_AutomaticRelayFallback"));
        AutomaticRelayFallbackItem().IsChecked(m_automaticRelayFallback);
        RefreshLocalMicMenu();
        RefreshFrameRateMenu();
        RefreshResolutionMenu();
        ControllerMouseItem().IsChecked(m_profile.mouseMode == 0);
        VirtualMouseItem().IsChecked(m_profile.mouseMode == 1);
        SmartMouseItem().IsChecked(m_profile.mouseMode == 2);
        const std::array items{ FitItem(), StretchItem(), OriginalItem(), FillItem(), ExpandItem(), TileItem() };
        for (std::size_t i = 0; i < items.size(); ++i) items[i].IsChecked(m_displayMode == static_cast<int>(i));
        PhysicalItem().IsChecked(m_keyboardMapping == 0);
        LayoutItem().IsChecked(m_keyboardMapping == 1);
        PhysicalItem().IsEnabled(m_physicalKeyboard);
        LayoutItem().IsEnabled(m_physicalKeyboard);
        VirtualKeyboardItem().IsEnabled(m_physicalKeyboard && m_hostStatus.VirtualKeyboardAllowed);
    }

    void RemoteSessionWindow::DisplayMode_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseMouseCapture();
        m_displayMode = std::clamp(TagValue(sender), 0, 5);
        ResetPan();
        if (m_session) m_session->Invoke<decltype(&Osmium_ClientSetDisplayMode)>("Osmium_ClientSetDisplayMode", m_displayMode);
    }

    void RemoteSessionWindow::Rotate_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseMouseCapture();
        const auto delta = TagValue(sender);
        m_quarterTurns = delta == 0 ? 0 : (m_quarterTurns + delta + 4) % 4;
        ResetPan();
        if (m_session) m_session->Invoke<decltype(&Osmium_ClientSetViewRotation)>("Osmium_ClientSetViewRotation", m_quarterTurns);
    }

    void RemoteSessionWindow::Vsync_Click(IInspectable const&, RoutedEventArgs const&)
    {
        m_profile.enableVsync = VsyncItem().IsChecked();
        if (m_session) m_session->Invoke<decltype(&Osmium_ClientSetVsync)>("Osmium_ClientSetVsync", m_profile.enableVsync ? 1 : 0);
    }

    void RemoteSessionWindow::ApplyVideoOptions()
    {
        if (!m_session || !m_started || m_closed) return;
        const bool useNative = m_profile.targetWidth <= 0 || m_profile.targetHeight <= 0;
        const auto [effectiveWidth, effectiveHeight] = FitVideoSize(m_nativeWidth, m_nativeHeight, m_profile.targetWidth, m_profile.targetHeight);
        if (m_autoAdjustBitrate)
            m_profile.bitrateKbps = Core::OsmiumSettings::GetDefaultBitrateKbps(effectiveWidth, effectiveHeight, m_profile.fps, m_profile.enableYuv444);
        else if (m_preferredBitrateKbps > 0)
            m_profile.bitrateKbps = m_preferredBitrateKbps;
        const int maxBitrate = m_session->Preferences().UnlockBitrate ? 500000 : 150000;
        m_profile.bitrateKbps = std::clamp(m_profile.bitrateKbps, 500, maxBitrate);
        m_session->Invoke<decltype(&Osmium_ClientUpdateVideoParams)>("Osmium_ClientUpdateVideoParams",
                                                                     useNative ? 0 : effectiveWidth, useNative ? 0 : effectiveHeight, m_profile.fps, m_profile.bitrateKbps,
                                                                     m_profile.enableHdr ? 1 : 0, m_profile.enableYuv444 ? 1 : 0);
    }

    void RemoteSessionWindow::VideoOptions_Click(IInspectable const&, RoutedEventArgs const&)
    {
        m_profile.enableHdr = HdrItem().IsChecked();
        m_profile.enableYuv444 = YuvItem().IsChecked();
        ApplyVideoOptions();
    }

    void RemoteSessionWindow::UpdateNativeResolution(int width, int height)
    {
        if (width <= 0 || height <= 0) return;
        if (m_nativeResolutionKnown && m_nativeWidth == width && m_nativeHeight == height) return;
        m_nativeWidth = width;
        m_nativeHeight = height;
        m_nativeResolutionKnown = true;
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

        auto const w = m_nativeWidth;
        auto const h = m_nativeHeight;
        const std::array nativeArgs{ std::to_wstring(w), std::to_wstring(h) };
        NativeResolutionItem().Text(m_nativeResolutionKnown ? LocalizationService::Format(L"Session_NativeResFmt", nativeArgs)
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
        if (m_profile.targetWidth > 0 && m_profile.targetHeight > 0)
        {
            auto const [fw, fh] = FitVideoSize(w, h, m_profile.targetWidth, m_profile.targetHeight);
            const auto match = std::ranges::find_if(choices, [&](auto const& option)
                                                    {
                                                        return std::abs(option.width - fw) <= 8 && std::abs(option.height - fh) <= 8;
                                                    });
            if (match != choices.end()) selected = static_cast<std::size_t>(std::distance(choices.begin(), match));
            else if (fw < w || fh < h)
            {
                selected = choices.size();
                addBox(m_profile.targetWidth, m_profile.targetHeight, fw, fh);
            }
        }
        else
        {
            const auto match = std::ranges::find(choices, m_scalePercent, &ScaleOption::percent);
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
                               self->m_scalePercent = percent > 0 ? percent : 100;
                               self->m_profile.targetWidth = percent == 100 ? 0 : width;
                               self->m_profile.targetHeight = percent == 100 ? 0 : height;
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
        if (m_fpsPreference > 0 && std::ranges::find(choices, m_fpsPreference) == choices.end())
            choices.push_back(m_fpsPreference);

        for (const int fps : choices)
        {
            RadioMenuFlyoutItem item;
            item.GroupName(L"FrameRate");
            item.Tag(box_value(to_hstring(fps)));
            item.IsChecked(fps == m_fpsPreference);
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
        if (!m_session || !m_started || m_closed) return;
        int hostHz{};
        if (const auto display = std::ranges::find(m_hostStatus.Displays, m_hostStatus.ActiveDisplayIndex, &Core::HostDisplayStatus::Index);
            display != m_hostStatus.Displays.end())
            hostHz = display->RefreshRate;
        if (m_fpsPreference == OsmiumSettings::LocalDisplayFps && std::chrono::steady_clock::now() >= m_localRefreshUntil)
        {
            m_localRefreshRate = Core::WindowRefreshRate(AppWindow());
            m_localRefreshUntil = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        }
        const int fps = OsmiumSettings::ResolveStreamFps(m_fpsPreference, m_localRefreshRate, hostHz);
        if (m_profile.fps == fps) return;
        m_profile.fps = fps;
        ApplyVideoOptions();
    }

    void RemoteSessionWindow::Fps_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        m_fpsPreference = TagValue(sender);
        m_hasFpsOverride = true;
        m_localRefreshUntil = {};
        UpdateEffectiveFps();
        SaveProfile();
    }

    void RemoteSessionWindow::ApplyVolume()
    {
        if (!m_session || !m_started) return;
        const float volume = m_bossKeyHidden ? 0.0f : static_cast<float>(m_viewModel.Volume() / 100.0);
        m_session->Invoke<decltype(&Osmium_ClientSetOutputVolume)>("Osmium_ClientSetOutputVolume", volume);
        m_session->Invoke<decltype(&Osmium_ClientSetMute)>("Osmium_ClientSetMute", m_bossKeyHidden || m_viewModel.Muted() ? 1 : 0);
    }

    void RemoteSessionWindow::SetBossKeyHidden(bool hidden)
    {
        if (m_bossKeyHidden == hidden) return;
        m_bossKeyHidden = hidden;
        if (hidden)
        {
            ReleaseInput();
            ReleaseMouseCapture();
        }
        ApplyVolume();
    }

    void RemoteSessionWindow::Volume_Changed(IInspectable const&, Controls::Primitives::RangeBaseValueChangedEventArgs const& args)
    {
        if (!m_started) return;
        m_viewModel.Volume(args.NewValue());
        if (m_viewModel.Volume() > 0) m_previousVolume = static_cast<int>(m_viewModel.Volume());
        m_viewModel.Muted(m_viewModel.Volume() == 0);
        ApplyVolume();
    }

    void RemoteSessionWindow::Mute_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto muted = sender.as<ToggleMenuFlyoutItem>().IsChecked();
        if (muted && m_viewModel.Volume() > 0) m_previousVolume = static_cast<int>(m_viewModel.Volume());
        m_viewModel.Volume(muted ? 0 : m_previousVolume);
        m_viewModel.Muted(muted);
        ApplyVolume();
    }

    void RemoteSessionWindow::ApplyVirtualAudio()
    {
        if (!m_session || !m_started || m_closed) return;
        m_session->Invoke<decltype(&Osmium_ClientSetVirtualAudio)>("Osmium_ClientSetVirtualAudio",
                                                                   m_profile.enableVirtualSpeaker ? 1 : 0, m_profile.enableVirtualMic ? 1 : 0,
                                                                   m_profile.localMicDeviceId.empty() ? nullptr : m_profile.localMicDeviceId.c_str());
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
                                                 return deviceId(device) == m_profile.localMicDeviceId;
                                             });
        if (selected == devices.end())
            selected = std::ranges::find_if(devices, [](auto const& device)
                                            {
                                                return device.isDefault != 0;
                                            });
        if (selected == devices.end()) selected = devices.begin();
        const auto selectedId = deviceId(*selected);
        const bool changed = m_profile.localMicDeviceId != selectedId;
        m_profile.localMicDeviceId = selectedId;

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
                           if (auto self = weak.get(); self && self->m_session && !self->m_closed)
                           {
                               self->m_profile.localMicDeviceId = to_string(unbox_value<hstring>(sender.as<RadioMenuFlyoutItem>().Tag()));
                               self->SaveProfile(true);
                               if (self->m_profile.enableVirtualMic) self->ApplyVirtualAudio();
                           }
                       });
            menu.Items().Append(item);
        }

        if (changed && m_menuOpen && m_profile.enableVirtualMic) ApplyVirtualAudio();
    }

    void RemoteSessionWindow::VirtualAudio_Click(IInspectable const&, RoutedEventArgs const&)
    {
        m_profile.enableVirtualSpeaker = VirtualSpeakerItem().IsChecked();
        m_profile.enableVirtualMic = VirtualMicItem().IsChecked();
        ApplyVirtualAudio();
    }

    void RemoteSessionWindow::KeyboardMapping_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseInput();
        m_keyboardMapping = TagValue(sender);
    }

    void RemoteSessionWindow::VirtualKeyboard_Click(IInspectable const&, RoutedEventArgs const&)
    {
        m_preferVirtualKeyboard = VirtualKeyboardItem().IsChecked();
        if (m_session && m_physicalKeyboard && !m_session->ViewOnly())
            m_session->Invoke<decltype(&Osmium_ClientPreferVirtualKeyboard)>("Osmium_ClientPreferVirtualKeyboard", m_preferVirtualKeyboard ? 1 : 0);
    }

    void RemoteSessionWindow::SystemAction_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (!m_session || m_session->ViewOnly() || !m_hostStatus.InputAllowed) return;
        const auto action = TagValue(sender);
        if ((action == 4 || action == 5) && !m_hostStatus.AllowDriverManagement) return;
        m_session->Invoke<decltype(&Osmium_ClientSendSystemAction)>("Osmium_ClientSendSystemAction", action);
    }

    void RemoteSessionWindow::CopyStats_Click(IInspectable const&, RoutedEventArgs const&)
    {
        Core::ClipboardService::WriteText(m_viewModel.StatsText());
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
        if (m_fullscreen || m_closed) return;
        const auto window = AppWindow();
        const auto presenter = window.Presenter().try_as<OverlappedPresenter>();
        if (!presenter) return;
        if (presenter.State() == OverlappedPresenterState::Maximized)
        {
            if (m_lastWindowPlacement) m_lastWindowPlacement->IsMaximized = true;
            return;
        }
        if (presenter.State() != OverlappedPresenterState::Restored) return;
        const auto size = window.Size();
        const auto scale = Core::WindowDpiScale(window);
        const auto width = static_cast<int>(std::nearbyint(size.Width / scale));
        const auto height = static_cast<int>(std::nearbyint(size.Height / scale));
        if (width >= 360 && height >= 320)
            m_lastWindowPlacement = Core::RemoteSessionWindowSize{ width, height, false };
    }

    void RemoteSessionWindow::Fullscreen_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_immersiveFullscreen)
        {
            ImmersiveFullscreen_Click(nullptr, nullptr);
            return;
        }
        using namespace Microsoft::UI::Windowing;
        const auto window = AppWindow();
        if (!m_fullscreen)
        {
            CaptureWindowPlacement();
            m_fullscreen = true;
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
            if (m_lastWindowPlacement && !m_lastWindowPlacement->IsMaximized)
                RestoreWindowPlacement(*m_lastWindowPlacement, false);
            else if (auto presenter = window.Presenter().try_as<OverlappedPresenter>())
                presenter.Maximize();
            m_fullscreen = false;
            m_fullscreenBarHideAt.reset();
            m_pointerInFullscreenBar = false;
            FullscreenRevealButton().Visibility(Visibility::Collapsed);
            FullscreenCollapseButton().Visibility(Visibility::Collapsed);
            FullscreenCornerMenu().Visibility(Visibility::Collapsed);
            Grid::SetRow(SessionToolbar(), 0);
            SessionToolbar().VerticalAlignment(VerticalAlignment::Stretch);
            SessionToolbar().Visibility(Visibility::Visible);
            CaptureWindowPlacement();
        }
        FullscreenMenuItem().Text(Core::LocalizationService::GetString(m_fullscreen ? L"Session_FullscreenExit" : L"Session_FullscreenEnter"));
    }

    void RemoteSessionWindow::CollapseFullscreenBar()
    {
        if (!m_fullscreen || m_closed) return;
        m_fullscreenBarHideAt.reset();
        m_pointerInFullscreenBar = false;
        SessionToolbar().Visibility(Visibility::Collapsed);
        FullscreenRevealButton().Visibility(Visibility::Visible);
        InputSurface().Focus(FocusState::Programmatic);
    }

    void RemoteSessionWindow::UpdateFullscreenBarCorner()
    {
        FullscreenRevealButton().HorizontalAlignment(m_fullscreenBarOnLeft ? HorizontalAlignment::Left : HorizontalAlignment::Right);
        FullscreenLeftItem().IsChecked(m_fullscreenBarOnLeft);
        FullscreenRightItem().IsChecked(!m_fullscreenBarOnLeft);
    }

    void RemoteSessionWindow::ScheduleFullscreenBarHide()
    {
        if (m_fullscreen && !m_pointerInFullscreenBar && !m_menuOpen && !m_virtualDisplayDialogOpen && SessionToolbar().Visibility() == Visibility::Visible)
            m_fullscreenBarHideAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
    }

    void RemoteSessionWindow::FullscreenReveal_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_fullscreen || m_closed) return;
        m_fullscreenBarHideAt.reset();
        m_pointerInFullscreenBar = true;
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
        m_fullscreenBarOnLeft = unbox_value<hstring>(sender.as<RadioMenuFlyoutItem>().Tag()) == L"Left";
        try
        {
            Core::SettingsService service(Core::ExecutableDirectory());
            auto settings = service.ReadSettings();
            settings.FullscreenBarOnLeft = m_fullscreenBarOnLeft;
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
        if (!m_fullscreen) return;
        m_pointerInFullscreenBar = true;
        m_fullscreenBarHideAt.reset();
        ReleaseInput();
    }

    void RemoteSessionWindow::FullscreenBar_PointerExited(IInspectable const&, PointerRoutedEventArgs const&)
    {
        if (!m_fullscreen) return;
        m_pointerInFullscreenBar = false;
        ScheduleFullscreenBarHide();
    }

    void RemoteSessionWindow::Disconnect_Click(IInspectable const&, RoutedEventArgs const&)
    {
        Close();
    }

    fire_and_forget RemoteSessionWindow::SendText_Click(IInspectable const&, RoutedEventArgs const&)
    {
        auto strong = get_strong();
        if (!m_session || m_session->ViewOnly()) co_return;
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
            if (co_await dialog.ShowAsync() != ContentDialogResult::Primary || !m_session || m_closed) co_return;
            const auto text = to_string(input.Text());
            if (!text.empty()) m_session->Invoke<decltype(&Osmium_ClientSendUnicodeText)>("Osmium_ClientSendUnicodeText",
                                                                                          reinterpret_cast<uint8_t const*>(text.data()), static_cast<int>(text.size()));
        }
        catch (...)
        {
        }
    }

    void RemoteSessionWindow::ForwardPointer(PointerRoutedEventArgs const& args)
    {
        if (!CanInput() || m_mouseCapture.Active()) return;
        const auto point = args.GetCurrentPoint(InputSurface());
        const auto viewport = VideoViewport();
        const double left = viewport.X, top = viewport.Y, width = viewport.Width, height = viewport.Height;
        float x{}, y{};
        if (m_desktopPairRequested)
        {
            if (!TryMapDesktopPairPoint(point.Position().X, point.Position().Y, x, y))
            {
                auto [button, down] = ButtonEdge(point.Properties().PointerUpdateKind());
                if (button && !down)
                {
                    if (m_profile.swapMouseButtons && (button == 1 || button == 3)) button = button == 1 ? 3 : 1;
                    m_session->Invoke<decltype(&Osmium_ClientSendMouseButton)>("Osmium_ClientSendMouseButton", button, 0);
                }
                args.Handled(true);
                return;
            }
        }
        else
        {
            auto u = (point.Position().X - left) / std::max(1.0, width);
            auto v = (point.Position().Y - top) / std::max(1.0, height);
            x = static_cast<float>(m_displayMode == 5 ? u - std::floor(u) : std::clamp(u, 0.0, 1.0));
            y = static_cast<float>(m_displayMode == 5 ? v - std::floor(v) : std::clamp(v, 0.0, 1.0));
            switch (m_quarterTurns)
            {
                case 1:
                {
                    const auto old = x; x = y; y = 1 - old; break;
                }
                case 2: x = 1 - x; y = 1 - y; break;
                case 3:
                {
                    const auto old = x; x = 1 - y; y = old; break;
                }
            }
        }
        m_session->Invoke<decltype(&Osmium_ClientSendMouseMove)>("Osmium_ClientSendMouseMove", 1, x, y);
        auto [button, down] = ButtonEdge(point.Properties().PointerUpdateKind());
        if (button)
        {
            if (m_profile.swapMouseButtons && (button == 1 || button == 3)) button = button == 1 ? 3 : 1;
            m_session->Invoke<decltype(&Osmium_ClientSendMouseButton)>("Osmium_ClientSendMouseButton", button, down ? 1 : 0);
        }
        args.Handled(true);
    }

    void RemoteSessionWindow::Input_PointerPressed(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (!CanInput()) return;
        InputSurface().Focus(FocusState::Programmatic);
        if (m_mouseCapture.Active())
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
        if (m_mouseCapture.Active())
        {
            args.Handled(true); return;
        }
        if (m_panning)
        {
            m_panning = false; args.Handled(true);
        }
        else ForwardPointer(args);
        InputSurface().ReleasePointerCapture(args.Pointer());
    }

    void RemoteSessionWindow::Input_PointerMoved(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (m_mouseCapture.Active())
        {
            args.Handled(true); return;
        }
        if (ContinuePan(args.GetCurrentPoint(InputSurface()).Position())) args.Handled(true);
        else ForwardPointer(args);
    }

    void RemoteSessionWindow::Input_PointerWheelChanged(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        if (!CanInput()) return;
        if (m_mouseCapture.Active())
        {
            args.Handled(true); return;
        }
        auto properties = args.GetCurrentPoint(InputSurface()).Properties();
        const auto delta = properties.MouseWheelDelta();
        auto x = properties.IsHorizontalMouseWheel() ? delta : 0;
        auto y = properties.IsHorizontalMouseWheel() ? 0 : delta;
        if (m_profile.reverseScrollDirection) y = -y;
        m_session->Invoke<decltype(&Osmium_ClientSendMouseWheel)>("Osmium_ClientSendMouseWheel",
                                                                  static_cast<int16_t>(std::clamp(x, -32768, 32767)), static_cast<int16_t>(std::clamp(y, -32768, 32767)));
        args.Handled(true);
    }

    void RemoteSessionWindow::Input_PointerCaptureLost(IInspectable const&, PointerRoutedEventArgs const&)
    {
        if (!m_mouseCapture.Active()) ReleaseInput();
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
        auto found = m_pressedKeys.find(id);
        if (!down && found == m_pressedKeys.end()) return;
        if (down && found != m_pressedKeys.end() && ((vk >= 0xA0 && vk <= 0xA5) || vk == 0x14 || vk == 0x90 || vk == 0x91))
        {
            args.Handled(true); return;
        }
        const int edge = down ? (found == m_pressedKeys.end() ? 1 : 3) : 2;
        if (down) m_pressedKeys.try_emplace(id, scan, vk);
        else
        {
            scan = found->second.first; vk = found->second.second; m_pressedKeys.erase(found);
        }
        if (m_physicalKeyboard)
            m_session->Invoke<decltype(&Osmium_ClientSendKeyboardKey)>("Osmium_ClientSendKeyboardKey", scan, vk, edge, m_keyboardMapping);
        else
            m_session->Invoke<decltype(&Osmium_ClientSendKey)>("Osmium_ClientSendKey", vk, static_cast<uint16_t>(scan & 0xff), down ? 1 : 0, scan >> 8 == 0xE0 ? 1 : 0);
        if (down && vk == 0x13)
        {
            if (m_physicalKeyboard) m_session->Invoke<decltype(&Osmium_ClientSendKeyboardKey)>("Osmium_ClientSendKeyboardKey", scan, vk, 2, m_keyboardMapping);
            else m_session->Invoke<decltype(&Osmium_ClientSendKey)>("Osmium_ClientSendKey", vk, static_cast<uint16_t>(scan & 0xff), 0, 1);
            m_pressedKeys.erase(id);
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
        m_panning = false;
        ReleaseMouseCapture();
        m_pressedKeys.clear();
        if (!m_session || !m_started) return;
        m_session->Invoke<decltype(&Osmium_ClientReleaseHeldInput)>("Osmium_ClientReleaseHeldInput", 1);
        m_session->Invoke<decltype(&Osmium_ClientResetKeyboard)>("Osmium_ClientResetKeyboard");
    }

    void RemoteSessionWindow::SaveProfile(bool rememberLocalMic, bool rememberScale) noexcept
    {
        try
        {
            if (!m_session) return;
            Core::SettingsService service(Core::ExecutableDirectory());
            auto settings = service.ReadSettings();
            settings.DisplayMode = static_cast<Core::RemoteDisplayMode>(m_displayMode);
            settings.ClientOutputVolume = static_cast<int>(m_viewModel.Volume());
            settings.ShowPerformanceOverlay = m_viewModel.ShowStats();
            auto& saved = settings.RemoteSessionProfiles[m_session->DeviceId()];
            saved.TargetWidth = m_profile.targetWidth;
            saved.TargetHeight = m_profile.targetHeight;
            saved.ScalePercent = m_scalePercent;
            if (rememberScale) settings.ClientScalePercent = m_scalePercent;
            saved.Fps = m_hasFpsOverride ? m_fpsPreference : 0;
            saved.AutoAdjustBitrate = m_autoAdjustBitrate;
            saved.BitrateKbps = m_preferredBitrateKbps;
            saved.EnableHdr = m_profile.enableHdr;
            saved.EnableYuv444 = m_profile.enableYuv444;
            saved.EnableVsync = m_profile.enableVsync;
            saved.KeyboardMapping = static_cast<Core::RemoteKeyboardMapping>(m_keyboardMapping);
            saved.PreferVirtualKeyboard = m_preferVirtualKeyboard;
            saved.VirtualSpeaker = m_profile.enableVirtualSpeaker;
            saved.VirtualMic = m_profile.enableVirtualMic;
            saved.LocalMicDeviceId = to_hstring(m_profile.localMicDeviceId);
            if (rememberLocalMic) settings.PreferredLocalMicDeviceId = saved.LocalMicDeviceId;
            saved.DisplayIndex = m_savedDisplayIndex;
            saved.SharedClipboard = m_viewModel.SharedClipboard();
            saved.FileTransfer = m_viewModel.FileTransfer();
            saved.MouseMode = static_cast<Core::RemoteMouseMode>(m_profile.mouseMode);
            if (m_lastWindowPlacement) settings.RemoteSessionWindowSizes[m_session->DeviceId()] = *m_lastWindowPlacement;
            settings.PreferredMouseMode = static_cast<Core::RemoteMouseMode>(m_profile.mouseMode);
            service.SaveSettings(settings);
        }
        catch (...)
        {
        }
    }

    void RemoteSessionWindow::ApplyHostStatus(Core::HostSessionStatus status)
    {
        const bool wasAllowed = m_hostStatus.InputAllowed;
        const bool wasSecure = m_hostStatus.RequiresSecureDesktopInput();
        const bool keyboardChanged = !m_hostStatusReceived || status.PhysicalKeyboard != m_physicalKeyboard;
        const bool actionChanged = !status.LastAction.empty() &&
            (status.LastActionSequence != m_hostStatus.LastActionSequence || status.LastAction != m_hostStatus.LastAction);
        if (status.SmartMouse && status.SmartMouse->Sequence != m_smartMouseSequence)
        {
            m_smartMouseSequence = status.SmartMouse->Sequence;
            m_smartMouseReceived = std::chrono::steady_clock::now();
        }
        ObserveSessionVirtualDisplayStatus(status);
        m_hostStatus = std::move(status);
        m_hostStatusReceived = true;
        UpdateNativeResolution(m_hostStatus.NativeWidth, m_hostStatus.NativeHeight);
        UpdateEffectiveFps();
        if (m_pendingDisplayIndex >= 0 && m_pendingDisplayIndex == m_hostStatus.ActiveDisplayIndex)
            m_pendingDisplayIndex = -1;
        if (keyboardChanged)
        {
            ReleaseInput();
            m_physicalKeyboard = m_hostStatus.PhysicalKeyboard;
            if (m_physicalKeyboard && m_hostStatus.VirtualKeyboardAllowed)
                m_session->Invoke<decltype(&Osmium_ClientPreferVirtualKeyboard)>("Osmium_ClientPreferVirtualKeyboard", m_preferVirtualKeyboard ? 1 : 0);
        }
        if ((wasAllowed && !m_hostStatus.InputAllowed) || (!wasSecure && m_hostStatus.RequiresSecureDesktopInput())) ReleaseInput();
        m_viewModel.InputEnabled(m_hostStatus.InputAllowed && !m_session->ViewOnly());
        m_viewModel.SecureDesktopText(m_hostStatus.ScreenLocked ? L"Host locked" :
                                      m_hostStatus.SecureDesktopActive ? L"Secure desktop" : L"");
        if (actionChanged)
        {
            const auto& action = m_hostStatus.LastAction;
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
                m_profile.enableVirtualSpeaker = m_hostStatus.VirtualSpeakerActive;
                m_profile.enableVirtualMic = m_hostStatus.VirtualMicActive;
                VirtualSpeakerItem().IsChecked(m_profile.enableVirtualSpeaker);
                VirtualMicItem().IsChecked(m_profile.enableVirtualMic);
            }
            if (!notice.empty())
            {
                m_viewModel.HostNotice(hstring(notice));
                m_noticeExpires = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            }
        }
        UpdateHostControlState();
    }

    bool RemoteSessionWindow::CanUseSessionVirtualDisplay() const noexcept
    {
        return m_session && m_started && !m_closed && !m_session->StopRequested() && !m_session->ViewOnly() &&
            m_hostStatus.InputAllowed && m_hostStatus.SessionVirtualDisplay.has_value() &&
            !m_desktopPairRequested && !m_hostStatus.RequiresSecureDesktopInput() && m_pendingVirtualDisplayRequest == 0;
    }

    void RemoteSessionWindow::ShowVirtualDisplayNotice(std::wstring_view message)
    {
        m_viewModel.HostNotice(hstring(message));
        m_noticeExpires = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }

    void RemoteSessionWindow::SyncSessionVirtualDisplayMenu()
    {
        using Core::LocalizationService;
        const auto& display = m_hostStatus.SessionVirtualDisplay;
        const bool exists = display && display->Width > 0;
        SessionVirtualDisplayMenu().Visibility(display ? Visibility::Visible : Visibility::Collapsed);
        SessionVirtualDisplayMenu().Text(LocalizationService::GetString(L"Session_VirtualDisplay"));
        SessionVirtualDisplayMenu().IsEnabled(CanUseSessionVirtualDisplay() && !m_virtualDisplayDialogOpen);
        ConfigureVirtualDisplayItem().Text(LocalizationService::GetString(exists ? L"Session_ConfigureVirtualDisplay" : L"Session_CreateVirtualDisplay"));
        RemoveVirtualDisplayItem().Text(LocalizationService::GetString(L"Session_RemoveVirtualDisplay"));
        RemoveVirtualDisplayItem().Visibility(exists ? Visibility::Visible : Visibility::Collapsed);
    }

    winrt::fire_and_forget RemoteSessionWindow::ConfigureVirtualDisplay_Click(IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        using Core::LocalizationService;
        if (!CanUseSessionVirtualDisplay() || m_virtualDisplayDialogOpen) co_return;
        const auto root = Root().XamlRoot();
        if (!root) co_return;
        const auto display = *m_hostStatus.SessionVirtualDisplay;
        if (!display.Ready)
        {
            ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayDriverRequired"));
            co_return;
        }
        m_virtualDisplayDialogOpen = true;
        try
        {
            m_fullscreenBarHideAt.reset();
            ReleaseInput();
            SyncSessionVirtualDisplayMenu();
            const auto numberBox = [](std::wstring_view key, int value)
                {
                    NumberBox box;
                    box.Header(box_value(hstring(LocalizationService::GetString(key))));
                    box.Value(value);
                    box.ValidationMode(NumberBoxValidationMode::Disabled);
                    return box;
                };
            const bool exists = display.Width > 0;
            const auto width = numberBox(L"Session_VirtualDisplayWidth", exists ? display.Width : 1920);
            const auto height = numberBox(L"Session_VirtualDisplayHeight", exists ? display.Height : 1080);
            const auto refresh = numberBox(L"Session_VirtualDisplayRefresh", exists ? display.RefreshRate : 60);
            InfoBar validation;
            validation.Severity(InfoBarSeverity::Error);
            validation.IsClosable(false);
            validation.Message(LocalizationService::GetString(L"Session_VirtualDisplayInvalidMode"));
            StackPanel content;
            content.Spacing(8);
            TextBlock limits;
            limits.TextWrapping(TextWrapping::Wrap);
            limits.Text(LocalizationService::GetString(L"Session_VirtualDisplayLimits"));
            content.Children().Append(limits);
            if (exists)
            {
                TextBlock adjust;
                adjust.TextWrapping(TextWrapping::Wrap);
                adjust.Text(LocalizationService::GetString(L"Session_VirtualDisplayAdjustHint"));
                content.Children().Append(adjust);
            }
            content.Children().Append(width);
            content.Children().Append(height);
            content.Children().Append(refresh);
            content.Children().Append(validation);
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.RequestedTheme(Root().ActualTheme());
            dialog.Title(box_value(ConfigureVirtualDisplayItem().Text()));
            dialog.Content(content);
            dialog.PrimaryButtonText(LocalizationService::GetString(L"Dialog_Ok"));
            dialog.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
            dialog.DefaultButton(ContentDialogButton::Primary);
            dialog.PrimaryButtonClick([width, height, refresh, validation](ContentDialog const&, ContentDialogButtonClickEventArgs const& args)
                                      {
                                          const auto w = width.Value(), h = height.Value(), hz = refresh.Value();
                                          const bool valid = std::isfinite(w) && std::isfinite(h) && std::isfinite(hz) &&
                                              std::min(w, h) >= 320 && std::min(w, h) <= 2160 && std::max(w, h) <= 3840 &&
                                              std::fmod(w, 2.0) == 0 && std::fmod(h, 2.0) == 0 && hz >= 30 && hz <= 240 && std::trunc(hz) == hz;
                                          args.Cancel(!valid);
                                          validation.IsOpen(!valid);
                                      });
            if (co_await dialog.ShowAsync() == ContentDialogResult::Primary && CanUseSessionVirtualDisplay())
                SendSessionVirtualDisplayRequest(static_cast<int>(width.Value()), static_cast<int>(height.Value()), static_cast<int>(refresh.Value()));
        }
        catch (...)
        {
            if (!m_closed) ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayFailed"));
        }
        m_virtualDisplayDialogOpen = false;
        if (!m_closed)
        {
            SyncSessionVirtualDisplayMenu();
            if (!m_menuOpen) InputSurface().Focus(FocusState::Programmatic);
            ScheduleFullscreenBarHide();
        }
    }

    void RemoteSessionWindow::RemoveVirtualDisplay_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (CanUseSessionVirtualDisplay() && !m_virtualDisplayDialogOpen && m_hostStatus.SessionVirtualDisplay->Width > 0)
            SendSessionVirtualDisplayRequest(0, 0, 0);
    }

    void RemoteSessionWindow::SendSessionVirtualDisplayRequest(int width, int height, int refresh)
    {
        using Core::LocalizationService;
        if (!CanUseSessionVirtualDisplay()) return;
        if (width > 0 && !m_hostStatus.SessionVirtualDisplay->Ready)
        {
            ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayDriverRequired"));
            return;
        }
        if (++m_nextVirtualDisplayRequest == 0) ++m_nextVirtualDisplayRequest;
        try
        {
            m_session->Invoke<decltype(&Osmium_ClientSetSessionVirtualDisplay)>("Osmium_ClientSetSessionVirtualDisplay",
                                                                                m_nextVirtualDisplayRequest, width, height, refresh);
        }
        catch (...)
        {
            ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayFailed"));
            return;
        }
        m_pendingVirtualDisplayRequest = m_nextVirtualDisplayRequest;
        m_virtualDisplayRequestAt = std::chrono::steady_clock::now();
        SyncSessionVirtualDisplayMenu();
        ShowVirtualDisplayNotice(LocalizationService::GetString(width == 0 ? L"Session_VirtualDisplayRemoving" : L"Session_VirtualDisplayApplying"));
    }

    void RemoteSessionWindow::ObserveSessionVirtualDisplayStatus(Core::HostSessionStatus& status)
    {
        using Core::LocalizationService;
        using Result = Core::SessionVirtualDisplayResult;
        const auto& display = status.SessionVirtualDisplay;
        if (display && display->Index >= 0 && display->Width > 0)
        {
            auto entry = std::ranges::find(status.Displays, display->Index, &Core::HostDisplayStatus::Index);
            if (entry == status.Displays.end())
            {
                Core::HostDisplayStatus item;
                item.Index = display->Index;
                item.Width = display->Width;
                item.Height = display->Height;
                item.RefreshRate = display->RefreshRate;
                status.Displays.push_back(std::move(item));
                entry = std::prev(status.Displays.end());
            }
            entry->DeviceName = LocalizationService::GetString(L"Session_VirtualDisplay");
        }
        const bool streamFailed = display && display->StreamFailed &&
            (!m_hostStatus.SessionVirtualDisplay || !m_hostStatus.SessionVirtualDisplay->StreamFailed);
        if (streamFailed)
        {
            m_pendingDisplayIndex = -1;
            ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayStreamFailed"));
        }
        if (m_pendingVirtualDisplayRequest == 0) return;
        if (!display)
        {
            m_pendingVirtualDisplayRequest = 0;
            ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayRestricted"));
            return;
        }
        if (display->RequestId != m_pendingVirtualDisplayRequest) return;
        m_pendingVirtualDisplayRequest = 0;
        if (display->Result == Result::Created || display->Result == Result::Removed) m_pendingDisplayIndex = -1;
        switch (display->Result)
        {
            case Result::Created:
                if (!display->StreamFailed)
                {
                    const std::array arguments{ std::to_wstring(display->Width), std::to_wstring(display->Height), std::to_wstring(display->RefreshRate) };
                    ShowVirtualDisplayNotice(LocalizationService::Format(L"Session_VirtualDisplayReadyFmt", arguments));
                }
                break;
            case Result::Removed: ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayRemoved")); break;
            case Result::InvalidMode: ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayInvalidMode")); break;
            case Result::DriverUnavailable: ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayDriverRequired")); break;
            case Result::Restricted: ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayRestricted")); break;
            default: ShowVirtualDisplayNotice(LocalizationService::GetString(L"Session_VirtualDisplayFailed")); break;
        }
    }

    void RemoteSessionWindow::CheckSessionVirtualDisplayRequestTimeout()
    {
        if (!m_pendingVirtualDisplayRequest || std::chrono::steady_clock::now() - m_virtualDisplayRequestAt < std::chrono::seconds(20)) return;
        m_pendingVirtualDisplayRequest = 0;
        SyncSessionVirtualDisplayMenu();
        ShowVirtualDisplayNotice(Core::LocalizationService::GetString(L"Session_VirtualDisplayTimedOut"));
    }

    bool RemoteSessionWindow::CanChangeHostDisplay() const noexcept
    {
        const auto& display = m_hostStatus.SessionVirtualDisplay;
        const bool viewingVirtual = display && display->Index >= 0 && display->Index == m_hostStatus.ActiveDisplayIndex;
        return m_session && !m_session->ViewOnly() && m_hostStatus.InputAllowed && !viewingVirtual && !m_desktopPairRequested && !m_hostStatus.RequiresSecureDesktopInput() &&
            m_systemDisplay && m_systemDisplay->Token != 0 && m_systemDisplay->Index == m_hostStatus.ActiveDisplayIndex &&
            m_pendingDisplayIndex < 0 && !m_closed;
    }

    void RemoteSessionWindow::UpdateHostControlState()
    {
        m_viewModel.HostDisplayControlsEnabled(CanChangeHostDisplay());
        m_viewModel.DisplaySwitchEnabled(!m_hostStatus.Displays.empty() && !m_hostStatus.ExtendedDisplay &&
                                         !m_desktopPairRequested && m_pendingDisplayIndex < 0);
        m_viewModel.DriverManagementAllowed(m_hostStatus.AllowDriverManagement && m_hostStatus.InputAllowed);
        m_viewModel.HostPrivacyAllowed(m_hostStatus.AllowPrivacyScreen &&
                                       (!m_hostStatus.RequiresSecureDesktopInput() || m_hostStatus.PrivacyScreenActive));
        m_viewModel.HostPrivacyActive(m_hostStatus.PrivacyScreenActive);
        SyncSessionVirtualDisplayMenu();
        UpdateDesktopPair(true);
    }

    void RemoteSessionWindow::SwitchDisplay(int index)
    {
        if (!m_session || m_closed || m_hostStatus.ExtendedDisplay ||
            std::ranges::find(m_hostStatus.Displays, index, &Core::HostDisplayStatus::Index) == m_hostStatus.Displays.end()) return;
        ReleaseInput();
        ResetPan();
        m_pendingDisplayIndex = index;
        m_displaySwitchStarted = std::chrono::steady_clock::now();
        // A virtual display index is valid only for the current session.
        if (!m_hostStatus.SessionVirtualDisplay || m_hostStatus.SessionVirtualDisplay->Index != index)
            m_savedDisplayIndex = index;
        UpdateHostControlState();
        m_session->Invoke<decltype(&Osmium_ClientSwitchDisplay)>("Osmium_ClientSwitchDisplay", index);
        m_viewModel.HostNotice(L"Switching remote display " + to_hstring(index + 1));
        m_noticeExpires = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }

    void RemoteSessionWindow::SetHostDisplaySetting(int setting, int value, std::uint32_t token, int index)
    {
        if (!CanChangeHostDisplay() || token != m_systemDisplay->Token || index != m_systemDisplay->Index) return;
        m_session->Invoke<decltype(&Osmium_ClientSetHostDisplaySetting)>("Osmium_ClientSetHostDisplaySetting", token, index, setting, value);
    }

    void RemoteSessionWindow::RefreshHostMenus()
    {
        SyncSessionVirtualDisplayMenu();
        auto displayItems = DisplaySelectionMenu().Items();
        displayItems.Clear();
        for (auto const& display : m_hostStatus.Displays)
        {
            RadioMenuFlyoutItem item;
            auto name = display.DeviceName.empty() ? display.Name : display.DeviceName;
            item.Text(std::format(L"{}. {}  {} × {}  {} Hz", display.Index + 1, name, display.Width, display.Height, display.RefreshRate));
            item.GroupName(L"HostDisplay");
            item.IsChecked(display.Index == (m_pendingDisplayIndex >= 0 ? m_pendingDisplayIndex : m_hostStatus.ActiveDisplayIndex));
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
                if (!m_systemDisplay) return;
                const auto token = m_systemDisplay->Token;
                const auto index = m_systemDisplay->Index;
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
        if (m_systemDisplay)
        {
            const auto& display = *m_systemDisplay;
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
        if (!m_systemDisplay || !m_systemDisplay->HdrSupported) return;
        HostHdrItem().IsChecked(m_systemDisplay->HdrEnabled);
        SetHostDisplaySetting(3, m_systemDisplay->HdrEnabled ? 0 : 1, m_systemDisplay->Token, m_systemDisplay->Index);
    }

    void RemoteSessionWindow::PrivacyScreen_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        sender.as<ToggleMenuFlyoutItem>().IsChecked(m_hostStatus.PrivacyScreenActive);
        if (!m_session || m_session->ViewOnly() || !m_hostStatus.InputAllowed || !m_viewModel.HostPrivacyAllowed()) return;
        m_session->Invoke<decltype(&Osmium_ClientSendSystemAction)>("Osmium_ClientSendSystemAction", m_hostStatus.PrivacyScreenActive ? 7 : 6);
    }

    void RemoteSessionWindow::SessionMenu_Closed(IInspectable const&, IInspectable const&)
    {
        m_menuOpen = false;
        if (!m_closed && !m_virtualDisplayDialogOpen)
        {
            if (!m_fullscreen || !m_pointerInFullscreenBar) InputSurface().Focus(FocusState::Programmatic);
            ScheduleFullscreenBarHide();
        }
    }

    Rect RemoteSessionWindow::VideoViewport()
    {
        const double sw = std::max(1.0, InputSurface().ActualWidth()), sh = std::max(1.0, InputSurface().ActualHeight());
        const auto srcW = m_videoWidth > 0 ? m_videoWidth : m_hostStatus.StreamWidth;
        const auto srcH = m_videoHeight > 0 ? m_videoHeight : m_hostStatus.StreamHeight;
        if (srcW <= 0 || srcH <= 0 || m_displayMode == 1) return { 0, 0, static_cast<float>(sw), static_cast<float>(sh) };
        const double scale = std::max(0.1f, VideoPanel().CompositionScaleX());
        const double vw = (m_quarterTurns % 2 ? srcH : srcW) / scale, vh = (m_quarterTurns % 2 ? srcW : srcH) / scale;
        if (m_displayMode == 5) return { 0, 0, static_cast<float>(vw), static_cast<float>(vh) };
        const auto fit = std::min(sw / vw, sh / vh);
        const auto zoom = m_displayMode == 2 ? 1.0 : m_displayMode == 3 ? std::max(sw / vw, sh / vh) :
            m_displayMode == 4 ? std::max(1.0, fit) : fit;
        const auto w = vw * zoom, h = vh * zoom;
        return { static_cast<float>((sw - w - m_panX * std::max(0.0, w - sw)) * 0.5),
            static_cast<float>((sh - h - m_panY * std::max(0.0, h - sh)) * 0.5),
            static_cast<float>(w), static_cast<float>(h) };
    }

    bool RemoteSessionWindow::BeginPan(Point point)
    {
        if (m_displayMode != 2 && m_displayMode != 3 && m_displayMode != 4) return false;
        const auto viewport = VideoViewport();
        if (viewport.Width <= InputSurface().ActualWidth() + 0.5 && viewport.Height <= InputSurface().ActualHeight() + 0.5) return false;
        ReleaseInput();
        m_panLast = point;
        m_panning = true;
        return true;
    }

    bool RemoteSessionWindow::ContinuePan(Point point)
    {
        if (!m_panning || !m_session) return false;
        const auto viewport = VideoViewport();
        const auto overflowX = std::max(0.0, viewport.Width - InputSurface().ActualWidth());
        const auto overflowY = std::max(0.0, viewport.Height - InputSurface().ActualHeight());
        m_panX = overflowX > 0.5 ? static_cast<float>(std::clamp(m_panX - 2.0 * (point.X - m_panLast.X) / overflowX, -1.0, 1.0)) : 0;
        m_panY = overflowY > 0.5 ? static_cast<float>(std::clamp(m_panY - 2.0 * (point.Y - m_panLast.Y) / overflowY, -1.0, 1.0)) : 0;
        m_panLast = point;
        m_session->Invoke<decltype(&Osmium_ClientSetViewPan)>("Osmium_ClientSetViewPan", m_panX, m_panY);
        return true;
    }

    void RemoteSessionWindow::ResetPan()
    {
        m_panX = m_panY = 0;
        m_panning = false;
        if (m_session) m_session->Invoke<decltype(&Osmium_ClientSetViewPan)>("Osmium_ClientSetViewPan", 0.0f, 0.0f);
    }


    void RemoteSessionWindow::AuxFeatures_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_session || m_isLan || m_closed) return;
        const auto clipboard = SharedClipboardItem().IsChecked();
        const auto files = FileTransferItem().IsChecked();
        m_session->SetAuxFeatures(clipboard, files);
        m_viewModel.SharedClipboard(clipboard);
        m_viewModel.FileTransfer(files);
        if (!files) m_viewModel.TransferStatus(L"");
        SaveProfile();
        m_viewModel.HostNotice(clipboard || files ? L"Session transfer options updated" : L"Clipboard and file transfer disabled");
        m_noticeExpires = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }

    void RemoteSessionWindow::UpdateAuxFeatures(Core::EmbeddedClientSession::Snapshot const& snapshot)
    {
        const auto features = m_session->ReadAuxFeatures();
        if (!features) return;
        m_viewModel.SharedClipboard(features->Local.SharedClipboardEnabled);
        m_viewModel.FileTransfer(features->Local.FileTransferEnabled);
        if (snapshot.transferRevision != m_transferRevision)
        {
            m_transferRevision = snapshot.transferRevision;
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
                    m_viewModel.TransferStatus(hstring(std::format(L"{}: {} — {} ({:.0f}%)", progress.IsOutgoing ? L"Sending" : L"Receiving",
                                                                   progress.SummaryName, state, progress.State == State::Completed ? 100.0 : percent)));
                    m_transferExpires = std::chrono::steady_clock::now() +
                        ((progress.State == State::Started || progress.State == State::Progress) ? std::chrono::seconds(30) : std::chrono::seconds(5));
                }
                else if (progress.State == Core::AuxTransferState::Rejected)
                {
                    m_viewModel.HostNotice(L"Clipboard transfer was rejected by the peer");
                    m_noticeExpires = std::chrono::steady_clock::now() + std::chrono::seconds(4);
                }
            }
        }
        if (features->Local.FileTransferEnabled && features->ConfigAcknowledged && !features->HostAllowsFileTransfer)
        {
            m_viewModel.TransferStatus(L"The host has disabled file transfer");
            m_transferExpires = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        }
        else if (!m_viewModel.TransferStatus().empty() && std::chrono::steady_clock::now() >= m_transferExpires)
            m_viewModel.TransferStatus(L"");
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
        if (!down) return m_shortcutKeys.erase(key) != 0;
        if (m_shortcutKeys.contains(key)) return true;
        if (!m_focused || m_menuOpen || m_virtualDisplayDialogOpen || !HasInputFocus() ||
            !Core::SessionMouseCapture::KeyDown(0x11) || !Core::SessionMouseCapture::KeyDown(0x12) ||
            !Core::SessionMouseCapture::KeyDown(0x10)) return false;
        if (key != 'M' && key != 'Q' && key != 'F' && key != 'O') return false;
        m_shortcutKeys.insert(key);
        ReleaseInput();
        switch (key)
        {
            case 'M': ToggleCapture_Click(nullptr, nullptr); break;
            case 'Q': DispatcherQueue().TryEnqueue([weak = get_weak()]
                                                   {
                                                       if (auto self = weak.get()) self->Close();
                                                   }); break;
            case 'F': Fullscreen_Click(nullptr, nullptr); break;
            case 'O': m_viewModel.ShowStats(!m_viewModel.ShowStats()); break;
        }
        return true;
    }

    void RemoteSessionWindow::ApplyMouseMode()
    {
        if (!m_session || !m_started) return;
        m_session->Invoke<decltype(&Osmium_ClientSetMouseMode)>("Osmium_ClientSetMouseMode", m_profile.mouseMode, m_profile.mouseMode != 1 ? 1 : 0);
        m_appliedCursorShape = -2;
        ApplyRemoteCursor();
    }

    void RemoteSessionWindow::MouseMode_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        ReleaseMouseCapture();
        m_profile.mouseMode = std::clamp(TagValue(sender), 0, 2);
        m_capturePaused = false;
        m_smartMouseReceived = {};
        ApplyMouseMode();
    }

    void RemoteSessionWindow::ToggleCapture_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_profile.mouseMode == 0) return;
        if (m_mouseCapture.Active() || !m_capturePaused) ReleaseMouseCapture(true);
        else
        {
            m_capturePaused = false; UpdateMouseCapture();
        }
    }

    void RemoteSessionWindow::Input_PointerEntered(IInspectable const&, PointerRoutedEventArgs const& args)
    {
        ForwardPointer(args);
        UpdateMouseCapture();
    }

    void RemoteSessionWindow::UpdateMouseCapture()
    {
        const bool smartFresh = m_hostStatus.SmartMouse && m_hostStatus.MouseMode == 2 &&
            m_hostStatus.SmartMouse->DisplayIndex == m_hostStatus.ActiveDisplayIndex &&
            std::chrono::steady_clock::now() - m_smartMouseReceived <= std::chrono::milliseconds(3500);
        const bool wantsRelative = m_profile.mouseMode == 1 || (m_profile.mouseMode == 2 && smartFresh && m_hostStatus.SmartMouse->Mode == 2);
        const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(AppWindow().Id());
        if (!CanInput() || !m_firstFrame || !HasInputFocus() || m_pendingDisplayIndex >= 0 ||
            m_hostStatus.RequiresSecureDesktopInput() || m_capturePaused || m_panning || m_desktopPairRequested ||
            !Core::SessionMouseCapture::IsForeground(hwnd) || !wantsRelative)
        {
            const bool restore = m_mouseCapture.Active() && m_profile.mouseMode == 2 && smartFresh && !wantsRelative;
            ReleaseMouseCapture();
            if (restore) RestoreSmartCursor();
            return;
        }
        if (m_mouseCapture.Active()) return;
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
        if (m_mouseCapture.Capture(hwnd, centerX, centerY, m_session, m_quarterTurns, m_profile.swapMouseButtons, m_profile.reverseScrollDirection))
        {
            m_captureVisualActive = true;
            m_appliedCursorShape = -2;
            ApplyRemoteCursor();
        }
    }

    void RemoteSessionWindow::ReleaseMouseCapture(bool pause)
    {
        if (pause) m_capturePaused = true;
        m_mouseCapture.Release();
        if (m_captureVisualActive)
        {
            m_captureVisualActive = false;
            m_appliedCursorShape = -2;
        }
        ApplyRemoteCursor();
    }

    void RemoteSessionWindow::RestoreSmartCursor()
    {
        if (!m_hostStatus.SmartMouse || !m_hostStatus.SmartMouse->X || !m_hostStatus.SmartMouse->Y) return;
        auto root = InputSurface().XamlRoot();
        if (!root) return;
        auto x = *m_hostStatus.SmartMouse->X, y = *m_hostStatus.SmartMouse->Y;
        switch (m_quarterTurns)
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
        if (m_closed) return;
        using namespace Microsoft::UI::Input;
        const bool captured = m_mouseCapture.Active();
        const bool hide = captured || (!m_capturePaused && m_focused && !m_menuOpen && m_firstFrame && !m_linkInterrupted && m_profile.mouseMode == 2 && m_hostStatus.SmartMouse &&
                                       m_hostStatus.SmartMouse->DisplayIndex == m_hostStatus.ActiveDisplayIndex &&
                                       m_hostStatus.SmartMouse->Visibility == 2 && std::chrono::steady_clock::now() - m_smartMouseReceived < std::chrono::milliseconds(3500));
        const int shape = hide ? -3 : m_cursorShape;
        m_viewModel.MouseStatus(captured ? L"Mouse captured · Ctrl+Alt+Shift+M" : m_capturePaused ? L"Mouse capture paused" :
                                m_profile.mouseMode == 0 ? L"Controller mouse" : m_profile.mouseMode == 1 ? L"Virtual mouse" : L"Smart mouse");
        if (m_appliedCursorShape == shape) return;
        m_appliedCursorShape = shape;
        try
        {
            if (hide)
            {
                if (!m_blankCursor) m_blankCursor = InputDesktopResourceCursor::CreateFromModule(L"OsmiumEngine.dll", 101);
                InputSurface().CustomCursor(m_blankCursor);
                return;
            }
            if (m_profile.mouseMode == 0 && m_remoteCursorImageHandle &&
                shape == m_remoteCursorImageShape && m_remoteCursorImage)
            {
                InputSurface().CustomCursor(m_remoteCursorImage);
                return;
            }
            if (shape <= 0 || shape == 32512)
            {
                InputSurface().CustomCursor(nullptr);
                return;
            }
            auto it = m_cursorCache.find(shape);
            if (it == m_cursorCache.end())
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
                it = m_cursorCache.emplace(shape, InputSystemCursor::Create(systemShape)).first;
            }
            InputSurface().CustomCursor(it->second);
        }
        catch (...)
        {
            InputSurface().CustomCursor(nullptr);
        }
    }

}
