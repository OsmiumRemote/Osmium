#include "XamlWorkaround.h"
#include <windows.h>
#include <wincrypt.h>
#include <shlobj.h>
#include "UI/Xaml/View/Windows/ShellAssistanceWindow.xaml.h"
#include "Generated Files/UI/Xaml/View/Windows/ShellAssistanceWindow.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Windows/ShellAssistanceWindow.g.cpp")
#include "UI/Xaml/View/Windows/ShellAssistanceWindow.g.cpp"
#endif

import std;
import winrt_base;
import winrt.Windows.Data.Json;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.Web.WebView2.Core;
import Osmium.Core.SshTerminalSession;
import Osmium.Core.ClipboardService;
import Osmium.Core.LocalizationService;
import Osmium.Core.PortMappingMessages;
import Osmium.Core.ShellCredentialStore;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    namespace
    {
        ::Osmium::Core::ShellCredentialStore CredentialStore()
        {
            PWSTR path{};
            winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &path));
            std::filesystem::path folder(path);
            CoTaskMemFree(path);
            return ::Osmium::Core::ShellCredentialStore(folder);
        }
    }

    ShellAssistanceWindow::ShellAssistanceWindow()
    {
        InitializeWindow();
    }

    ShellAssistanceWindow::ShellAssistanceWindow(std::shared_ptr<::Osmium::Core::PortMappingBridge> bridge,
                                                 std::wstring deviceName)
        : m_remoteTerminalBridge(std::move(bridge)),
        m_remoteTerminalState(std::make_shared<RemoteTerminalState>()),
        m_remoteTerminalDeviceName(std::move(deviceName)), m_remoteTerminalMode(true)
    {
        InitializeWindow();
        LoginPanel().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
        RemoteTerminalPanel().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
        RemoteTerminalTitle().Text(winrt::hstring(::Osmium::Core::LocalizationService::GetString(L"Shell_TerminalLabel")));
        RemoteTerminalDevice().Text(winrt::hstring(m_remoteTerminalDeviceName));
        RemoteTerminalStatus().Text(winrt::hstring(::Osmium::Core::LocalizationService::GetString(L"Shell_WaitingForApproval")));
        const std::array arguments{ m_remoteTerminalDeviceName };
        Title(winrt::hstring(::Osmium::Core::LocalizationService::Format(L"Shell_WindowTitleFmt", arguments)));
    }

    void ShellAssistanceWindow::InitializeWindow()
    {
        InitializeComponent();
        if (!m_remoteTerminalMode) Title(L"Secure shell");
        m_dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        // Keep the trust prompt's fixed visual structure and localized button labels in XAML.
        m_hostKeyDialog = Root().Resources().Lookup(winrt::box_value(L"hostKeyDialog")).as<
            winrt::Microsoft::UI::Xaml::Controls::ContentDialog>();
        m_hostKeyFingerprintText = m_hostKeyDialog.Content().as<winrt::Microsoft::UI::Xaml::Controls::TextBlock>();
        TerminalView().EnsureCoreWebView2Async().Completed([weak = get_weak()](auto const& action, auto const& status)
                                                           {
                                                               auto self = weak.get();
                                                               if (!self) return;
                                                               if (status != winrt::Windows::Foundation::AsyncStatus::Completed)
                                                               {
                                                                   if (self->m_remoteTerminalMode)
                                                                       self->FailRemoteTerminal(::Osmium::Core::PortMappingError::ShellUnavailable);
                                                                   return;
                                                               }
                                                               try
                                                               {
                                                                   action.GetResults();
                                                               }
                                                               catch (...)
                                                               {
                                                                   if (self->m_remoteTerminalMode)
                                                                       self->FailRemoteTerminal(::Osmium::Core::PortMappingError::ShellUnavailable);
                                                                   return;
                                                               }
                                                               self->InitializeTerminal();
                                                           });
        Closed([weak = get_weak()](auto&&, auto&&)
               {
                   if (auto self = weak.get())
                   {
                       self->m_closed = true; self->StopSession();
                   }
               });
    }

    ShellAssistanceWindow::~ShellAssistanceWindow()
    {
        StopSession();
    }

    void ShellAssistanceWindow::SetTunnel(std::int32_t localPort, winrt::hstring const& deviceId)
    {
        m_localPort = localPort;
        m_deviceId = ::Osmium::Core::ShellCredentialStore::DeviceId(deviceId);
        DeviceText().Text(L"SSH tunnel to " + std::wstring(deviceId) + L" on localhost:" + std::to_wstring(localPort));
        try
        {
            if (!CredentialStore().Read(m_deviceId).empty()) StatusText().Text(L"Saved credentials are available to unlock.");
        }
        catch (...)
        {
        }
    }

    void ShellAssistanceWindow::UnlockCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&,
                                                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        const auto master = std::wstring(MasterPasswordBox().Password());
        if (master.empty())
        {
            StatusText().Text(L"Enter the credential master password."); return;
        }
        try
        {
            const auto envelope = CredentialStore().Read(m_deviceId);
            if (envelope.empty())
            {
                StatusText().Text(L"No saved credential exists for this device."); return;
            }
            const auto credential = CredentialStore().Decrypt(m_deviceId, master, envelope);
            UsernameBox().Text(credential.username);
            PrivateKeyBox().Text(credential.privateKey);
            m_trustedHostFingerprint = credential.hostKey;
            if (!credential.privateKey.empty()) PrivateKeyPassphraseBox().Password(credential.secret);
            else PasswordBox().Password(credential.secret);
            StatusText().Text(L"Saved SSH credentials unlocked.");
        }
        catch (...)
        {
            StatusText().Text(L"Could not unlock saved credentials.");
        }
    }

    void ShellAssistanceWindow::SaveCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&,
                                                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (!SaveCredentialCheckBox().IsChecked().Value())
        {
            StatusText().Text(L"Enable local saving first."); return;
        }
        const auto master = std::wstring(MasterPasswordBox().Password());
        if (master.empty() || UsernameBox().Text().empty())
        {
            StatusText().Text(L"Enter a master password and SSH username."); return;
        }
        try
        {
            ::Osmium::Core::ShellCredential credential;
            credential.username = std::wstring(UsernameBox().Text());
            credential.privateKey = std::wstring(PrivateKeyBox().Text());
            credential.hostKey = m_trustedHostFingerprint;
            credential.secret = credential.privateKey.empty() ? std::wstring(PasswordBox().Password()) :
                std::wstring(PrivateKeyPassphraseBox().Password());
            const auto store = CredentialStore();
            store.Write(m_deviceId, store.Encrypt(m_deviceId, master, credential));
            StatusText().Text(L"SSH credentials saved locally.");
        }
        catch (...)
        {
            StatusText().Text(L"Could not save SSH credentials.");
        }
    }

    void ShellAssistanceWindow::DeleteCredentialButton_Click(winrt::Windows::Foundation::IInspectable const&,
                                                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        try
        {
            CredentialStore().Delete(m_deviceId); StatusText().Text(L"Saved credentials deleted.");
        }
        catch (...)
        {
            StatusText().Text(L"Could not delete saved credentials.");
        }
    }

    void ShellAssistanceWindow::InitializeTerminal()
    {
        auto core = TerminalView().CoreWebView2();
        if (!core) return;
        wchar_t modulePath[MAX_PATH]{};
        const auto length = GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(std::size(modulePath)));
        if (!length || length >= std::size(modulePath)) return;
        const auto assets = std::filesystem::path(std::wstring_view(modulePath, length)).parent_path() / L"Assets" / L"Shell";
        core.SetVirtualHostNameToFolderMapping(L"osmium-shell.local", assets.native(),
                                               winrt::Microsoft::Web::WebView2::Core::CoreWebView2HostResourceAccessKind::DenyCors);
        core.Settings().AreDevToolsEnabled(false);
        core.Settings().AreBrowserAcceleratorKeysEnabled(false);
        core.Settings().AreDefaultContextMenusEnabled(false);
        core.NavigationStarting([weak = get_weak()](auto const&, auto const& args)
                                {
                                    if (args.Uri() != L"https://osmium-shell.local/index.html") args.Cancel(true);
                                });
        core.FrameNavigationStarting([](auto const&, auto const& args)
                                     {
                                         args.Cancel(true);
                                     });
        core.NewWindowRequested([](auto const&, auto const& args)
                                {
                                    args.Handled(true);
                                });
        core.PermissionRequested([](auto const&, auto const& args)
                                 {
                                     args.State(winrt::Microsoft::Web::WebView2::Core::CoreWebView2PermissionState::Deny);
                                 });
        core.WebMessageReceived([weak = get_weak()](auto const& sender,
                                                    winrt::Microsoft::Web::WebView2::Core::CoreWebView2WebMessageReceivedEventArgs const& args)
                                {
                                    if (auto self = weak.get()) self->HandleWebMessage(sender, args);
                                });
        core.Navigate(L"https://osmium-shell.local/index.html");
        if (m_remoteTerminalMode)
        {
            m_remoteTerminalReadyTimer = m_dispatcher.CreateTimer();
            m_remoteTerminalReadyTimer.Interval(std::chrono::seconds(10));
            m_remoteTerminalReadyTimer.IsRepeating(false);
            m_remoteTerminalReadyTimer.Tick([weak = get_weak()](auto const&, auto const&)
                                            {
                                                if (auto self = weak.get(); self && !self->m_remoteTerminalStarted)
                                                    self->FailRemoteTerminal(::Osmium::Core::PortMappingError::ShellUnavailable);
                                            });
            m_remoteTerminalReadyTimer.Start();
        }
    }

    std::string ShellAssistanceWindow::EncodeTerminalOutput(std::span<std::byte const> bytes)
    {
        if (bytes.empty() || bytes.size() > std::numeric_limits<DWORD>::max()) return {};
        const auto size = static_cast<DWORD>(bytes.size());
        DWORD length{};
        if (!CryptBinaryToStringA(reinterpret_cast<BYTE const*>(bytes.data()), size,
                                  CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &length)) return {};
        std::string encoded(length, '\0');
        if (!CryptBinaryToStringA(reinterpret_cast<BYTE const*>(bytes.data()), size,
                                  CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded.data(), &length)) return {};
        if (length && encoded[length - 1] == '\0') encoded.resize(length - 1);
        return encoded;
    }

    void ShellAssistanceWindow::ConnectButton_Click(winrt::Windows::Foundation::IInspectable const&,
                                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (m_localPort <= 0)
        {
            StatusText().Text(L"The SSH tunnel is not active."); return;
        }
        StopSession();
        auto session = std::make_shared<::Osmium::Core::SshTerminalSession>();
        m_session = session;
        ConnectButton().IsEnabled(false);
        DisconnectButton().IsEnabled(true);
        StatusText().Text(L"Connecting to the SSH server…");
        const auto dispatcher = m_dispatcher;
        const auto username = std::wstring(UsernameBox().Text());
        const auto password = std::wstring(PasswordBox().Password());
        const auto privateKey = std::wstring(PrivateKeyBox().Text());
        const auto passphrase = std::wstring(PrivateKeyPassphraseBox().Password());
        const auto trustedFingerprint = m_trustedHostFingerprint;
        const auto port = static_cast<std::uint16_t>(m_localPort);
        m_connectWorker = std::jthread([weak = get_weak(), dispatcher, session, username, password, privateKey, passphrase, trustedFingerprint, port](std::stop_token stop)
                                       {
                                           const auto output = [weak, dispatcher](std::span<std::byte const> bytes)
                                               {
                                                   auto encoded = ShellAssistanceWindow::EncodeTerminalOutput(bytes);
                                                   if (encoded.empty()) return;
                                                   if (dispatcher) dispatcher.TryEnqueue([weak, encoded = std::move(encoded)]
                                                                                         {
                                                                                             if (auto self = weak.get())
                                                                                             {
                                                                                                 if (!self->TerminalView().CoreWebView2()) return;
                                                                                                 winrt::Windows::Data::Json::JsonObject message;
                                                                                                 message.Insert(L"type", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"output"));
                                                                                                 message.Insert(L"text", winrt::Windows::Data::Json::JsonValue::CreateStringValue(winrt::to_hstring(encoded)));
                                                                                                 self->TerminalView().CoreWebView2().PostWebMessageAsJson(message.Stringify());
                                                                                             }
                                                                                         });
                                               };
                                           const auto trust = [weak](std::wstring_view fingerprint, std::stop_token token)
                                               {
                                                   auto strong = weak.get();
                                                   if (!strong) return false;
                                                   auto* window = strong.get();
                                                   strong = nullptr;
                                                   return window->ConfirmHostKey(fingerprint, token);
                                               };
                                           const bool connected = session->Connect(port, username, password, privateKey, passphrase,
                                                                                   trustedFingerprint, output, trust, stop);
                                           const auto error = session->LastError();
                                           const auto fingerprint = session->HostFingerprint();
                                           if (dispatcher) dispatcher.TryEnqueue([weak, connected, error, fingerprint]
                                                                                 {
                                                                                     if (auto self = weak.get())
                                                                                     {
                                                                                         self->ConnectButton().IsEnabled(true);
                                                                                         if (!connected) self->DisconnectButton().IsEnabled(false);
                                                                                         self->StatusText().Text(connected ? L"SSH terminal connected." : error.empty() ? L"SSH connection failed." : error);
                                                                                         if (connected && !fingerprint.empty()) self->m_trustedHostFingerprint = fingerprint;
                                                                                         self->LoginPanel().Visibility(connected ? winrt::Microsoft::UI::Xaml::Visibility::Collapsed : winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                                         self->TerminalView().Visibility(connected ? winrt::Microsoft::UI::Xaml::Visibility::Visible : winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                                                     }
                                                                                 });
                                       });
    }

    void ShellAssistanceWindow::DisconnectButton_Click(winrt::Windows::Foundation::IInspectable const&,
                                                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        StopSession();
        StatusText().Text(L"SSH terminal disconnected.");
        LoginPanel().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
        TerminalView().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
    }

    bool ShellAssistanceWindow::ConfirmHostKey(std::wstring_view fingerprint, std::stop_token cancellation)
    {
        if (!m_dispatcher || cancellation.stop_requested()) return false;
        auto accepted = std::make_shared<std::promise<bool>>();
        auto result = accepted->get_future();
        const std::wstring value(fingerprint);
        if (!m_dispatcher.TryEnqueue([weak = get_weak(), value, accepted, cancellation]
                                     {
                                         if (cancellation.stop_requested())
                                         {
                                             try
                                             {
                                                 accepted->set_value(false);
                                             }
                                             catch (...)
                                             {
                                             } return;
                                         }
                                         auto self = weak.get();
                                         if (!self)
                                         {
                                             try
                                             {
                                                 accepted->set_value(false);
                                             }
                                             catch (...)
                                             {
                                             } return;
                                         }
                                         try
                                         {
                                             const std::array arguments{ value };
                                             self->m_hostKeyFingerprintText.Text(winrt::hstring(
                                                 ::Osmium::Core::LocalizationService::Format(L"Shell_VerifyFingerprintFmt", arguments)));
                                             self->m_hostKeyDialog.XamlRoot(self->Root().XamlRoot());
                                             self->m_hostKeyDialog.RequestedTheme(self->Root().ActualTheme());
                                             self->m_hostKeyDialog.ShowAsync().Completed([accepted](auto const& operation, auto const& status)
                                                                                         {
                                                                                             try
                                                                                             {
                                                                                                 accepted->set_value(status == winrt::Windows::Foundation::AsyncStatus::Completed &&
                                                                                                                     operation.GetResults() == winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult::Primary);
                                                                                             }
                                                                                             catch (...)
                                                                                             {
                                                                                                 try
                                                                                                 {
                                                                                                     accepted->set_value(false);
                                                                                                 }
                                                                                                 catch (...)
                                                                                                 {
                                                                                                 }
                                                                                             }
                                                                                         });
                                         }
                                         catch (...)
                                         {
                                             try
                                             {
                                                 accepted->set_value(false);
                                             }
                                             catch (...)
                                             {
                                             }
                                         }
                                     })) return false;

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
        while (result.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready)
        {
            if (cancellation.stop_requested() || std::chrono::steady_clock::now() >= deadline)
            {
                m_dispatcher.TryEnqueue([weak = get_weak()]
                                        {
                                            if (auto self = weak.get()) try
                                            {
                                                self->m_hostKeyDialog.Hide();
                                            }
                                            catch (...)
                                            {
                                            }
                                        });
                return false;
            }
        }
        return result.get() && !cancellation.stop_requested();
    }

    void ShellAssistanceWindow::HandleWebMessage(
        winrt::Microsoft::Web::WebView2::Core::CoreWebView2 const& sender,
        winrt::Microsoft::Web::WebView2::Core::CoreWebView2WebMessageReceivedEventArgs const& args)
    {
        try
        {
            if (args.Source() != L"https://osmium-shell.local/index.html") return;
            const auto raw = args.WebMessageAsJson();
            if (raw.size() > 400000) return;
            const auto message = winrt::Windows::Data::Json::JsonObject::Parse(raw);
            const auto type = message.GetNamedString(L"type", L"");
            if (type == L"ready")
            {
                winrt::Windows::Data::Json::JsonObject localization;
                localization.Insert(L"type", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"localization"));
                localization.Insert(L"title", winrt::Windows::Data::Json::JsonValue::CreateStringValue(Title()));
                localization.Insert(L"label", winrt::Windows::Data::Json::JsonValue::CreateStringValue(
                    winrt::hstring(m_remoteTerminalMode
                                   ? ::Osmium::Core::LocalizationService::GetString(L"Shell_TerminalLabel")
                                   : std::wstring(L"SSH terminal"))));
                localization.Insert(L"language", winrt::Windows::Data::Json::JsonValue::CreateStringValue(
                    winrt::hstring(::Osmium::Core::LocalizationService::ActiveLanguage())));
                sender.PostWebMessageAsJson(localization.Stringify());
                if (m_remoteTerminalMode)
                {
                    m_remoteTerminalReadyTimer.Stop();
                    TerminalView().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                    StartRemoteTerminal();
                }
            }
            else if (type == L"rendered" && m_remoteTerminalState)
            {
                const auto sequence = message.GetNamedNumber(L"sequence", 0);
                if (!std::isfinite(sequence) || sequence < 0 || std::floor(sequence) != sequence ||
                    sequence >= static_cast<double>(std::numeric_limits<std::uint64_t>::max())) return;
                {
                    std::lock_guard lock(m_remoteTerminalState->Mutex);
                    m_remoteTerminalState->RenderedSequence = std::max(
                        m_remoteTerminalState->RenderedSequence, static_cast<std::uint64_t>(sequence));
                }
                m_remoteTerminalState->Changed.notify_all();
            }
            else if (type == L"input" || type == L"binary")
            {
                const auto value = message.GetNamedString(L"text", L"");
                if (m_remoteTerminalMode && value.size() > 4096) return;
                const auto text = winrt::to_string(value);
                std::vector<std::byte> bytes;
                if (type == L"input")
                {
                    bytes.resize(text.size());
                    std::ranges::transform(text, bytes.begin(), [](unsigned char c)
                                           {
                                               return static_cast<std::byte>(c);
                                           });
                }
                else
                {
                    DWORD size{};
                    if (!CryptStringToBinaryA(text.c_str(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64,
                                              nullptr, &size, nullptr, nullptr)) return;
                    std::vector<std::byte> decoded(size);
                    if (!CryptStringToBinaryA(text.c_str(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64,
                                              reinterpret_cast<BYTE*>(decoded.data()), &size, nullptr, nullptr)) return;
                    decoded.resize(size);
                    bytes = std::move(decoded);
                }
                if (m_remoteTerminalMode)
                {
                    if (!bytes.empty()) QueueRemoteTerminalInput({ std::move(bytes), 0, 0, false });
                }
                else if (m_session) m_session->Write(bytes);
            }
            else if (type == L"resize")
            {
                const auto readDimension = [&](wchar_t const* key, std::uint32_t fallback)
                    {
                        const auto value = message.GetNamedNumber(key, fallback);
                        if (!std::isfinite(value) || value < 0 || std::floor(value) != value ||
                            value > static_cast<double>(std::numeric_limits<std::uint32_t>::max()))
                            return fallback;
                        return static_cast<std::uint32_t>(value);
                    };
                const auto columns = readDimension(L"cols", 80);
                const auto rows = readDimension(L"rows", 24);
                if (m_remoteTerminalMode)
                    QueueRemoteTerminalInput({ {}, static_cast<std::uint16_t>(std::clamp(columns, 2u, 1000u)),
                                               static_cast<std::uint16_t>(std::clamp(rows, 2u, 600u)), true });
                else if (m_session) m_session->Resize(columns, rows);
            }
            else if (type == L"copy")
            {
                const auto text = message.GetNamedString(L"text", L"");
                if (!m_remoteTerminalMode || text.size() <= 131072)
                    ::Osmium::Core::ClipboardService::WriteText(text);
            }
            else if (type == L"paste")
            {
                if (m_remoteTerminalMode)
                {
                    if (!m_remoteTerminalState) return;
                    std::lock_guard lock(m_remoteTerminalState->Mutex);
                    if (!m_remoteTerminalState->Connected || m_remoteTerminalState->Stopped) return;
                }
                if (!m_remoteTerminalMode && !m_session) return;
                winrt::Windows::Data::Json::JsonObject response;
                response.Insert(L"type", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"paste"));
                const auto clipboard = ::Osmium::Core::ClipboardService::ReadText().value_or(L"");
                const auto text = m_remoteTerminalMode && clipboard.size() > 131072
                    ? std::wstring{} : clipboard.substr(0, 131072);
                response.Insert(L"text", winrt::Windows::Data::Json::JsonValue::CreateStringValue(winrt::hstring(text)));
                sender.PostWebMessageAsJson(response.Stringify());
            }
        }
        catch (...)
        {
        }
    }

    void ShellAssistanceWindow::StopSession() noexcept
    {
        StopRemoteTerminal();
        m_connectWorker.request_stop();
        if (m_connectWorker.joinable() && m_connectWorker.get_id() != std::this_thread::get_id()) m_connectWorker.join();
        if (m_session) m_session->Stop();
        m_session.reset();
        if (!m_closed)
        {
            ConnectButton().IsEnabled(true); DisconnectButton().IsEnabled(false);
        }
    }
}
