#include "XamlWorkaround.h"
#include "ViewModels/QuickLaunchViewModel.h"
import Osmium.Core.LocalizationService;
#if __has_include("ViewModels/QuickLaunchViewModel.g.cpp")
#include "ViewModels/QuickLaunchViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void QuickLaunchViewModel::Notify(hstring const& name) { m_propertyChanged(*this, PropertyChangedEventArgs{name}); }
    void QuickLaunchViewModel::TargetDeviceId(hstring const& value)
    {
        if (m_targetDeviceId == value) return;
        m_targetDeviceId = value;
        SelectedEntry(nullptr);
        m_browserEntries.Clear();
        Path(L"");
        ParentPath(L"");
        Notify(L"TargetDeviceId");
    }

    void QuickLaunchViewModel::Path(hstring const& value)
    {
        if (m_path == value) return;
        m_path = value;
        Notify(L"Path");
    }

    void QuickLaunchViewModel::ParentPath(hstring const& value)
    {
        if (m_parentPath == value) return;
        m_parentPath = value;
        Notify(L"ParentPath");
    }

    void QuickLaunchViewModel::AppName(hstring const& value)
    {
        if (m_appName == value) return;
        m_appName = value;
        Notify(L"AppName");
    }

    void QuickLaunchViewModel::Status(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void QuickLaunchViewModel::SavedStatus(hstring const& value)
    {
        if (m_savedStatus == value) return;
        m_savedStatus = value;
        Notify(L"SavedStatus");
    }

    void QuickLaunchViewModel::ValidatedIconData(hstring const& value)
    {
        if (m_validatedIconData == value) return;
        m_validatedIconData = value;
        ValidatedIconSource(nullptr);
        Notify(L"ValidatedIconData");
    }

    void QuickLaunchViewModel::ValidatedIconSource(Microsoft::UI::Xaml::Media::ImageSource const& value)
    {
        if (m_validatedIconSource == value) return;
        m_validatedIconSource = value;
        Notify(L"ValidatedIconSource");
    }

    void QuickLaunchViewModel::IsAddWizardOpen(bool value)
    {
        if (std::exchange(m_isAddWizardOpen, value) == value) return;
        // Reset the wizard stage before notifying the page so its first render starts at host selection.
        // 首次打开先归位到主机选择阶段，再通知页面播放整张向导卡片的进入动画。
        if (value) WizardStep(0);
        Notify(L"IsAddWizardOpen");
        Notify(L"IsMainPageVisible");
        Notify(L"CanOpenWizard");
        Notify(L"CanCloseWizard");
        // Closing delegates cancellation and validation cleanup to App through the existing action event.
        // 关闭仍交由 App 的既有事件处理，以便取消操作并清理验证状态。
        if (!value) m_actionRequested(*this, box_value(L"CloseWizard"));
    }

    void QuickLaunchViewModel::WizardStep(int32_t value)
    {
        // Keep the UI state in the valid host → browse → review range.
        value = std::clamp(value, 0, 2);
        if (std::exchange(m_wizardStep, value) == value) return;
        Notify(L"WizardStep");
        Notify(L"IsHostPickerStep");
        Notify(L"IsBrowseStep");
        Notify(L"IsConfirmStep");
    }

    void QuickLaunchViewModel::IsBusy(bool value)
    {
        if (m_isBusy == value) return;
        m_isBusy = value;
        Notify(L"IsBusy");
        Notify(L"IsWorking");
        Notify(L"CanEdit");
        Notify(L"CanUseSavedApps");
        Notify(L"CanUseSelectedApp");
        Notify(L"CanUseSelectedHost");
        Notify(L"CanOpenWizard");
        Notify(L"CanCloseWizard");
    }

    void QuickLaunchViewModel::IsSaving(bool value)
    {
        if (m_isSaving == value) return;
        // Add-app uses an account HTTP request, so it must block editing without enabling the signaling cancel action.
        // 添加程序使用账户 HTTP 请求；应锁定编辑区，但不能误用仅适用于信令请求的取消操作。
        m_isSaving = value;
        Notify(L"IsSaving");
        Notify(L"IsWorking");
        Notify(L"CanEdit");
        Notify(L"CanUseSavedApps");
        Notify(L"CanUseSelectedApp");
        Notify(L"CanOpenWizard");
        Notify(L"CanCloseWizard");
    }

    void QuickLaunchViewModel::SelectedEntry(Entry const& value)
    {
        if (m_selectedEntry == value) return;
        m_selectedEntry = value;
        Notify(L"SelectedEntry");
        if (value)
        {
            Path(value.Path());
            if (!value.IsDirectory()) AppName(value.Name());
        }
    }

    void QuickLaunchViewModel::SelectedApp(Entry const& value)
    {
        if (m_selectedApp == value) return;
        m_selectedApp = value;
        Notify(L"SelectedApp");
        Notify(L"CanUseSelectedApp");
    }

    void QuickLaunchViewModel::AllowLocalQuickLaunch(bool value)
    {
        if (std::exchange(m_allowLocalQuickLaunch, value) != value)
        {
            Notify(L"AllowLocalQuickLaunch");
        }
    }

    void QuickLaunchViewModel::SelectedEligibleHost(Filter const& value)
    {
        if (m_selectedEligibleHost == value) return;
        m_selectedEligibleHost = value;
        Notify(L"SelectedEligibleHost");
        Notify(L"SelectedHostDisplayText");
        Notify(L"CanUseSelectedHost");
    }

    void QuickLaunchViewModel::ReplaceEligibleHosts(Windows::Foundation::Collections::IVectorView<Filter> const& hosts)
    {
        const auto previousId = m_selectedEligibleHost ? m_selectedEligibleHost.Id() : hstring{};
        std::vector<Filter> next;
        next.reserve(hosts.Size());
        for (auto const& host : hosts) next.push_back(host);

        bool changed = m_eligibleHosts.Size() != next.size();
        for (uint32_t index = 0; !changed && index < next.size(); ++index)
        {
            const auto current = m_eligibleHosts.GetAt(index);
            changed = current.Id() != next[index].Id() || current.DisplayText() != next[index].DisplayText() ||
                current.Subtitle() != next[index].Subtitle();
        }
        if (!changed) return;

        // Keep the selection by normalized device ID when the account-device list refreshes.
        // 列表刷新后按稳定设备 ID 保留选择，避免用户的目标主机意外跳变。
        m_eligibleHosts.ReplaceAll(next);
        const auto selected = std::ranges::find_if(next, [&](auto const& host) { return host.Id() == previousId; });
        SelectedEligibleHost(selected != next.end() ? *selected : next.empty() ? Filter{nullptr} : next.front());
        Notify(L"HasEligibleHosts");
        Notify(L"NoEligibleHosts");
    }

    void QuickLaunchViewModel::UpdatePageState(bool hasAccount, bool loading, bool allowLocal, bool canChangePolicy)
    {
        const auto wasAvailable = CanUseSavedApps();
        if (std::exchange(m_hasAccount, hasAccount) != hasAccount)
        {
            Notify(L"HasAccount");
            Notify(L"NeedsAccount");
            Notify(L"CanOpenWizard");
        }
        if (std::exchange(m_loadingApps, loading) != loading)
        {
            Notify(L"IsLoadingApps");
            Notify(L"ShowAppLoading");
            Notify(L"ShowAppEmpty");
        }
        AllowLocalQuickLaunch(allowLocal);
        if (std::exchange(m_canChangeLocalPolicy, canChangePolicy) != canChangePolicy)
        {
            Notify(L"CanChangeLocalPolicy");
        }
        if (wasAvailable != CanUseSavedApps())
        {
            Notify(L"CanUseSavedApps");
            Notify(L"CanUseSelectedApp");
        }
    }

    void QuickLaunchViewModel::ReplaceSavedApps(Windows::Foundation::Collections::IVectorView<Entry> const& apps)
    {
        using ::Osmium::Core::LocalizationService;
        const auto previous = m_selectedDeviceFilter ? m_selectedDeviceFilter.Id() : hstring{};
        auto previousApps = std::move(m_allSavedApps);
        std::vector<Filter> filters{Filter(L"", hstring(LocalizationService::GetString(L"QL_FilterAllDevices")))};
        std::set<std::wstring> ids;
        for (auto const& app : apps)
        {
            // Reuse decoded bitmap sources across status refreshes; they are tied to icon data, not host state.
            // 图标位图与主机在线状态无关，刷新状态时复用已有解码结果。
            const auto cached = std::ranges::find_if(previousApps, [&](auto const& entry)
                                                      {
                                                          return entry.Id() == app.Id() && entry.IconData() == app.IconData() &&
                                                              entry.IsCacheLost() == app.IsCacheLost() && entry.IconSource();
                                                      });
            if (cached != previousApps.end() && !app.IconSource()) app.IconSource(cached->IconSource());
            m_allSavedApps.push_back(app);
            if (ids.emplace(std::wstring(app.DeviceId())).second)
                filters.emplace_back(app.DeviceId(), app.DeviceLabel().empty() ? app.DeviceId() : app.DeviceLabel());
        }
        m_updatingFilters = true;
        m_deviceFilters.ReplaceAll(filters);
        auto selected = std::ranges::find_if(filters, [&](auto const& item) { return item.Id() == previous; });
        m_selectedDeviceFilter = selected == filters.end() ? filters.front() : *selected;
        m_updatingFilters = false;
        Notify(L"SelectedDeviceFilter");
        ApplyDeviceFilter();
        Notify(L"ShowAppLoading");
        Notify(L"ShowAppEmpty");
        Notify(L"HasVisibleApps");
    }

    void QuickLaunchViewModel::SelectedDeviceFilter(Filter const& value)
    {
        if (m_updatingFilters || m_selectedDeviceFilter == value) return;
        m_selectedDeviceFilter = value;
        Notify(L"SelectedDeviceFilter");
        ApplyDeviceFilter();
    }

    void QuickLaunchViewModel::ApplyDeviceFilter()
    {
        const auto previous = m_selectedApp ? m_selectedApp.Id() : hstring{};
        const auto id = m_selectedDeviceFilter ? m_selectedDeviceFilter.Id() : hstring{};
        std::vector<Entry> visible;
        Entry selected{nullptr};
        for (auto const& entry : m_allSavedApps)
        {
            if (!id.empty() && id != entry.DeviceId()) continue;
            visible.push_back(entry);
            if (entry.Id() == previous) selected = entry;
        }
        m_savedApps.ReplaceAll(visible);
        SelectedApp(selected);
        Notify(L"ShowAppLoading");
        Notify(L"ShowAppEmpty");
        Notify(L"HasVisibleApps");
    }

    void QuickLaunchViewModel::RequestSignIn() { m_actionRequested(*this, box_value(L"SignIn")); }

    void QuickLaunchViewModel::RequestAddWizard()
    {
        if (!CanOpenWizard()) return;
        IsAddWizardOpen(true);
    }

    void QuickLaunchViewModel::RequestCloseWizard()
    {
        if (!CanCloseWizard()) return;
        IsAddWizardOpen(false);
    }

    void QuickLaunchViewModel::RequestSelected()
    {
        if (!CanUseSelectedHost()) return;
        m_actionRequested(*this, box_value(L"Selected"));
    }

    void QuickLaunchViewModel::RequestBackStep()
    {
        if (IsWorking() || m_wizardStep == 0) return;
        m_actionRequested(*this, box_value(L"BackStep"));
    }

    void QuickLaunchViewModel::RequestBrowse()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Browse"));
    }

    void QuickLaunchViewModel::RequestUp()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Up"));
    }

    void QuickLaunchViewModel::RequestDrives()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Drives"));
    }

    void QuickLaunchViewModel::RequestOpen()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Open"));
    }

    void QuickLaunchViewModel::RequestValidate()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Validate"));
    }

    void QuickLaunchViewModel::RequestLaunch()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Launch"));
    }

    void QuickLaunchViewModel::RequestSave()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Save"));
    }

    void QuickLaunchViewModel::RequestRefresh()
    {
        if (IsWorking()) return;
        m_actionRequested(*this, box_value(L"Refresh"));
    }

    void QuickLaunchViewModel::RequestLaunchSaved()
    {
        if (!CanUseSelectedApp()) return;
        m_actionRequested(*this, box_value(L"LaunchSaved"));
    }

    void QuickLaunchViewModel::RequestDelete()
    {
        if (!CanUseSelectedApp()) return;
        m_actionRequested(*this, box_value(L"Delete"));
    }

    void QuickLaunchViewModel::RequestCancel()
    {
        if (!m_isBusy) return;
        m_actionRequested(*this, box_value(L"Cancel"));
    }
    event_token QuickLaunchViewModel::ActionRequested(EventHandler<IInspectable> const& handler) { return m_actionRequested.add(handler); }
    void QuickLaunchViewModel::ActionRequested(event_token const& token) noexcept { m_actionRequested.remove(token); }
    event_token QuickLaunchViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
    void QuickLaunchViewModel::PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }
}
