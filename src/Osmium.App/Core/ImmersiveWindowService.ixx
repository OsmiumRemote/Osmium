export module Osmium.Core.ImmersiveWindowService;

import std;
import winrt.Microsoft.UI.Xaml;

export namespace Osmium::Core
{
    void ApplyImmersiveWindowFrame(void* windowHandle, bool darkTheme, bool transparentBorder = true) noexcept;
    void SetCloseAndMinimizeBlocked(void* windowHandle, bool blocked) noexcept;
    void SyncContentBridges(void* parentWindow) noexcept;
    void InstallImmersiveWindowMessageBridge(void* windowHandle, bool darkTheme) noexcept;
    void SetCustomTitleBar(winrt::Microsoft::UI::Xaml::Window const& window,
        winrt::Microsoft::UI::Xaml::UIElement const& titleBar) noexcept;
}
