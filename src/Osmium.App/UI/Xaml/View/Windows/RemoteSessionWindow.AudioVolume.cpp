#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/RemoteSessionWindow.xaml.h"

import std;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.NativeEngineApi;
import Osmium.Core.SettingsService;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    namespace Core = ::Osmium::Core;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using namespace Microsoft::UI::Xaml::Controls::Primitives;

    void RemoteSessionWindow::ApplyVolume()
    {
        if (!m_session || !m_started) return;
        // This is local playback gain; changing it never changes host capture or the remote microphone.
        // 这是本机播放增益，不会改变被控端采集或远端麦克风。
        const float gain = m_bossKeyHidden ? 0.0f : static_cast<float>(m_viewModel.Volume() / 100.0);
        try
        {
            m_session->Invoke<decltype(&Osmium_ClientSetOutputVolume)>("Osmium_ClientSetOutputVolume", gain);
        }
        catch (winrt::hresult_error const& error)
        {
            OutputDebugStringW(L"Could not apply the remote audio output volume: ");
            OutputDebugStringW(error.message().c_str());
            OutputDebugStringW(L"\r\n");
        }
        catch (...)
        {
            OutputDebugStringW(L"Could not apply the remote audio output volume.\r\n");
        }
    }

    void RemoteSessionWindow::SaveOutputVolumePreference() noexcept
    {
        try
        {
            Core::SettingsService service(Core::ExecutableDirectory());
            auto settings = service.ReadSettings();
            const int percent = std::clamp(static_cast<int>(std::nearbyint(m_viewModel.Volume())), 0, 100);
            if (settings.ClientOutputVolume == percent) return;
            settings.ClientOutputVolume = percent;
            service.SaveSettings(settings);
        }
        catch (std::exception const& error)
        {
            OutputDebugStringW(L"Could not save the remote audio output volume: ");
            OutputDebugStringA(error.what());
            OutputDebugStringW(L"\r\n");
        }
        catch (...)
        {
            OutputDebugStringW(L"Could not save the remote audio output volume.\r\n");
        }
    }

    void RemoteSessionWindow::SetBossKeyHidden(bool hidden)
    {
        if (m_bossKeyHidden == hidden) return;
        m_bossKeyHidden = hidden;
        if (hidden)
        {
            ReleaseInput();
            ReleaseMouseCapture();
        }
        ApplyVolume();
        SyncKeyboardCapture();
    }

    void RemoteSessionWindow::Volume_Changed(IInspectable const&, RangeBaseValueChangedEventArgs const& args)
    {
        if (m_closed) return;
        const int percent = std::clamp(static_cast<int>(std::nearbyint(args.NewValue())), 0, 100);
        m_viewModel.Volume(percent);
        if (percent > 0) m_previousVolume = percent;
        m_viewModel.Muted(percent == 0);
        SaveOutputVolumePreference();
        ApplyVolume();
    }

    void RemoteSessionWindow::Mute_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const bool muted = sender.as<ToggleMenuFlyoutItem>().IsChecked();
        if (muted && m_viewModel.Volume() > 0)
            m_previousVolume = static_cast<int>(std::nearbyint(m_viewModel.Volume()));
        m_viewModel.Volume(muted ? 0 : (m_previousVolume > 0 ? m_previousVolume : 100));
        m_viewModel.Muted(muted);
        SaveOutputVolumePreference();
        ApplyVolume();
    }

    void RemoteSessionWindow::ApplyVirtualAudio()
    {
        if (!m_session || !m_started || m_closed) return;
        m_session->Invoke<decltype(&Osmium_ClientSetVirtualAudio)>("Osmium_ClientSetVirtualAudio",
                                                                   m_profile.enableVirtualSpeaker ? 1 : 0, m_profile.enableVirtualMic ? 1 : 0,
                                                                   m_profile.localMicDeviceId.empty() ? nullptr : m_profile.localMicDeviceId.c_str());
    }

    void RemoteSessionWindow::RefreshLocalMicMenu()
    {
        auto menu = LocalMicMenu();
        menu.Text(Core::LocalizationService::GetString(L"Session_LocalMicHeader"));
        menu.Items().Clear();

        auto const* engine = Core::Engine::Current();
        const auto devices = engine ? engine->EnumerateMicrophones() : std::vector<OsmiumAudioDeviceInfo>{};
        if (devices.empty())
        {
            MenuFlyoutItem unavailable;
            unavailable.Text(Core::LocalizationService::GetString(L"Session_NoLocalMic"));
            unavailable.IsEnabled(false);
            menu.Items().Append(unavailable);
            VirtualMicItem().IsEnabled(false);
            return;
        }

        VirtualMicItem().IsEnabled(true);
        const auto deviceId = [](OsmiumAudioDeviceInfo const& device)
            {
                return std::string(device.id, std::find(std::begin(device.id), std::end(device.id), '\0'));
            };
        auto selected = std::ranges::find_if(devices, [&](auto const& device)
                                             {
                                                 return deviceId(device) == m_profile.localMicDeviceId;
                                             });
        if (selected == devices.end())
            selected = std::ranges::find_if(devices, [](auto const& device)
                                            {
                                                return device.isDefault != 0;
                                            });
        if (selected == devices.end()) selected = devices.begin();
        const auto selectedId = deviceId(*selected);
        const bool changed = m_profile.localMicDeviceId != selectedId;
        m_profile.localMicDeviceId = selectedId;

        for (auto const& device : devices)
        {
            const auto id = deviceId(device);
            const auto name = to_hstring(std::string_view(device.name, std::find(std::begin(device.name), std::end(device.name), '\0')));
            RadioMenuFlyoutItem item;
            if (device.isDefault)
            {
                const std::array arguments{ std::wstring(name) };
                item.Text(Core::LocalizationService::Format(L"Session_MicDefaultFmt", arguments));
            }
            else
            {
                item.Text(name);
            }
            item.GroupName(L"LocalMicGroup");
            item.Tag(box_value(to_hstring(id)));
            item.IsChecked(id == selectedId);
            item.Click([weak = get_weak()](IInspectable const& sender, RoutedEventArgs const&)
                       {
                           if (auto self = weak.get(); self && self->m_session && !self->m_closed)
                           {
                               self->m_profile.localMicDeviceId = to_string(unbox_value<hstring>(sender.as<RadioMenuFlyoutItem>().Tag()));
                               self->SaveProfile(true);
                               if (self->m_profile.enableVirtualMic) self->ApplyVirtualAudio();
                           }
                       });
            menu.Items().Append(item);
        }

        if (changed && m_menuOpen && m_profile.enableVirtualMic) ApplyVirtualAudio();
    }

    void RemoteSessionWindow::VirtualAudio_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_session || !m_started || m_closed) return;
        m_profile.enableVirtualSpeaker = VirtualSpeakerItem().IsChecked();
        m_profile.enableVirtualMic = VirtualMicItem().IsChecked();
        SaveProfile();
        ApplyVirtualAudio();
    }
}
