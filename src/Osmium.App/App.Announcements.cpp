module;

#include "XamlWorkaround.h"

module Osmium.App;

import winrt.Windows.Data.Json;
import Osmium.Core.AnnouncementService;
import Osmium.Core.Engine;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.ServerAnnouncement;
import Osmium.Core.SettingsService;
import Osmium.Core.OsmiumSettings;
import Osmium.UI.Xaml.Services.WindowThemeService;

namespace winrt::Osmium::implementation
{
    void App::QueueAnnouncements(std::vector<::Osmium::Core::ServerAnnouncement> announcements)
    {
        if (m_exiting) return;
        const auto& dismissed = m_settingsModel.DismissedAnnouncementIds;
        for (auto& announcement : announcements)
        {
            if (announcement.id.empty() || announcement.title.empty()) continue;
            if (std::ranges::find(dismissed, announcement.id) == dismissed.end() &&
                m_queuedAnnouncementIds.insert(announcement.id).second)
                m_pendingAnnouncements.push_back(std::move(announcement));
        }
        ShowNextAnnouncement();
    }

    void App::HandleAnnouncementMessage(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (message.GetNamedString(L"type", L"") != L"announcement_push" || !message.HasKey(L"announcements") ||
            message.GetNamedValue(L"announcements").ValueType() != winrt::Windows::Data::Json::JsonValueType::Array) return;
        std::vector<::Osmium::Core::ServerAnnouncement> announcements;
        for (auto const& value : message.GetNamedArray(L"announcements"))
            if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                announcements.push_back(::Osmium::Core::ServerAnnouncement::FromJson(value.GetObject()));
        QueueAnnouncements(std::move(announcements));
    }

    void App::ShowNextAnnouncement()
    {
        if (m_exiting || m_announcementWindow || m_pendingAnnouncements.empty() ||
            (m_remoteSessions && m_remoteSessions->HasActiveSessions())) return;
        auto announcement = std::move(m_pendingAnnouncements.front());
        m_pendingAnnouncements.pop_front();
        using winrt::Osmium::UI::Xaml::View::Windows::ServerAnnouncementWindow;
        try
        {
            m_announcementWindow = ServerAnnouncementWindow{};
            const auto theme = ::Osmium::UI::Xaml::Services::WindowThemeService::ResolveTheme(m_settingsModel.UiTheme);
            m_announcementWindow.Configure(announcement.title, announcement.content, announcement.important, announcement.closeDelaySec, theme);
            ApplyThemeToWindow(m_announcementWindow);
            m_announcementWindow.Closed([weak = get_weak(), id = announcement.id](auto const& sender, auto const&)
            {
                const auto app = weak.get();
                const auto closed = sender.template try_as<ServerAnnouncementWindow>();
                if (!app || !closed || app->m_announcementWindow != closed) return;
                app->m_announcementWindow = nullptr;
                app->m_queuedAnnouncementIds.erase(id);
                if (app->m_exiting || !closed.CompletedByUser()) return;
                auto& dismissed = app->m_settingsModel.DismissedAnnouncementIds;
                dismissed.push_back(id);
                if (dismissed.size() > 100) dismissed.erase(dismissed.begin(), dismissed.end() - 100);
                try
                {
                    const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
                    settings.SaveSettings(app->m_settingsModel);
                }
                catch (...)
                {
                    OutputDebugStringW(L"Osmium could not save the dismissed announcement.\r\n");
                }
            });
            m_announcementWindow.Activate();
        }
        catch (...)
        {
            CloseAnnouncementWindow();
            m_queuedAnnouncementIds.erase(announcement.id);
            OutputDebugStringW(L"Osmium could not show the server announcement.\r\n");
        }
    }

    void App::CloseAnnouncementWindow() noexcept
    {
        const auto window = std::exchange(m_announcementWindow, nullptr);
        if (!window) return;
        try
        {
            window.ForceClose();
        }
        catch (...)
        {
        }
    }

    winrt::fire_and_forget App::FetchStartupAnnouncements()
    {
        const auto dispatcher = m_window.DispatcherQueue();
        const auto weak = get_weak();
        co_await winrt::resume_background();

        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            auto announcements = ::Osmium::Core::AnnouncementService::FetchActive(settings);
            dispatcher.TryEnqueue([weak, announcements = std::move(announcements)]() mutable
            {
                if (auto app = weak.get()) app->QueueAnnouncements(std::move(announcements));
            });
        }
        catch (...)
        {
            OutputDebugStringW(L"Osmium could not fetch the server announcements.\r\n");
        }
    }
}
