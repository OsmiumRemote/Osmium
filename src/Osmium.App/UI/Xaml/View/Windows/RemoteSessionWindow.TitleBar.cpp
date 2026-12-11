#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h"

import std;
import winrt.Windows.UI;
import winrt.Microsoft.UI.Text;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Input;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Osmium.ViewModels;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    namespace Core = ::Osmium::Core;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using namespace Microsoft::UI::Xaml::Media;

    void RemoteSessionWindow::RefreshDisplayTabs()
    {
        // The XAML ItemsControl owns the tab template; refresh only its bound display records.
        // ItemsControl（项目控件）和 DataTemplate（数据模板）在 XAML 中定义；此处只更新绑定数据。
        if (m_renderedDisplayTabs != m_hostStatus.Displays)
        {
            m_renderedDisplayTabs = m_hostStatus.Displays;
            m_hoveredDisplayIndex = -1;
            const bool multipleDisplays = m_renderedDisplayTabs.size() > 1;
            const auto primaryTag = Core::LocalizationService::GetString(L"Session_PrimaryDisplayTag");
            const auto trim = [](std::wstring_view value)
                {
                    const auto first = value.find_first_not_of(L" \t\r\n");
                    if (first == std::wstring_view::npos) return std::wstring_view{};
                    const auto last = value.find_last_not_of(L" \t\r\n");
                    return value.substr(first, last - first + 1);
                };
            std::vector<winrt::Osmium::ViewModels::RemoteDisplayTabEntry> entries;
            entries.reserve(m_renderedDisplayTabs.size());

            for (auto const& display : m_renderedDisplayTabs)
            {
                auto name = trim(display.DeviceName);
                if (name.empty()) name = trim(display.Name);
                const auto displayName = name.empty() ? L"DISPLAY" + std::to_wstring(display.Index + 1) : std::wstring(name);
                const auto label = multipleDisplays ? std::to_wstring(display.Index + 1) + L". " + displayName : displayName;
                const auto primarySuffix = display.IsPrimary ? L" (" + primaryTag + L")" : L"";
                const auto tooltip = label + primarySuffix + L" - " + std::to_wstring(display.Width) + L"×" +
                    std::to_wstring(display.Height) + L" @ " + std::to_wstring(display.RefreshRate) + L"Hz";
                entries.emplace_back(display.Index, hstring(label), hstring(tooltip), multipleDisplays ? 150.0 : 185.0);
            }

            m_viewModel.DisplayTabs().ReplaceAll(entries);
            DisplayTabsScrollViewer().Visibility(entries.empty() ? Visibility::Collapsed : Visibility::Visible);
        }

        UpdateDisplayTabSelection();
    }

    void RemoteSessionWindow::UpdateTitleNetworkStats(OsmiumClientStats const& stats, bool ended)
    {
        TitleNetworkPanel().Visibility(ended ? Visibility::Collapsed : Visibility::Visible);
        if (ended) return;

        TitleLatencyText().Text(std::to_wstring(stats.rttMs) + L" ms");
        TitleBitrateText().Text(std::format(L"{:.2f} Mbps", stats.bitrateMbps));
        TitleFpsText().Text(std::format(L"{:.1f} FPS", stats.fps));

        // The legacy resource has a .NET format suffix; replace it explicitly because the C++ formatter accepts plain {0} only.
        // 旧资源使用 .NET 的小数格式标记；C++ 本地化格式器只替换 {0}，因此保留两位小数后显式替换。
        auto packetLoss = Core::LocalizationService::GetString(L"Session_TitlePacketLossFmt");
        const auto packetLossValue = std::format(L"{:.2f}", stats.packetLossPercent);
        const auto placeholder = packetLoss.find(L"{0:F2}");
        if (placeholder != std::wstring::npos) packetLoss.replace(placeholder, 6, packetLossValue);
        TitlePacketLossText().Text(packetLoss);

        const int route = stats.transportRoute > 0 ? stats.transportRoute : 3;
        const std::wstring_view routeKey = route == 1 ? L"Session_RouteLan" :
            route == 2 ? L"Session_RouteIpv6" : route == 4 ? L"Session_RouteRelay" : L"Session_RouteDirect";
        TitleRouteText().Text(Core::LocalizationService::GetString(routeKey));
    }

    void RemoteSessionWindow::UpdateDisplayTabSelection()
    {
        // Keep a requested target highlighted while the host status acknowledgement is in flight.
        // 主机回报切屏结果前，先高亮用户请求的目标屏幕。
        const int activeIndex = m_pendingDisplayIndex >= 0 ? m_pendingDisplayIndex : m_hostStatus.ActiveDisplayIndex;
        const bool dark = Root().ActualTheme() == ElementTheme::Dark;
        const auto color = [](std::uint8_t alpha, std::uint8_t red, std::uint8_t green, std::uint8_t blue)
            {
                return winrt::Windows::UI::Color{ alpha, red, green, blue };
            };
        const auto activeBackground = SolidColorBrush(m_fullscreen ? color(0x88, 0x24, 0x2C, 0x3A) :
                                                      color(dark ? 0x26 : 0xDC, 0xFF, 0xFF, 0xFF));
        const auto activeBorder = SolidColorBrush(m_fullscreen ? color(0x44, 0xFF, 0xFF, 0xFF) :
                                                  dark ? color(0x30, 0xFF, 0xFF, 0xFF) : color(0x22, 0, 0, 0));
        SessionMenuTabFill().Fill(activeBackground);
        SessionMenuTabStroke().Stroke(activeBorder);
        SessionMenuButton().Foreground(SolidColorBrush(m_fullscreen || dark
                                                       ? color(0xFF, 0xF8, 0xFA, 0xFC) : color(0xFF, 0x0F, 0x17, 0x2A)));

        const auto tabs = m_viewModel.DisplayTabs();
        for (std::uint32_t index = 0; index < tabs.Size(); ++index)
        {
            const auto tab = tabs.GetAt(index);
            const bool active = tab.Index() == activeIndex;
            const bool nextIsActive = index + 1 < tabs.Size() && tabs.GetAt(index + 1).Index() == activeIndex;
            tab.SetVisualState(active, tab.Index() == m_hoveredDisplayIndex, dark, m_fullscreen, !active && !nextIsActive);
        }

        for (auto const& menuItem : DisplaySelectionMenu().Items())
        {
            if (const auto radio = menuItem.try_as<RadioMenuFlyoutItem>(); radio && radio.Tag())
                radio.IsChecked(winrt::unbox_value<std::int32_t>(radio.Tag()) == activeIndex);
        }
    }

    void RemoteSessionWindow::DisplayTab_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto button = sender.try_as<Button>();
        if (button && button.Tag()) SwitchDisplay(winrt::unbox_value<std::int32_t>(button.Tag()));
    }

    void RemoteSessionWindow::DisplayTab_PointerEntered(
        IInspectable const& sender, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&)
    {
        const auto button = sender.try_as<Button>();
        if (!button || !button.Tag()) return;
        m_hoveredDisplayIndex = winrt::unbox_value<std::int32_t>(button.Tag());
        UpdateDisplayTabSelection();
    }

    void RemoteSessionWindow::DisplayTab_PointerExited(
        IInspectable const& sender, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&)
    {
        const auto button = sender.try_as<Button>();
        if (!button || !button.Tag() || m_hoveredDisplayIndex != winrt::unbox_value<std::int32_t>(button.Tag())) return;
        m_hoveredDisplayIndex = -1;
        UpdateDisplayTabSelection();
    }
}
