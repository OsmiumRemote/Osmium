export module Osmium.UI.Shell.PopupCornerHelper;

import std;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Media;

export namespace Osmium::UI::Shell
{
    void AttachPopupCornerBehavior(winrt::Microsoft::UI::Xaml::Window const& window);
    void AttachMenuFlyoutCornerBehavior(winrt::Microsoft::UI::Xaml::Controls::MenuFlyout const& flyout, winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor);
    void RoundOpenPopups(winrt::Microsoft::UI::Xaml::XamlRoot const& root) noexcept;
}
