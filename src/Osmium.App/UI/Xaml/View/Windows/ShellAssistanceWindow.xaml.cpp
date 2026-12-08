#include "XamlWorkaround.h"
#include <windows.h>
#include <wincrypt.h>
#include <shlobj.h>
#include "UI/Xaml/View/Windows/ShellAssistanceWindow.xaml.h"
#include "Generated Files/UI/Xaml/View/Windows/ShellAssistanceWindow.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Windows/ShellAssistanceWindow.g.cpp")
#include "UI/Xaml/View/Windows/ShellAssistanceWindow.g.cpp"
#endif

import winrt_base;
import winrt.Windows.Data.Json;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.Web.WebView2.Core;
import Osmium.Core.SshTerminalSession;
import Osmium.Core.ClipboardService;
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
        InitializeComponent();
        Title(L"Secure shell");
        dispatcher_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        hostKeyDialog_ = winrt::Microsoft::UI::Xaml::Controls::ContentDialog{};
        hostKeyDialog_.Title(winrt::box_value(L"Verify SSH host key"));
        hostKeyDialog_.PrimaryButtonText(L"Trust and connect");
        hostKeyDialog_.CloseButtonText(L"Cancel");
        hostKeyFingerprintText_ = winrt::Microsoft::UI::Xaml::Controls::TextBlock{};
        hostKeyFingerprintText_.TextWrapping(winrt::Microsoft::UI::Xaml::TextWrapping::Wrap);
        hostKeyDialog_.Content(hostKeyFingerprintText_);
        TerminalView().EnsureCoreWebView2Async().Completed([weak = get_weak()](auto const& action, auto const& status)
                                                           {
                                                               if (status != winrt::Windows::Foundation::AsyncStatus::Completed) return;
                                                               try
                                                               {
                                                                   action.GetResults();
                                                               }
                                                               catch (...)
                                                               {
                                                                   return;
                                                               }
                                                               if (auto self = weak.get()) self->InitializeTerminal();
                                                           });
        Closed([weak = get_weak()](auto&&, auto&&)
               {
                   if (auto self = weak.get())
                   {
                       self->closed_ = true; self->StopSession();
                   }
               });
    }

    ShellAssistanceWindow::~ShellAssistanceWindow()
    {
        StopSession();
    }

    void ShellAssistanceWindow::SetTunnel(std::int32_t localPort, winrt::hstring const& deviceId)
    {
        localPort_ = localPort;
        deviceId_ = ::Osmium::Core::ShellCredentialStore::DeviceId(deviceId);
        DeviceText().Text(L"SSH tunnel to " + std::wstring(deviceId) + L" on localhost:" + std::to_wstring(localPort));
        try
        {
            if (!CredentialStore().Read(deviceId_).empty()) StatusText().Text(L"Saved credentials are available to unlock.");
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
            const auto envelope = CredentialStore().Read(deviceId_);
            if (envelope.empty())
            {
                StatusText().Text(L"No saved credential exists for this device."); return;
            }
            const auto credential = CredentialStore().Decrypt(deviceId_, master, envelope);
            UsernameBox().Text(credential.username);
            PrivateKeyBox().Text(credential.privateKey);
            trustedHostFingerprint_ = credential.hostKey;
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
            credential.hostKey = trustedHostFingerprint_;
            credential.secret = credential.privateKey.empty() ? std::wstring(PasswordBox().Password()) :
                std::wstring(PrivateKeyPassphraseBox().Password());
            const auto store = CredentialStore();
            store.Write(deviceId_, store.Encrypt(deviceId_, master, credential));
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
            CredentialStore().Delete(deviceId_); StatusText().Text(L"Saved credentials deleted.");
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
    }

    void ShellAssistanceWindow::ConnectButton_Click(winrt::Windows::Foundation::IInspectable const&,
                                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (localPort_ <= 0)
        {
            StatusText().Text(L"The SSH tunnel is not active."); return;
        }
        StopSession();
        auto session = std::make_shared<::Osmium::Core::SshTerminalSession>();
        session_ = session;
        ConnectButton().IsEnabled(false);
        DisconnectButton().IsEnabled(true);
        StatusText().Text(L"Connecting to the SSH server…");
        const auto dispatcher = dispatcher_;
        const auto username = std::wstring(UsernameBox().Text());
        const auto password = std::wstring(PasswordBox().Password());
        const auto privateKey = std::wstring(PrivateKeyBox().Text());
        const auto passphrase = std::wstring(PrivateKeyPassphraseBox().Password());
        const auto trustedFingerprint = trustedHostFingerprint_;
        const auto port = static_cast<std::uint16_t>(localPort_);
        connectWorker_ = std::jthread([weak = get_weak(), dispatcher, session, username, password, privateKey, passphrase, trustedFingerprint, port](std::stop_token stop)
                                      {
                                          const auto output = [weak, dispatcher](std::span<std::byte const> bytes)
                                              {
                                                  if (bytes.empty()) return;
                                                  DWORD length{};
                                                  if (!CryptBinaryToStringA(reinterpret_cast<BYTE const*>(bytes.data()), static_cast<DWORD>(bytes.size()),
                                                                            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &length)) return;
                                                  std::string encoded(length, '\0');
                                                  if (!CryptBinaryToStringA(reinterpret_cast<BYTE const*>(bytes.data()), static_cast<DWORD>(bytes.size()),
                                                                            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded.data(), &length)) return;
                                                  if (length && encoded[length - 1] == '\0') encoded.resize(length - 1);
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
                                                                                        if (connected && !fingerprint.empty()) self->trustedHostFingerprint_ = fingerprint;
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
        if (!dispatcher_ || cancellation.stop_requested()) return false;
        auto accepted = std::make_shared<std::promise<bool>>();
        auto result = accepted->get_future();
        const std::wstring value(fingerprint);
        if (!dispatcher_.TryEnqueue([weak = get_weak(), value, accepted, cancellation]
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
                                            self->hostKeyFingerprintText_.Text(L"Server fingerprint: " + value);
                                            self->hostKeyDialog_.XamlRoot(self->Content().as<winrt::Microsoft::UI::Xaml::FrameworkElement>().XamlRoot());
                                            self->hostKeyDialog_.ShowAsync().Completed([accepted](auto const& operation, auto const& status)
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
                dispatcher_.TryEnqueue([weak = get_weak()]
                                       {
                                           if (auto self = weak.get()) try
                                           {
                                               self->hostKeyDialog_.Hide();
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
            const auto message = winrt::Windows::Data::Json::JsonObject::Parse(args.WebMessageAsJson());
            const auto type = message.GetNamedString(L"type", L"");
            if (type == L"ready")
            {
                winrt::Windows::Data::Json::JsonObject localization;
                localization.Insert(L"type", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"localization"));
                localization.Insert(L"title", winrt::Windows::Data::Json::JsonValue::CreateStringValue(Title()));
                localization.Insert(L"label", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"SSH terminal"));
                localization.Insert(L"language", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"en"));
                sender.PostWebMessageAsJson(localization.Stringify());
            }
            else if (type == L"input" || type == L"binary")
            {
                const auto text = winrt::to_string(message.GetNamedString(L"text", L""));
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
                if (session_) session_->Write(bytes);
            }
            else if (type == L"resize" && session_)
            {
                session_->Resize(static_cast<std::uint32_t>(message.GetNamedNumber(L"cols", 80)),
                                 static_cast<std::uint32_t>(message.GetNamedNumber(L"rows", 24)));
            }
            else if (type == L"copy")
            {
                ::Osmium::Core::ClipboardService::WriteText(message.GetNamedString(L"text", L""));
            }
            else if (type == L"paste")
            {
                winrt::Windows::Data::Json::JsonObject response;
                response.Insert(L"type", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"paste"));
                const auto text = ::Osmium::Core::ClipboardService::ReadText().value_or(L"");
                response.Insert(L"text", winrt::Windows::Data::Json::JsonValue::CreateStringValue(text.substr(0, 131072)));
                sender.PostWebMessageAsJson(response.Stringify());
            }
        }
        catch (...)
        {
        }
    }

    void ShellAssistanceWindow::StopSession() noexcept
    {
        connectWorker_.request_stop();
        if (connectWorker_.joinable() && connectWorker_.get_id() != std::this_thread::get_id()) connectWorker_.join();
        if (session_) session_->Stop();
        session_.reset();
        if (!closed_)
        {
            ConnectButton().IsEnabled(true); DisconnectButton().IsEnabled(false);
        }
    }
}
