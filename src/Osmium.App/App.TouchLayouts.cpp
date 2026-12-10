module;

#include "XamlWorkaround.h"

module Osmium.App;

import std;
import winrt.Windows.Data.Json;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;
import Osmium.Core.AccountService;
import Osmium.Core.AccountModels;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::implementation
{
    using ::Osmium::Core::AccountApiResult;
    using ::Osmium::Core::LocalizationService;
    using ::Osmium::Core::OsmiumErrorCode;
    using namespace winrt::Windows::Data::Json;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    winrt::fire_and_forget App::LoadTouchLayouts(bool reset, bool next)
    {
        auto lifetime = get_strong();
        if (m_exiting || !m_account || !m_account->IsLoggedIn() || m_account->IsLocked() || m_quickLaunchSigningOut)
        {
            ++m_touchLayoutRequest;
            m_touchLayoutsViewModel.SelectedLayouts(nullptr);
            m_touchLayoutsViewModel.Layouts().Clear();
            m_touchLayoutListOwner.clear();
            m_ownedTouchLayoutPayloads.clear();
            m_touchLayoutRevision.reset();
            m_touchLayoutsViewModel.TouchLayoutStatus(LocalizationService::GetString(L"Layouts_SignInRequired"));
            co_return;
        }

        const auto owner = m_account->UserId();
        auto history = reset ? decltype(m_touchLayoutHistory){} : m_touchLayoutHistory;
        auto cursor = reset ? std::optional<std::wstring>{} : m_touchLayoutCursor;
        if (reset)
        {
            m_touchLayoutsViewModel.SelectedLayouts(nullptr);
            m_touchLayoutsViewModel.Layouts().Clear();
            m_ownedTouchLayoutPayloads.clear();
            m_touchLayoutRevision.reset();
            m_touchLayoutListOwner.clear();
        }
        else if (next)
        {
            if (!m_touchLayoutNext) co_return;
            history.push_back(cursor);
            cursor = m_touchLayoutNext;
        }
        else
        {
            if (history.empty()) co_return;
            cursor = history.back();
            history.pop_back();
        }

        const auto request = ++m_touchLayoutRequest;
        const auto mode = m_touchLayoutsViewModel.TouchLayoutModeIndex();
        auto query = std::wstring(m_touchLayoutsViewModel.TouchLayoutSearch());
        const auto first = query.find_first_not_of(L" \t\r\n");
        query = first == std::wstring::npos ? std::wstring{} :
            query.substr(first, query.find_last_not_of(L" \t\r\n") - first + 1);
        m_touchLayoutsViewModel.TouchLayoutStatus(LocalizationService::GetString(L"Layouts_Loading"));

        const winrt::apartment_context ui;
        co_await winrt::resume_background();
        std::vector<std::pair<std::wstring, std::wstring>> rows;
        std::map<std::wstring, std::wstring, std::less<>> payloads;
        std::optional<std::wstring> nextCursor;
        std::optional<std::int64_t> revision;
        int error = OsmiumErrorCode::InvalidResponse;
        try
        {
            const auto after = cursor ? std::optional<std::wstring_view>(*cursor) : std::nullopt;
            const auto search = mode == 2 && !query.empty() ? std::optional<std::wstring_view>(query) : std::nullopt;
            const auto result = mode == 0 ? m_account->GetTouchLayouts(after) :
                m_account->GetLayoutExchange(mode == 1 ? L"inbox" : L"market", after, search, std::nullopt);
            if (!result.ok) error = result.code;
            else if (result.data && result.data.ValueType() == JsonValueType::Object)
            {
                const auto data = result.data.GetObject();
                const auto nextValue = data.GetNamedValue(mode == 0 ? L"next_cursor" : L"next", nullptr);
                if (nextValue && nextValue.ValueType() == JsonValueType::String)
                {
                    std::wstring continuation(nextValue.GetString());
                    if (!continuation.empty()) nextCursor = std::move(continuation);
                }
                if (mode == 0)
                {
                    const double value = data.GetNamedNumber(L"revision", -1);
                    if (std::isfinite(value) && value >= 0 && value < 9007199254740992.0 && value == std::trunc(value))
                        revision = static_cast<std::int64_t>(value);
                }
                const auto list = data.GetNamedValue(mode == 0 ? L"presets" : L"items", nullptr);
                if (list && list.ValueType() == JsonValueType::Array)
                {
                    for (auto const& value : list.GetArray())
                    {
                        if (value.ValueType() != JsonValueType::Object) continue;
                        const auto item = value.GetObject();
                        const std::wstring id(item.GetNamedString(L"id", L""));
                        if (id.empty()) continue;
                        auto name = std::wstring(item.GetNamedString(L"name", L""));
                        if (mode == 0)
                        {
                            const auto buttons = item.GetNamedValue(L"buttons", nullptr);
                            if (buttons && !item.GetNamedBoolean(L"builtIn", false))
                            {
                                JsonObject editable;
                                editable.Insert(L"id", JsonValue::CreateStringValue(id));
                                editable.Insert(L"name", JsonValue::CreateStringValue(name));
                                editable.Insert(L"buttons", buttons);
                                editable.Insert(L"builtIn", JsonValue::CreateBooleanValue(false));
                                payloads.emplace(id, std::wstring(editable.Stringify()));
                            }
                        }
                        else if (mode == 2)
                        {
                            const auto game = item.GetNamedString(L"game", L"");
                            if (!game.empty()) name += L" · " + std::wstring(game);
                        }
                        rows.emplace_back(id, name.empty() ? id : std::move(name));
                    }
                    error = OsmiumErrorCode::Ok;
                }
            }
        }
        catch (...) { error = OsmiumErrorCode::NetworkError; }

        co_await ui;
        if (m_exiting || request != m_touchLayoutRequest || owner != m_account->UserId() ||
            m_quickLaunchSigningOut || mode != m_touchLayoutsViewModel.TouchLayoutModeIndex()) co_return;
        if (error != OsmiumErrorCode::Ok)
        {
            m_touchLayoutsViewModel.TouchLayoutStatus(AccountError(error, L""));
            co_return;
        }
        m_touchLayoutsViewModel.SelectedLayouts(nullptr);
        m_touchLayoutsViewModel.Layouts().Clear();
        for (auto const& [id, name] : rows)
            m_touchLayoutsViewModel.Layouts().Append(winrt::Osmium::ViewModels::ListEntry{hstring(id), hstring(name)});
        m_touchLayoutCursor = std::move(cursor);
        m_touchLayoutNext = std::move(nextCursor);
        m_touchLayoutHistory = std::move(history);
        m_touchLayoutRevision = revision;
        m_ownedTouchLayoutPayloads = std::move(payloads);
        m_touchLayoutListOwner = owner;
        m_touchLayoutsViewModel.TouchLayoutStatus(rows.empty() ? LocalizationService::GetString(L"Layouts_Empty") : std::wstring{});
    }

    winrt::fire_and_forget App::ImportSelectedTouchLayout()
    {
        auto lifetime = get_strong();
        if (m_exiting || m_touchLayoutMutationBusy || !m_account || !m_account->IsLoggedIn() ||
            m_account->IsLocked() || m_quickLaunchSigningOut || m_touchLayoutListOwner != m_account->UserId()) co_return;
        const int mode = m_touchLayoutsViewModel.TouchLayoutModeIndex();
        if (mode != 1 && mode != 2) co_return;
        const auto item = m_touchLayoutsViewModel.SelectedLayouts();
        if (!item) co_return;
        const std::wstring owner(m_touchLayoutListOwner), id(item.Id());
        m_touchLayoutMutationBusy = true;
        const winrt::apartment_context ui;
        co_await winrt::resume_background();
        AccountApiResult result;
        try { result = m_account->ImportTouchLayout(mode == 1 ? L"inbox" : L"market", id); }
        catch (...) { result.code = OsmiumErrorCode::NetworkError; }
        co_await ui;
        m_touchLayoutMutationBusy = false;
        if (m_exiting || owner != m_account->UserId() || m_quickLaunchSigningOut) co_return;
        if (!result.ok) m_touchLayoutsViewModel.TouchLayoutStatus(AccountError(result.code, L""));
        else
        {
            LoadTouchLayouts(true);
            m_touchLayoutsViewModel.TouchLayoutStatus(LocalizationService::GetString(L"Layouts_Imported"));
        }
    }

    winrt::fire_and_forget App::ChangeSelectedTouchLayout(bool remove)
    {
        auto lifetime = get_strong();
        if (m_exiting || m_touchLayoutMutationBusy || !m_account || !m_account->IsLoggedIn() ||
            m_account->IsLocked() || m_quickLaunchSigningOut || m_touchLayoutsViewModel.TouchLayoutModeIndex() != 0 || m_touchLayoutListOwner != m_account->UserId()) co_return;
        const auto item = m_touchLayoutsViewModel.SelectedLayouts();
        if (!item || !m_touchLayoutRevision) co_return;
        const std::wstring owner(m_touchLayoutListOwner), id(item.Id());
        const auto revision = *m_touchLayoutRevision;
        const auto found = m_ownedTouchLayoutPayloads.find(id);
        if (found == m_ownedTouchLayoutPayloads.end())
        {
            m_touchLayoutsViewModel.TouchLayoutStatus(LocalizationService::GetString(L"Layouts_ReadOnly"));
            co_return;
        }
        auto payload = found->second;
        const winrt::apartment_context ui;
        m_touchLayoutMutationBusy = true;
        struct ClearBusy
        {
            bool& busy;
            ~ClearBusy() { busy = false; }
        } clearBusy{m_touchLayoutMutationBusy};
        try
        {
            const auto root = m_window.XamlRoot();
            if (!root) co_return;
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.RequestedTheme(m_window.Content().as<FrameworkElement>().ActualTheme());
            dialog.Title(box_value(hstring(LocalizationService::GetString(remove ? L"Layouts_Delete" : L"Layouts_Rename"))));
            dialog.PrimaryButtonText(LocalizationService::GetString(remove ? L"Layouts_Delete" : L"Acc_SaveBtn"));
            dialog.CloseButtonText(LocalizationService::GetString(L"Assist_CancelBtn"));
            dialog.DefaultButton(remove ? ContentDialogButton::Close : ContentDialogButton::Primary);
            if (remove)
            {
                dialog.Content(box_value(hstring(LocalizationService::GetString(L"Layouts_DeletePrompt"))));
                dialog.ContentTemplate(Application::Current().Resources().Lookup(
                    box_value(L"OsmiumDialogMessageTemplate")).as<DataTemplate>());
            }
            else
            {
                m_touchLayoutsViewModel.TouchLayoutName(item.DisplayText());
                dialog.Content(m_touchLayoutsViewModel);
                dialog.ContentTemplate(Application::Current().Resources().Lookup(
                    box_value(L"TouchLayoutRenameDialogTemplate")).as<DataTemplate>());
            }
            if (co_await dialog.ShowAsync() != ContentDialogResult::Primary || m_exiting ||
                owner != m_account->UserId() || m_quickLaunchSigningOut) co_return;

            if (!remove)
            {
                auto title = std::wstring(m_touchLayoutsViewModel.TouchLayoutName());
                const auto first = title.find_first_not_of(L" \t\r\n");
                if (first == std::wstring::npos) co_return;
                title = title.substr(first, title.find_last_not_of(L" \t\r\n") - first + 1);
                auto layout = JsonObject::Parse(payload);
                layout.Insert(L"name", JsonValue::CreateStringValue(title));
                payload = std::wstring(layout.Stringify());
            }

            co_await winrt::resume_background();
            AccountApiResult result;
            try
            {
                if (remove) result = m_account->ChangeTouchLayout(revision, std::nullopt, std::wstring_view(id));
                else result = m_account->ChangeTouchLayout(revision, JsonObject::Parse(payload), std::nullopt);
            }
            catch (...) { result.code = OsmiumErrorCode::NetworkError; }
            co_await ui;
            if (m_exiting || owner != m_account->UserId() || m_quickLaunchSigningOut) co_return;
            if (result.ok) LoadTouchLayouts(true);
            else if (result.httpStatusCode == 409)
                m_touchLayoutsViewModel.TouchLayoutStatus(LocalizationService::GetString(L"Layouts_Conflict"));
            else m_touchLayoutsViewModel.TouchLayoutStatus(AccountError(result.code, L""));
        }
        catch (...)
        {
            if (!m_exiting) m_touchLayoutsViewModel.TouchLayoutStatus(AccountError(OsmiumErrorCode::NetworkError, L""));
        }
    }
}
