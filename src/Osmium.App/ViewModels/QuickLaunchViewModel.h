#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Media;
#include "ViewModels/QuickLaunchViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct QuickLaunchViewModel : QuickLaunchViewModelT<QuickLaunchViewModel>
    {
        using Entry = winrt::Osmium::ViewModels::QuickLaunchEntry;
        using Entries = Windows::Foundation::Collections::IObservableVector<Entry>;
        QuickLaunchViewModel() = default;
        hstring TargetDeviceId() const { return m_targetDeviceId; }
        void TargetDeviceId(hstring const& value);
        hstring Path() const { return m_path; }
        void Path(hstring const& value);
        hstring ParentPath() const { return m_parentPath; }
        void ParentPath(hstring const& value);
        hstring AppName() const { return m_appName; }
        void AppName(hstring const& value);
        hstring Status() const { return m_status; }
        void Status(hstring const& value);
        hstring SavedStatus() const { return m_savedStatus; }
        void SavedStatus(hstring const& value);
        hstring ValidatedIconData() const { return m_validatedIconData; }
        void ValidatedIconData(hstring const& value);
        Microsoft::UI::Xaml::Media::ImageSource ValidatedIconSource() const { return m_validatedIconSource; }
        void ValidatedIconSource(Microsoft::UI::Xaml::Media::ImageSource const& value);
        bool IsAddWizardOpen() const noexcept { return m_isAddWizardOpen; }
        void IsAddWizardOpen(bool value);
        bool IsMainPageVisible() const noexcept { return !m_isAddWizardOpen; }
        bool CanOpenWizard() const noexcept { return m_hasAccount && !m_isBusy && !m_isSaving && !m_isAddWizardOpen; }
        bool CanCloseWizard() const noexcept { return m_isAddWizardOpen && !m_isBusy && !m_isSaving; }
        int32_t WizardStep() const noexcept { return m_wizardStep; }
        bool IsHostPickerStep() const noexcept { return m_wizardStep == 0; }
        bool IsBrowseStep() const noexcept { return m_wizardStep == 1; }
        bool IsConfirmStep() const noexcept { return m_wizardStep == 2; }
        void WizardStep(int32_t value);
        bool IsBusy() const noexcept { return m_isBusy; }
        void IsBusy(bool value);
        bool IsSaving() const noexcept { return m_isSaving; }
        void IsSaving(bool value);
        bool IsWorking() const noexcept { return m_isBusy || m_isSaving; }
        bool CanEdit() const noexcept { return !IsWorking(); }
        bool HasAccount() const noexcept { return m_hasAccount; }
        bool NeedsAccount() const noexcept { return !m_hasAccount; }
        bool IsLoadingApps() const noexcept { return m_loadingApps; }
        bool ShowAppLoading() const noexcept { return m_loadingApps && m_savedApps.Size() == 0; }
        bool ShowAppEmpty() const noexcept { return !m_loadingApps && m_savedApps.Size() == 0; }
        bool HasVisibleApps() const noexcept { return m_savedApps.Size() != 0; }
        bool AllowLocalQuickLaunch() const noexcept { return m_allowLocalQuickLaunch; }
        void AllowLocalQuickLaunch(bool value);
        bool CanChangeLocalPolicy() const noexcept { return m_canChangeLocalPolicy; }
        bool CanUseSavedApps() const noexcept { return m_hasAccount && !m_loadingApps && !IsWorking(); }
        bool CanUseSelectedApp() const noexcept { return CanUseSavedApps() && static_cast<bool>(m_selectedApp); }
        bool CanUseSelectedHost() const noexcept { return !IsWorking() && static_cast<bool>(m_selectedEligibleHost); }
        bool HasEligibleHosts() const { return m_eligibleHosts.Size() != 0; }
        bool NoEligibleHosts() const { return m_eligibleHosts.Size() == 0; }
        using Filter = winrt::Osmium::ViewModels::ListEntry;
        Windows::Foundation::Collections::IObservableVector<Filter> EligibleHosts() const { return m_eligibleHosts; }
        Filter SelectedEligibleHost() const { return m_selectedEligibleHost; }
        hstring SelectedHostDisplayText() const { return m_selectedEligibleHost ? m_selectedEligibleHost.DisplayText() : hstring{}; }
        void SelectedEligibleHost(Filter const& value);
        void ReplaceEligibleHosts(Windows::Foundation::Collections::IVectorView<Filter> const& hosts);
        Windows::Foundation::Collections::IObservableVector<Filter> DeviceFilters() const { return m_deviceFilters; }
        Filter SelectedDeviceFilter() const { return m_selectedDeviceFilter; }
        void SelectedDeviceFilter(Filter const& value);
        void ReplaceSavedApps(Windows::Foundation::Collections::IVectorView<Entry> const& apps);
        void UpdatePageState(bool hasAccount, bool loading, bool allowLocal, bool canChangePolicy);
        void RequestSignIn();
        void RequestAddWizard();
        void RequestCloseWizard();
        Entries BrowserEntries() const { return m_browserEntries; }
        Entries SavedApps() const { return m_savedApps; }
        Entry SelectedEntry() const { return m_selectedEntry; }
        void SelectedEntry(Entry const& value);
        Entry SelectedApp() const { return m_selectedApp; }
        void SelectedApp(Entry const& value);
        void RequestSelected();
        void RequestBackStep();
        void RequestBrowse();
        void RequestUp();
        void RequestDrives();
        void RequestOpen();
        void RequestValidate();
        void RequestLaunch();
        void RequestSave();
        void RequestRefresh();
        void RequestLaunchSaved();
        void RequestDelete();
        void RequestCancel();
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
    private:
        void Notify(hstring const& name);
        void ApplyDeviceFilter();
        hstring m_targetDeviceId{};
        hstring m_path{};
        hstring m_parentPath{};
        hstring m_appName{};
        hstring m_status{};
        hstring m_savedStatus{};
        hstring m_validatedIconData{};
        Microsoft::UI::Xaml::Media::ImageSource m_validatedIconSource{ nullptr };
        bool m_isAddWizardOpen{};
        int32_t m_wizardStep{};
        bool m_isBusy{}, m_isSaving{};
        bool m_hasAccount{}, m_loadingApps{}, m_allowLocalQuickLaunch{}, m_canChangeLocalPolicy{}, m_updatingFilters{};
        std::vector<Entry> m_allSavedApps;
        Windows::Foundation::Collections::IObservableVector<Filter> m_eligibleHosts{single_threaded_observable_vector<Filter>()};
        Filter m_selectedEligibleHost{nullptr};
        Windows::Foundation::Collections::IObservableVector<Filter> m_deviceFilters{single_threaded_observable_vector<Filter>()};
        Filter m_selectedDeviceFilter{nullptr};
        Entries m_browserEntries{single_threaded_observable_vector<Entry>()};
        Entries m_savedApps{single_threaded_observable_vector<Entry>()};
        Entry m_selectedEntry{nullptr}, m_selectedApp{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_actionRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct QuickLaunchViewModel : QuickLaunchViewModelT<QuickLaunchViewModel, implementation::QuickLaunchViewModel> {};
}
