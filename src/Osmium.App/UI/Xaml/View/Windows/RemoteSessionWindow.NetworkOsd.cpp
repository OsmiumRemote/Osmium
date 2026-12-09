#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h"

import winrt.Microsoft.UI.Xaml.Media;
import winrt.Microsoft.UI.Xaml.Shapes;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.SettingsService;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using namespace Microsoft::UI::Xaml::Media;
    using winrt::Windows::Foundation::IInspectable;
    using winrt::Windows::Foundation::Point;
    using ::Osmium::Core::LocalizationService;
    using ::Osmium::Core::NetworkOsdSize;

    namespace
    {
        constexpr auto HistoryDuration = std::chrono::seconds(30);
        constexpr auto SampleInterval = std::chrono::milliseconds(500);

        void AddSegment(PathFigure const& figure, Point point)
        {
            LineSegment segment;
            segment.Point(point);
            figure.Segments().Append(segment);
        }

        void AddLine(PathGeometry const& geometry, Point begin, Point end)
        {
            PathFigure line;
            line.IsFilled(false);
            line.StartPoint(begin);
            AddSegment(line, end);
            geometry.Figures().Append(line);
        }
    }

    void RemoteSessionWindow::InitializeNetworkOsd()
    {
        NetworkOsdTitle().Text(LocalizationService::GetString(L"Session_NetworkOsdTitle"));
        NetworkOsdToggleItem().Text(LocalizationService::GetString(L"Session_NetworkOsd"));
        NetworkOsdSizeMenu().Text(LocalizationService::GetString(L"Session_NetworkOsdSize"));
        NetworkOsdSmallItem().Text(LocalizationService::GetString(L"Session_NetworkOsdSmall"));
        NetworkOsdMediumItem().Text(LocalizationService::GetString(L"Session_NetworkOsdMedium"));
        NetworkOsdLargeItem().Text(LocalizationService::GetString(L"Session_NetworkOsdLarge"));
        UpdateNetworkOsdMenu();
        const auto layout = [weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->LayoutNetworkOsd();
        };
        VideoStage().SizeChanged(layout);
        TransferNotice().SizeChanged(layout);
        NetworkOsdPlot().SizeChanged([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->DrawNetworkOsd();
        });
    }

    void RemoteSessionWindow::UpdateNetworkOsdMenu()
    {
        NetworkOsdToggleItem().IsChecked(m_showNetworkOsd);
        NetworkOsdSizeMenu().IsEnabled(m_showNetworkOsd);
        NetworkOsdSmallItem().IsChecked(m_networkOsdSize == NetworkOsdSize::Small);
        NetworkOsdMediumItem().IsChecked(m_networkOsdSize == NetworkOsdSize::Medium);
        NetworkOsdLargeItem().IsChecked(m_networkOsdSize == NetworkOsdSize::Large);
    }

    void RemoteSessionWindow::SaveNetworkOsd() noexcept
    {
        try { ::Osmium::Core::SettingsService(::Osmium::Core::ExecutableDirectory()).SaveNetworkOsd(m_showNetworkOsd, m_networkOsdSize); }
        catch (...) {}
    }

    void RemoteSessionWindow::NetworkOsdToggle_Click(IInspectable const&, RoutedEventArgs const&)
    {
        m_showNetworkOsd = NetworkOsdToggleItem().IsChecked();
        m_networkSamples.clear();
        SaveNetworkOsd();
        UpdateNetworkOsdMenu();
        LayoutNetworkOsd();
        if (m_showNetworkOsd && m_session) SampleNetworkOsd(m_session->ReadSnapshot().stats);
    }

    void RemoteSessionWindow::NetworkOsdSize_Click(IInspectable const&, RoutedEventArgs const&)
    {
        m_networkOsdSize = NetworkOsdSmallItem().IsChecked() ? NetworkOsdSize::Small :
            NetworkOsdLargeItem().IsChecked() ? NetworkOsdSize::Large : NetworkOsdSize::Medium;
        SaveNetworkOsd();
        UpdateNetworkOsdMenu();
        LayoutNetworkOsd();
    }

    void RemoteSessionWindow::LayoutNetworkOsd()
    {
        const bool visible = m_showNetworkOsd && m_firstFrame && !m_closed;
        auto overlay = NetworkOsdBorder();
        overlay.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
        if (!visible) return;

        const auto size = m_networkOsdSize == NetworkOsdSize::Small ? winrt::Windows::Foundation::Size{166, 90} :
            m_networkOsdSize == NetworkOsdSize::Large ? winrt::Windows::Foundation::Size{278, 148} :
            winrt::Windows::Foundation::Size{220, 116};
        double right = 14, bottom = 12;
        double width = std::max(0.0, VideoStage().ActualWidth() - 2 * right);
        double height = std::max(0.0, VideoStage().ActualHeight() - 2 * bottom);
        if (TransferNotice().Visibility() == Visibility::Visible)
        {
            const double side = TransferNotice().ActualWidth() + 8;
            const double above = TransferNotice().ActualHeight() + 8;
            if (width - side >= size.Width || height - above < size.Height)
            {
                right += side;
                width -= side;
            }
            else
            {
                bottom += above;
                height -= above;
            }
        }
        overlay.Margin(Thickness{0, 0, right, bottom});
        overlay.Width(std::clamp(width, 0.0, static_cast<double>(size.Width)));
        overlay.Height(std::clamp(height, 0.0, static_cast<double>(size.Height)));
        const double fontSize = m_networkOsdSize == NetworkOsdSize::Small ? 10 :
            m_networkOsdSize == NetworkOsdSize::Large ? 13 : 11;
        NetworkOsdTitle().FontSize(fontSize);
        NetworkOsdLatency().FontSize(fontSize);
        NetworkOsdBitrate().FontSize(fontSize - 1);
        NetworkOsdLoss().FontSize(fontSize - 1);
    }

    void RemoteSessionWindow::SampleNetworkOsd(OsmiumClientStats const& stats)
    {
        if (!m_showNetworkOsd || !m_firstFrame || m_closed) return;
        const auto now = std::chrono::steady_clock::now();
        if (!m_networkSamples.empty() && now - m_networkSamples.back().Time < SampleInterval) return;
        const std::uint32_t rtt = stats.linkSilentMs < 1500 ? stats.rttMs : 0;
        m_networkSamples.push_back({now, rtt, stats.transportRoute});
        while (now - m_networkSamples.front().Time > HistoryDuration) m_networkSamples.pop_front();

        NetworkOsdLatency().Text(rtt ? std::to_wstring(rtt) + L" ms" : std::wstring(L"—"));
        const std::array bitrate{std::format(L"{:.1f}", std::max(0.0, static_cast<double>(stats.bitrateMbps)))};
        const std::array loss{std::format(L"{:.1f}", stats.packetLossPercent)};
        NetworkOsdBitrate().Text(LocalizationService::Format(L"Session_NetworkOsdBitrateFmt", bitrate));
        NetworkOsdLoss().Text(LocalizationService::Format(L"Session_NetworkOsdLossFmt", loss));
        LayoutNetworkOsd();
        DrawNetworkOsd();
    }

    void RemoteSessionWindow::DrawNetworkOsd()
    {
        const auto width = static_cast<float>(NetworkOsdPlot().ActualWidth());
        const auto height = static_cast<float>(NetworkOsdPlot().ActualHeight());
        if (!m_showNetworkOsd || width < 2 || height < 2) return;
        PathGeometry grid, trace, area;
        for (int i = 1; i < 5; ++i)
        {
            const float x = width * static_cast<float>(i) / 5;
            AddLine(grid, Point{x, 0}, Point{x, height});
        }
        for (int i = 1; i < 4; ++i)
        {
            const float y = height * static_cast<float>(i) / 4;
            AddLine(grid, Point{0, y}, Point{width, y});
        }
        NetworkOsdGridLines().Data(grid);

        if (!m_networkSamples.empty())
        {
            const auto end = m_networkSamples.back().Time;
            const auto highest = std::ranges::max(m_networkSamples, {}, &NetworkSample::Rtt).Rtt;
            const float maximum = std::max(20.0f, static_cast<float>(highest) * 1.15f);
            std::vector<Point> points;
            const auto finish = [&]
            {
                if (points.size() == 1)
                {
                    const Point point = points.front();
                    AddLine(trace, Point{std::max(0.0f, point.X - 1), point.Y}, Point{std::min(width, point.X + 1), point.Y});
                }
                if (points.size() > 1)
                {
                    PathFigure line, fill;
                    line.IsFilled(false);
                    line.StartPoint(points.front());
                    fill.IsClosed(true);
                    fill.StartPoint(Point{points.front().X, height});
                    AddSegment(fill, points.front());
                    for (const auto point : std::span(points).subspan(1))
                    {
                        AddSegment(line, point);
                        AddSegment(fill, point);
                    }
                    AddSegment(fill, Point{points.back().X, height});
                    trace.Figures().Append(line);
                    area.Figures().Append(fill);
                }
                points.clear();
            };
            int route{};
            for (auto const& sample : m_networkSamples)
            {
                if (!sample.Rtt || sample.Route != route) finish();
                route = sample.Route;
                if (!sample.Rtt) continue;
                const float age = std::chrono::duration<float>(end - sample.Time).count();
                const float x = width * (1 - age / std::chrono::duration<float>(HistoryDuration).count());
                const float y = height - 1 - (height - 2) * static_cast<float>(sample.Rtt) / maximum;
                points.emplace_back(x, y);
            }
            finish();
        }
        NetworkOsdLine().Data(trace);
        NetworkOsdArea().Data(area);
    }
    void RemoteSessionWindow::AutomaticRelayFallback_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_session || m_closed) return;
        m_automaticRelayFallback = AutomaticRelayFallbackItem().IsChecked();
        try { m_session->SetAutomaticRelayFallback(m_automaticRelayFallback); } catch (...) {}
        try
        {
            ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            auto preferences = settings.ReadSettings();
            preferences.AutomaticRelayFallback = m_automaticRelayFallback;
            settings.SaveSettings(preferences);
        }
        catch (...) {}
    }


}
