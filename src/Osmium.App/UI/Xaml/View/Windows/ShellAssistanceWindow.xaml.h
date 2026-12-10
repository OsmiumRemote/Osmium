#pragma once

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.Web.WebView2.Core;
import Osmium.Core.PortMappingBridge;
import Osmium.Core.PortMappingTypes;
import Osmium.Core.SshTerminalSession;

#include "UI/Xaml/View/Windows/ShellAssistanceWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct ShellAssistanceWindow : ShellAssistanceWindowT<ShellAssistanceWindow>
    {
        ShellAssistanceWindow();
        ShellAssistanceWindow(std::shared_ptr<::Osmium::Core::PortMappingBridge> bridge, std::wstring deviceName);
        ~ShellAssistanceWindow();
        void SetTunnel(std::int32_t localPort, winrt::hstring const& deviceId);
        void UnlockCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void SaveCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void DeleteCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ConnectButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void DisconnectButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        struct RemoteTerminalInput final
        {
            std::vector<std::byte> Bytes;
            std::uint16_t Columns{}, Rows{};
            bool Resize{};
        };

        struct RemoteTerminalState final
        {
            std::mutex Mutex;
            std::condition_variable_any Changed;
            std::deque<RemoteTerminalInput> Input;
            std::uint64_t NextSequence{}, RenderedSequence{};
            std::uint16_t Columns{ 80 }, Rows{ 24 };
            bool Connected{}, Stopped{};
        };

        void InitializeWindow();
        void InitializeTerminal();
        bool ConfirmHostKey(std::wstring_view fingerprint, std::stop_token cancellation);
        void HandleWebMessage(winrt::Microsoft::Web::WebView2::Core::CoreWebView2 const&,
                              winrt::Microsoft::Web::WebView2::Core::CoreWebView2WebMessageReceivedEventArgs const&);
        void StartRemoteTerminal();
        void StopRemoteTerminal() noexcept;
        void EndRemoteTerminal();
        void FailRemoteTerminal(::Osmium::Core::PortMappingError error);
        void QueueRemoteTerminalInput(RemoteTerminalInput input);
        static std::string EncodeTerminalOutput(std::span<std::byte const> bytes);
        void StopSession() noexcept;

        std::int32_t m_localPort{};
        std::wstring m_deviceId;
        std::wstring m_trustedHostFingerprint;
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog m_hostKeyDialog{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_hostKeyFingerprintText{ nullptr };
        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
        std::shared_ptr<::Osmium::Core::SshTerminalSession> m_session;
        std::shared_ptr<::Osmium::Core::PortMappingBridge> m_remoteTerminalBridge;
        std::shared_ptr<RemoteTerminalState> m_remoteTerminalState;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_remoteTerminalReadyTimer{ nullptr };
        std::jthread m_connectWorker;
        std::jthread m_remoteTerminalOpenWorker, m_remoteTerminalInputWorker;
        std::wstring m_remoteTerminalDeviceName;
        bool m_remoteTerminalMode{}, m_remoteTerminalStarted{};
        std::atomic_bool m_closed{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct ShellAssistanceWindow : ShellAssistanceWindowT<ShellAssistanceWindow, implementation::ShellAssistanceWindow>
    {
    };
}
