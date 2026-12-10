#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h"

import std;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.LocalizationService;
import Osmium.Core.NativeEngineApi;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    bool RemoteSessionWindow::CanChangeHostDisplay() const noexcept
    {
        // A system-display token is safe only while the matching physical display is active and input is authorized.
        // 系统显示器令牌只在对应物理屏幕处于活动状态且会话有输入权限时有效。
        const auto& display = m_hostStatus.SessionVirtualDisplay;
        const bool viewingVirtual = display && display->Index >= 0 && display->Index == m_hostStatus.ActiveDisplayIndex;
        return m_session && !m_session->StopRequested() && !m_session->ViewOnly() && m_hostStatus.InputAllowed && !viewingVirtual &&
            !m_desktopPairRequested && !m_hostStatus.RequiresSecureDesktopInput() && m_systemDisplay &&
            m_systemDisplay->Token != 0 && m_systemDisplay->Index == m_hostStatus.ActiveDisplayIndex &&
            m_pendingDisplayIndex < 0 && !m_closed;
    }

    void RemoteSessionWindow::SetHostDisplaySetting(int setting, int value, std::uint32_t token, int index)
    {
        if (!CanChangeHostDisplay() || token != m_systemDisplay->Token || index != m_systemDisplay->Index) return;
        m_session->Invoke<decltype(&Osmium_ClientSetHostDisplaySetting)>(
            "Osmium_ClientSetHostDisplaySetting", token, index, setting, value);
    }

    void RemoteSessionWindow::SyncHostDisplaySettingsMenu()
    {
        bool hasMultipleOrientations{};
        if (m_systemDisplay && !m_systemDisplay->Orientations.empty())
        {
            const auto first = m_systemDisplay->Orientations.front();
            hasMultipleOrientations = std::ranges::any_of(m_systemDisplay->Orientations,
                                                          [first](int orientation)
                                                          {
                                                              return orientation != first;
                                                          });
        }

        // The legacy menu disappears entirely when the active display exposes no system controls.
        // 旧版在当前显示器没有任何可调选项时隐藏整个子菜单及其分隔线。
        const bool visible = m_systemDisplay && m_systemDisplay->Token != 0 &&
            (!m_systemDisplay->Scales.empty() || !m_systemDisplay->RefreshRates.empty() ||
             hasMultipleOrientations || m_systemDisplay->HdrSupported);
        const auto visibility = visible ? Visibility::Visible : Visibility::Collapsed;
        MenuSubHostDisplay().Visibility(visibility);
        HostDisplaySettingsSeparator().Visibility(visibility);
        MenuSubHostDisplay().IsEnabled(CanChangeHostDisplay());
    }

    void RemoteSessionWindow::RefreshHostDisplaySettingMenus()
    {
        if (!m_systemDisplay)
        {
            HostScaleMenu().Items().Clear();
            HostScaleMenu().Visibility(Visibility::Collapsed);
            HostRefreshMenu().Items().Clear();
            HostRefreshMenu().Visibility(Visibility::Collapsed);
            HostOrientationMenu().Items().Clear();
            HostOrientationMenu().Visibility(Visibility::Collapsed);
            HostHdrItem().Visibility(Visibility::Collapsed);
            HostHdrItem().IsEnabled(false);
            SyncHostDisplaySettingsMenu();
            return;
        }

        const auto& display = *m_systemDisplay;
        const auto build = [this](MenuFlyoutSubItem const& menu, std::span<int const> options, int selected,
                                  int setting, auto const& label)
            {
                menu.Items().Clear();
                menu.IsEnabled(!options.empty());
                menu.Visibility(options.empty() ? Visibility::Collapsed : Visibility::Visible);
                const auto token = m_systemDisplay->Token;
                const auto index = m_systemDisplay->Index;
                for (const int option : options)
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

        build(HostScaleMenu(), display.Scales, display.Scale, 1, [](int value)
              {
                  return to_hstring(value) + L"%";
              });
        build(HostRefreshMenu(), display.RefreshRates, display.RefreshRate, 2, [](int value)
              {
                  return to_hstring(value) + L" Hz";
              });

        std::vector<int> orientations;
        orientations.reserve(display.Orientations.size());
        // Drivers can report duplicate or out-of-range values; mirror the legacy distinct, 0–3 option list.
        // 驱动可能返回重复或越界值，沿用旧实现去重并限制在四种方向值内。
        for (const int orientation : display.Orientations)
        {
            if (orientation >= 0 && orientation <= 3 &&
                std::ranges::find(orientations, orientation) == orientations.end())
                orientations.push_back(orientation);
        }
        if (orientations.size() > 1)
        {
            build(HostOrientationMenu(), orientations, display.Orientation, 4, [](int value)
                  {
                      // Device orientation and view rotation use opposite quarter-turn directions in the legacy UI.
                      // 驱动方向值与界面旋转方向相反，按旧 C# 的反向四分之一转映射显示本地化标签。
                      const int quarterTurns = (4 - value) % 4;
                      const auto key = quarterTurns == 1 ? L"Session_RotateClockwise" :
                          quarterTurns == 2 ? L"Session_RotateHalfTurn" :
                          quarterTurns == 3 ? L"Session_RotateCounterclockwise" : L"Session_RotateDefault";
                      return hstring(::Osmium::Core::LocalizationService::GetString(key));
                  });
        }
        else
        {
            HostOrientationMenu().Items().Clear();
            HostOrientationMenu().IsEnabled(false);
            HostOrientationMenu().Visibility(Visibility::Collapsed);
        }

        HostHdrItem().Visibility(display.HdrSupported ? Visibility::Visible : Visibility::Collapsed);
        HostHdrItem().IsEnabled(display.HdrSupported);
        HostHdrItem().IsChecked(display.HdrEnabled);
        SyncHostDisplaySettingsMenu();
    }

    void RemoteSessionWindow::HostHdr_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_systemDisplay || !m_systemDisplay->HdrSupported) return;
        HostHdrItem().IsChecked(m_systemDisplay->HdrEnabled);
        SetHostDisplaySetting(3, m_systemDisplay->HdrEnabled ? 0 : 1, m_systemDisplay->Token, m_systemDisplay->Index);
    }
}
