#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/ShellAssistanceWindow.xaml.h"

import std;
import winrt_base;
import winrt.Windows.Data.Json;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.Web.WebView2.Core;
import Osmium.Core.LocalizationService;
import Osmium.Core.PortMappingBridge;
import Osmium.Core.PortMappingMessages;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    void ShellAssistanceWindow::QueueRemoteTerminalInput(RemoteTerminalInput input)
    {
        const auto state = m_remoteTerminalState;
        if (!state) return;
        bool overflow{};
        {
            std::lock_guard lock(state->Mutex);
            if (state->Stopped) return;
            if (input.Resize)
            {
                state->Columns = input.Columns;
                state->Rows = input.Rows;
            }
            if (!state->Connected) return;
            if (state->Input.size() >= 64) overflow = true;
            else state->Input.push_back(std::move(input));
        }
        state->Changed.notify_all();
        if (overflow) EndRemoteTerminal();
    }

    void ShellAssistanceWindow::StartRemoteTerminal()
    {
        const auto state = m_remoteTerminalState;
        const auto bridge = m_remoteTerminalBridge;
        if (!m_remoteTerminalMode || m_remoteTerminalStarted || m_closed || !state || !bridge) return;
        m_remoteTerminalStarted = true;
        const auto dispatcher = m_dispatcher;
        const auto weak = get_weak();

        try
        {
            m_remoteTerminalInputWorker = std::jthread([state, bridge, dispatcher, weak](std::stop_token stop)
                                                       {
                                                           try
                                                           {
                                                               std::unique_lock lock(state->Mutex);
                                                               while (!stop.stop_requested())
                                                               {
                                                                   state->Changed.wait(lock, stop, [&]
                                                                                       {
                                                                                           return state->Stopped || (state->Connected && !state->Input.empty());
                                                                                       });
                                                                   if (stop.stop_requested() || state->Stopped) return;
                                                                   auto input = std::move(state->Input.front());
                                                                   state->Input.pop_front();
                                                                   lock.unlock();

                                                                   const bool sent = input.Resize
                                                                       ? bridge->ResizeTerminal(input.Columns, input.Rows)
                                                                       : bridge->WriteTerminalInput(input.Bytes);
                                                                   if (!sent)
                                                                   {
                                                                       {
                                                                           std::lock_guard stateLock(state->Mutex);
                                                                           state->Stopped = true;
                                                                           state->Connected = false;
                                                                           state->Input.clear();
                                                                       }
                                                                       state->Changed.notify_all();
                                                                       bridge->CloseTerminal();
                                                                       if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                                             {
                                                                                                                 if (auto self = weak.get()) self->EndRemoteTerminal();
                                                                                                             });
                                                                       return;
                                                                   }
                                                                   lock.lock();
                                                               }
                                                           }
                                                           catch (...)
                                                           {
                                                               {
                                                                   std::lock_guard lock(state->Mutex);
                                                                   state->Stopped = true;
                                                                   state->Connected = false;
                                                                   state->Input.clear();
                                                               }
                                                               state->Changed.notify_all();
                                                               bridge->CloseTerminal();
                                                               if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                                     {
                                                                                                         if (auto self = weak.get()) self->EndRemoteTerminal();
                                                                                                     });
                                                           }
                                                       });
            m_remoteTerminalOpenWorker = std::jthread([state, bridge, dispatcher, weak](std::stop_token stop)
                                                      {
                                                          try
                                                          {
                                                              const auto error = bridge->OpenTerminal(stop);
                                                              if (error != ::Osmium::Core::PortMappingError::None)
                                                              {
                                                                  {
                                                                      std::lock_guard lock(state->Mutex);
                                                                      state->Stopped = true;
                                                                      state->Connected = false;
                                                                  }
                                                                  state->Changed.notify_all();
                                                                  if (!stop.stop_requested() && dispatcher) dispatcher.TryEnqueue([weak, error]
                                                                                                                                  {
                                                                                                                                      if (auto self = weak.get()) self->FailRemoteTerminal(error);
                                                                                                                                  });
                                                                  return;
                                                              }

                                                              bool cancelled{};
                                                              {
                                                                  std::lock_guard lock(state->Mutex);
                                                                  cancelled = state->Stopped || stop.stop_requested();
                                                                  if (!cancelled)
                                                                  {
                                                                      state->Connected = true;
                                                                      state->Input.push_back({ {}, state->Columns, state->Rows, true });
                                                                  }
                                                                  else state->Stopped = true;
                                                              }
                                                              state->Changed.notify_all();
                                                              if (cancelled)
                                                              {
                                                                  bridge->CloseTerminal();
                                                                  return;
                                                              }

                                                              if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                                    {
                                                                                                        if (auto self = weak.get(); self && !self->m_closed)
                                                                                                        {
                                                                                                            const std::array arguments{ self->m_remoteTerminalDeviceName };
                                                                                                            self->RemoteTerminalStatus().Text(winrt::hstring(::Osmium::Core::LocalizationService::Format(
                                                                                                                L"Shell_ConnectedFmt", arguments)));
                                                                                                        }
                                                                                                    });

                                                              while (!stop.stop_requested())
                                                              {
                                                                  std::vector<std::byte> output;
                                                                  if (!bridge->ReadTerminalOutput(output, stop)) break;
                                                                  const auto encoded = ShellAssistanceWindow::EncodeTerminalOutput(output);
                                                                  if (encoded.empty()) break;

                                                                  std::uint64_t sequence{};
                                                                  {
                                                                      std::lock_guard lock(state->Mutex);
                                                                      if (state->Stopped) break;
                                                                      sequence = ++state->NextSequence;
                                                                  }
                                                                  if (!dispatcher || !dispatcher.TryEnqueue([weak, encoded, sequence]
                                                                                                            {
                                                                                                                if (auto self = weak.get(); self && !self->m_closed)
                                                                                                                {
                                                                                                                    const auto core = self->TerminalView().CoreWebView2();
                                                                                                                    if (!core) return;
                                                                                                                    winrt::Windows::Data::Json::JsonObject message;
                                                                                                                    message.Insert(L"type", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"output"));
                                                                                                                    message.Insert(L"text", winrt::Windows::Data::Json::JsonValue::CreateStringValue(winrt::to_hstring(encoded)));
                                                                                                                    message.Insert(L"sequence", winrt::Windows::Data::Json::JsonValue::CreateNumberValue(static_cast<double>(sequence)));
                                                                                                                    core.PostWebMessageAsJson(message.Stringify());
                                                                                                                }
                                                                                                            })) break;

                                                                  std::unique_lock lock(state->Mutex);
                                                                  const bool rendered = state->Changed.wait_for(lock, stop, std::chrono::seconds(15), [&]
                                                                                                                {
                                                                                                                    return state->Stopped || state->RenderedSequence >= sequence;
                                                                                                                });
                                                                  if (!rendered || stop.stop_requested() || state->Stopped) break;
                                                              }

                                                              {
                                                                  std::lock_guard lock(state->Mutex);
                                                                  state->Connected = false;
                                                                  state->Stopped = true;
                                                                  state->Input.clear();
                                                              }
                                                              state->Changed.notify_all();
                                                              bridge->CloseTerminal();
                                                              if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                                    {
                                                                                                        if (auto self = weak.get()) self->EndRemoteTerminal();
                                                                                                    });
                                                          }
                                                          catch (...)
                                                          {
                                                              {
                                                                  std::lock_guard lock(state->Mutex);
                                                                  state->Connected = false;
                                                                  state->Stopped = true;
                                                                  state->Input.clear();
                                                              }
                                                              state->Changed.notify_all();
                                                              bridge->CloseTerminal();
                                                              if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                                    {
                                                                                                        if (auto self = weak.get()) self->EndRemoteTerminal();
                                                                                                    });
                                                          }
                                                      });
        }
        catch (...)
        {
            FailRemoteTerminal(::Osmium::Core::PortMappingError::ShellUnavailable);
        }
    }

    void ShellAssistanceWindow::StopRemoteTerminal() noexcept
    {
        try
        {
            if (m_remoteTerminalReadyTimer) m_remoteTerminalReadyTimer.Stop();
        }
        catch (...)
        {
        }
        const auto state = m_remoteTerminalState;
        if (state)
        {
            {
                std::lock_guard lock(state->Mutex);
                state->Stopped = true;
                state->Connected = false;
                state->Input.clear();
            }
            state->Changed.notify_all();
        }
        m_remoteTerminalOpenWorker.request_stop();
        m_remoteTerminalInputWorker.request_stop();
        if (m_remoteTerminalBridge) m_remoteTerminalBridge->CloseTerminal();
        try
        {
            if (m_remoteTerminalOpenWorker.joinable() && m_remoteTerminalOpenWorker.get_id() != std::this_thread::get_id())
                m_remoteTerminalOpenWorker.join();
            if (m_remoteTerminalInputWorker.joinable() && m_remoteTerminalInputWorker.get_id() != std::this_thread::get_id())
                m_remoteTerminalInputWorker.join();
        }
        catch (...)
        {
        }
    }

    void ShellAssistanceWindow::EndRemoteTerminal()
    {
        StopRemoteTerminal();
        if (m_closed) return;
        RemoteTerminalStatus().Text(winrt::hstring(::Osmium::Core::LocalizationService::GetString(L"Shell_Disconnected")));
        if (const auto core = TerminalView().CoreWebView2())
        {
            winrt::Windows::Data::Json::JsonObject message;
            message.Insert(L"type", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"stop"));
            core.PostWebMessageAsJson(message.Stringify());
        }
    }

    void ShellAssistanceWindow::FailRemoteTerminal(::Osmium::Core::PortMappingError error)
    {
        StopRemoteTerminal();
        if (m_closed) return;
        TerminalView().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
        RemoteTerminalStatus().Text(winrt::hstring(::Osmium::Core::PortMappingErrorMessage(error)));
    }
}
