#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h"

import winrt.Windows.Graphics;
import winrt.Microsoft.UI.Windowing;
import winrtplus.Microsoft.UI.Interop;
import winrt.Microsoft.UI.Xaml;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Windowing;
    using namespace winrt::Windows::Graphics;
    using ::Osmium::Core::LocalizationService;

    namespace
    {
        struct MonitorBounds
        {
            RectInt32 Bounds{};
            bool Primary{};
        };

        BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM parameter)
        {
            auto& monitors = *reinterpret_cast<std::vector<MonitorBounds>*>(parameter);
            MONITORINFO info{ sizeof(info) };
            if (!GetMonitorInfoW(monitor, &info)) return TRUE;
            monitors.push_back({{
                info.rcMonitor.left,
                info.rcMonitor.top,
                info.rcMonitor.right - info.rcMonitor.left,
                info.rcMonitor.bottom - info.rcMonitor.top
            }, (info.dwFlags & MONITORINFOF_PRIMARY) != 0});
            return TRUE;
        }

        std::optional<RectInt32> UnionBounds(RectInt32 first, RectInt32 second)
        {
            if (first.Width <= 0 || first.Height <= 0 || second.Width <= 0 || second.Height <= 0) return std::nullopt;
            const std::int64_t firstRight = static_cast<std::int64_t>(first.X) + first.Width;
            const std::int64_t secondRight = static_cast<std::int64_t>(second.X) + second.Width;
            const std::int64_t firstBottom = static_cast<std::int64_t>(first.Y) + first.Height;
            const std::int64_t secondBottom = static_cast<std::int64_t>(second.Y) + second.Height;
            const bool overlaps = std::max(first.X, second.X) < std::min(firstRight, secondRight) &&
                std::max(first.Y, second.Y) < std::min(firstBottom, secondBottom);
            if (overlaps) return std::nullopt;
            const std::int64_t left = std::min(first.X, second.X);
            const std::int64_t top = std::min(first.Y, second.Y);
            const std::int64_t right = std::max(firstRight, secondRight);
            const std::int64_t bottom = std::max(firstBottom, secondBottom);
            if (right - left > 16384 || bottom - top > 16384) return std::nullopt;
            return RectInt32{static_cast<std::int32_t>(left), static_cast<std::int32_t>(top),
                static_cast<std::int32_t>(right - left), static_cast<std::int32_t>(bottom - top)};
        }

        OsmiumDesktopPairView MapDesktopView(RectInt32 local, RectInt32 localBounds,
            RectInt32 remote, RectInt32 remoteBounds)
        {
            const double scale = std::min(static_cast<double>(local.Width) / remote.Width,
                static_cast<double>(local.Height) / remote.Height);
            const double fittedWidth = remote.Width * scale;
            const double fittedHeight = remote.Height * scale;
            return {
                static_cast<float>(remote.X - remoteBounds.X) / remoteBounds.Width,
                static_cast<float>(remote.Y - remoteBounds.Y) / remoteBounds.Height,
                static_cast<float>(remote.Width) / remoteBounds.Width,
                static_cast<float>(remote.Height) / remoteBounds.Height,
                static_cast<float>((local.X - localBounds.X + (local.Width - fittedWidth) / 2) / localBounds.Width),
                static_cast<float>((local.Y - localBounds.Y + (local.Height - fittedHeight) / 2) / localBounds.Height),
                static_cast<float>(fittedWidth / localBounds.Width),
                static_cast<float>(fittedHeight / localBounds.Height)
            };
        }

        bool MapDesktopView(OsmiumDesktopPairView const& view, double x, double y, float& outputX, float& outputY)
        {
            const double right = view.destinationX + view.destinationWidth;
            const double bottom = view.destinationY + view.destinationHeight;
            if (x < view.destinationX || x > right || y < view.destinationY || y > bottom ||
                view.destinationWidth <= 0 || view.destinationHeight <= 0) return false;
            outputX = view.sourceX + static_cast<float>((x - view.destinationX) / view.destinationWidth) * view.sourceWidth;
            outputY = view.sourceY + static_cast<float>((y - view.destinationY) / view.destinationHeight) * view.sourceHeight;
            return true;
        }
    }

    void RemoteSessionWindow::ImmersiveFullscreen_Click(IInspectable const&, RoutedEventArgs const&)
    {
        using namespace Microsoft::UI::Windowing;
        if (!m_session || !m_firstFrame || m_closed) return;
        if (m_immersiveFullscreen)
        {
            StopDesktopPair(m_wasFullscreenBeforeImmersive);
            m_immersiveFullscreen = false;
            if (!m_wasFullscreenBeforeImmersive && m_fullscreen) Fullscreen_Click(nullptr, nullptr);
            if (!m_wasFullscreenBeforeImmersive && m_preImmersiveWindowBounds)
            {
                const auto& bounds = *m_preImmersiveWindowBounds;
                if (auto presenter = AppWindow().Presenter().try_as<OverlappedPresenter>();
                    presenter && presenter.State() == OverlappedPresenterState::Restored)
                    AppWindow().MoveAndResize(RectInt32{bounds[0], bounds[1], bounds[2], bounds[3]});
            }
            m_preImmersiveWindowBounds.reset();
            return;
        }

        SessionMenuButton().Flyout().Hide();
        m_wasFullscreenBeforeImmersive = m_fullscreen;
        if (!m_fullscreen)
        {
            const auto position = AppWindow().Position();
            const auto size = AppWindow().Size();
            m_preImmersiveWindowBounds = std::array{position.X, position.Y, size.Width, size.Height};
            Fullscreen_Click(nullptr, nullptr);
        }
        m_immersiveFullscreen = true;
        CollapseFullscreenBar();
        const auto layout = GetDesktopPairLayout();
        if (!layout) return;
        ReleaseInput();
        RequestDesktopPair(true);
    }

    std::optional<RemoteSessionWindow::DesktopPairLayout> RemoteSessionWindow::GetDesktopPairLayout() const
    {
        if (!m_hostStatus.DesktopPair || !m_hostStatus.DesktopPair->Available ||
            m_hostStatus.Displays.size() != 2) return std::nullopt;
        std::vector<MonitorBounds> local;
        if (!EnumDisplayMonitors(nullptr, nullptr, &CollectMonitor, reinterpret_cast<LPARAM>(&local)) ||
            local.size() != 2) return std::nullopt;
        std::ranges::stable_sort(local, [](MonitorBounds const& left, MonitorBounds const& right)
        {
            return left.Primary && !right.Primary;
        });
        std::vector<::Osmium::Core::HostDisplayStatus const*> remote;
        remote.reserve(m_hostStatus.Displays.size());
        for (auto const& display : m_hostStatus.Displays) remote.push_back(&display);
        std::ranges::stable_sort(remote, [](auto left, auto right)
        {
            if (left->IsPrimary != right->IsPrimary) return left->IsPrimary;
            return left->Index < right->Index;
        });
        for (auto display : remote)
        {
            if (!display->Left || !display->Top || display->Width <= 0 || display->Width > 8192 ||
                display->Height <= 0 || display->Height > 8192 || std::abs(static_cast<std::int64_t>(*display->Left)) > 65536 ||
                std::abs(static_cast<std::int64_t>(*display->Top)) > 65536) return std::nullopt;
        }
        const auto localBounds = UnionBounds(local[0].Bounds, local[1].Bounds);
        const RectInt32 remoteFirst{*remote[0]->Left, *remote[0]->Top, remote[0]->Width, remote[0]->Height};
        const RectInt32 remoteSecond{*remote[1]->Left, *remote[1]->Top, remote[1]->Width, remote[1]->Height};
        const auto remoteBounds = UnionBounds(remoteFirst, remoteSecond);
        if (!localBounds || !remoteBounds) return std::nullopt;
        return DesktopPairLayout{localBounds->X, localBounds->Y, localBounds->Width, localBounds->Height,
            MapDesktopView(local[0].Bounds, *localBounds, remoteFirst, *remoteBounds),
            MapDesktopView(local[1].Bounds, *localBounds, remoteSecond, *remoteBounds)};
    }

    void RemoteSessionWindow::RequestDesktopPair(bool enabled)
    {
        if (!m_session || m_closed) return;
        if (++m_desktopPairRequestId == 0) ++m_desktopPairRequestId;
        m_desktopPairRequested = enabled;
        m_desktopPairRestoring = !enabled;
        m_desktopPairRequestAt = std::chrono::steady_clock::now();
        m_desktopPairSentAt = m_desktopPairRequestAt;
        try
        {
            m_session->Invoke<decltype(&Osmium_ClientRequestDesktopPair)>("Osmium_ClientRequestDesktopPair",
                m_desktopPairRequestId, enabled ? 1 : 0);
        }
        catch (...)
        {
            m_desktopPairRequested = false;
            m_desktopPairRestoring = false;
        }
    }

    bool RemoteSessionWindow::DesktopPairDisplayed()
    {
        return m_session && m_session->DesktopPairDisplayed();
    }

    void RemoteSessionWindow::UpdateDesktopPair(bool displaysChanged)
    {
        if (!m_desktopPairRequestId || !m_session || m_closed || !m_immersiveFullscreen) return;
        const auto now = std::chrono::steady_clock::now();
        const auto acknowledged = m_hostStatus.DesktopPair &&
            m_hostStatus.DesktopPair->RequestId == m_desktopPairRequestId;
        if (!m_desktopPairRequested)
        {
            if (!m_desktopPairRestoring) return;
            const bool renderedSingle = !DesktopPairDisplayed();
            if (renderedSingle && (acknowledged && !m_hostStatus.DesktopPair->Active ||
                (!m_hostStatus.DesktopPair || m_hostStatus.DesktopPair->RequestId != m_desktopPairRequestId) &&
                    now - m_desktopPairRequestAt >= std::chrono::seconds(6)))
                m_desktopPairRestoring = false;
            else if (!acknowledged && now - m_desktopPairSentAt >= std::chrono::milliseconds(500))
            {
                m_desktopPairSentAt = now;
                m_session->Invoke<decltype(&Osmium_ClientRequestDesktopPair)>("Osmium_ClientRequestDesktopPair",
                    m_desktopPairRequestId, 0);
            }
            return;
        }

        if (!acknowledged || !m_hostStatus.DesktopPair->Active)
        {
            if (m_desktopPairLayout || now - m_desktopPairRequestAt >= std::chrono::seconds(6) ||
                (m_hostStatus.DesktopPair && !m_hostStatus.DesktopPair->Available))
            {
                StopDesktopPair(true);
                return;
            }
            if (now - m_desktopPairSentAt >= std::chrono::milliseconds(500))
            {
                m_desktopPairSentAt = now;
                m_session->Invoke<decltype(&Osmium_ClientRequestDesktopPair)>("Osmium_ClientRequestDesktopPair",
                    m_desktopPairRequestId, 1);
            }
            return;
        }
        if (!DesktopPairDisplayed())
        {
            if (now - m_desktopPairRequestAt >= std::chrono::seconds(6)) StopDesktopPair(true);
            return;
        }
        if (m_desktopPairLayout && !displaysChanged) return;
        const auto layout = GetDesktopPairLayout();
        if (!layout)
        {
            StopDesktopPair(true);
            return;
        }
        if (m_desktopPairLayout == layout) return;
        if (!m_desktopPairPresenter)
        {
            auto presenter = OverlappedPresenter::Create();
            presenter.SetBorderAndTitleBar(false, false);
            presenter.IsResizable(false);
            presenter.IsMaximizable(false);
            presenter.IsMinimizable(false);
            presenter.IsAlwaysOnTop(GetForegroundWindow() == winrt::Microsoft::UI::GetWindowFromWindowId(AppWindow().Id()));
            AppWindow().SetPresenter(presenter);
            ExtendsContentIntoTitleBar(false);
            m_desktopPairPresenter = presenter;
        }
        AppWindow().MoveAndResize(RectInt32{layout->X, layout->Y, layout->Width, layout->Height});
        m_session->Invoke<decltype(&Osmium_ClientSetDesktopPairViews)>("Osmium_ClientSetDesktopPairViews",
            1, &layout->First, &layout->Second);
        m_desktopPairLayout = layout;
        Resize();
    }

    void RemoteSessionWindow::StopDesktopPair(bool keepFullscreen)
    {
        if (m_desktopPairRequested)
        {
            try { RequestDesktopPair(false); } catch (...) { m_desktopPairRequested = false; }
        }
        m_desktopPairLayout.reset();
        if (m_session)
        {
            try
            {
                m_session->Invoke<decltype(&Osmium_ClientSetDesktopPairViews)>("Osmium_ClientSetDesktopPairViews",
                    0, nullptr, nullptr);
            }
            catch (...) {}
        }
        if (!m_desktopPairPresenter) return;
        try
        {
            m_desktopPairPresenter.IsAlwaysOnTop(false);
            m_desktopPairPresenter = nullptr;
            AppWindow().SetPresenter(keepFullscreen ? AppWindowPresenterKind::FullScreen : AppWindowPresenterKind::Overlapped);
            if (AppWindowTitleBar::IsCustomizationSupported())
            {
                ExtendsContentIntoTitleBar(true);
                SetTitleBar(SessionToolbar());
            }
        }
        catch (...) { m_desktopPairPresenter = nullptr; }
    }

    bool RemoteSessionWindow::TryMapDesktopPairPoint(
        double x, double y, float& remoteX, float& remoteY) noexcept
    {
        remoteX = remoteY = 0;
        if (!m_desktopPairRequested || m_desktopPairRestoring || !m_desktopPairLayout) return false;
        const auto width = InputSurface().ActualWidth(), height = InputSurface().ActualHeight();
        if (width <= 0 || height <= 0) return false;
        const double normalizedX = x / width, normalizedY = y / height;
        return MapDesktopView(m_desktopPairLayout->First, normalizedX, normalizedY, remoteX, remoteY) ||
            MapDesktopView(m_desktopPairLayout->Second, normalizedX, normalizedY, remoteX, remoteY);
    }
}
