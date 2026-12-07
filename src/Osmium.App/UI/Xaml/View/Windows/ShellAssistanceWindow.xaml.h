#pragma once

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.Web.WebView2.Core;
import Osmium.Core.SshTerminalSession;

#include "UI/Xaml/View/Windows/ShellAssistanceWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct ShellAssistanceWindow : ShellAssistanceWindowT<ShellAssistanceWindow>
    {
        ShellAssistanceWindow();
        ~ShellAssistanceWindow();
        void SetTunnel(std::int32_t localPort, winrt::hstring const& deviceId);
        void UnlockCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void SaveCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void DeleteCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ConnectButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void DisconnectButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        void InitializeTerminal();
        bool ConfirmHostKey(std::wstring_view fingerprint, std::stop_token cancellation);
        void HandleWebMessage(winrt::Microsoft::Web::WebView2::Core::CoreWebView2 const&,
            winrt::Microsoft::Web::WebView2::Core::CoreWebView2WebMessageReceivedEventArgs const&);
        void StopSession() noexcept;

        std::int32_t localPort_{};
        std::wstring deviceId_;
        std::wstring trustedHostFingerprint_;
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog hostKeyDialog_{nullptr};
        winrt::Microsoft::UI::Xaml::Controls::TextBlock hostKeyFingerprintText_{nullptr};
        winrt::Microsoft::UI::Dispatching::DispatcherQueue dispatcher_{nullptr};
        std::shared_ptr<::Osmium::Core::SshTerminalSession> session_;
        std::jthread connectWorker_;
        std::atomic_bool closed_{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct ShellAssistanceWindow : ShellAssistanceWindowT<ShellAssistanceWindow, implementation::ShellAssistanceWindow> {};
}
