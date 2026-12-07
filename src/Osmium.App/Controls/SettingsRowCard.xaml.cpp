#include "Controls/SettingsRowCard.xaml.h"
#if __has_include("Controls/SettingsRowCard.g.cpp")
#include "Controls/SettingsRowCard.g.cpp"
#endif

namespace winrt::Osmium::App::Controls::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;

    namespace
    {
        bool IsBlank(winrt::hstring const& text)
        {
            return std::ranges::all_of(std::wstring_view(text), [](wchar_t ch)
            {
                return (ch >= L'\t' && ch <= L'\r') || ch == L' ' || ch == 0x85 || ch == 0xA0 ||
                    ch == 0x1680 || (ch >= 0x2000 && ch <= 0x200A) || ch == 0x2028 || ch == 0x2029 ||
                    ch == 0x202F || ch == 0x205F || ch == 0x3000;
            });
        }
    }

    SettingsRowCard::SettingsRowCard()
    {
        InitializeComponent();
        SyncAppearance();
        titleToolTip_.Enable(RowTitleText());
    }

    DependencyProperty SettingsRowCard::GlyphProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"Glyph", winrt::xaml_typename<winrt::hstring>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ winrt::box_value(winrt::hstring{}), &SettingsRowCard::OnPropertyChanged });
        return property;
    }

    winrt::hstring SettingsRowCard::Glyph()
    {
        return winrt::unbox_value<winrt::hstring>(GetValue(GlyphProperty()));
    }

    void SettingsRowCard::Glyph(winrt::hstring const& value)
    {
        SetValue(GlyphProperty(), winrt::box_value(value));
    }

    DependencyProperty SettingsRowCard::TitleProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"Title", winrt::xaml_typename<winrt::hstring>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ winrt::box_value(winrt::hstring{}), &SettingsRowCard::OnPropertyChanged });
        return property;
    }

    winrt::hstring SettingsRowCard::Title()
    {
        return winrt::unbox_value<winrt::hstring>(GetValue(TitleProperty()));
    }

    void SettingsRowCard::Title(winrt::hstring const& value)
    {
        SetValue(TitleProperty(), winrt::box_value(value));
    }

    DependencyProperty SettingsRowCard::DescriptionProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"Description", winrt::xaml_typename<winrt::hstring>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ winrt::box_value(winrt::hstring{}), &SettingsRowCard::OnPropertyChanged });
        return property;
    }

    winrt::hstring SettingsRowCard::Description()
    {
        return winrt::unbox_value<winrt::hstring>(GetValue(DescriptionProperty()));
    }

    void SettingsRowCard::Description(winrt::hstring const& value)
    {
        SetValue(DescriptionProperty(), winrt::box_value(value));
    }

    DependencyProperty SettingsRowCard::ActionContentProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"ActionContent", winrt::xaml_typename<Windows::Foundation::IInspectable>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ nullptr, &SettingsRowCard::OnPropertyChanged });
        return property;
    }

    Windows::Foundation::IInspectable SettingsRowCard::ActionContent()
    {
        return GetValue(ActionContentProperty());
    }

    void SettingsRowCard::ActionContent(Windows::Foundation::IInspectable const& value)
    {
        SetValue(ActionContentProperty(), value);
    }

    DependencyProperty SettingsRowCard::FooterContentProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"FooterContent", winrt::xaml_typename<Windows::Foundation::IInspectable>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ nullptr, &SettingsRowCard::OnPropertyChanged });
        return property;
    }

    Windows::Foundation::IInspectable SettingsRowCard::FooterContent()
    {
        return GetValue(FooterContentProperty());
    }

    void SettingsRowCard::FooterContent(Windows::Foundation::IInspectable const& value)
    {
        SetValue(FooterContentProperty(), value);
    }

    DependencyProperty SettingsRowCard::IsGroupedProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"IsGrouped", winrt::xaml_typename<bool>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ winrt::box_value(false), &SettingsRowCard::OnPropertyChanged });
        return property;
    }

    bool SettingsRowCard::IsGrouped()
    {
        return winrt::unbox_value<bool>(GetValue(IsGroupedProperty()));
    }

    void SettingsRowCard::IsGrouped(bool value)
    {
        SetValue(IsGroupedProperty(), winrt::box_value(value));
    }

    DependencyProperty SettingsRowCard::ShowIconProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"ShowIcon", winrt::xaml_typename<bool>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ winrt::box_value(true), &SettingsRowCard::OnPropertyChanged });
        return property;
    }

    bool SettingsRowCard::ShowIcon()
    {
        return winrt::unbox_value<bool>(GetValue(ShowIconProperty()));
    }

    void SettingsRowCard::ShowIcon(bool value)
    {
        SetValue(ShowIconProperty(), winrt::box_value(value));
    }

    void SettingsRowCard::OnPropertyChanged(DependencyObject const& sender, DependencyPropertyChangedEventArgs const&)
    {
        if (auto card = sender.try_as<class_type>())
            winrt::get_self<SettingsRowCard>(card)->SyncAppearance();
    }

    void SettingsRowCard::SyncAppearance()
    {
        auto titleText = RowTitleText();
        if (!titleText) return;

        titleText.Text(Title());
        auto description = Description();
        RowDescriptionText().Text(description);
        RowDescriptionText().Visibility(IsBlank(description) ? Visibility::Collapsed : Visibility::Visible);

        auto glyph = Glyph();
        const bool showIcon = ShowIcon();
        RowGlyphIcon().Glyph(glyph);
        RowGlyphIcon().Visibility(showIcon && !IsBlank(glyph) ? Visibility::Visible : Visibility::Collapsed);

        RowActionPresenter().Content(ActionContent());
        auto footer = FooterContent();
        RowFooterPresenter().Content(footer);
        RowFooterPresenter().Visibility(footer ? Visibility::Visible : Visibility::Collapsed);
        RowFooterPresenter().Margin(Thickness{42, 0, 0, 0});
        const Thickness textMargin = showIcon ? Thickness{0, 0, 0, 0} : Thickness{42, 0, 0, 0};
        titleText.Margin(textMargin);
        RowDescriptionText().Margin(textMargin);
        StandaloneChromeBorder().Visibility(IsGrouped() ? Visibility::Collapsed : Visibility::Visible);
    }
}
