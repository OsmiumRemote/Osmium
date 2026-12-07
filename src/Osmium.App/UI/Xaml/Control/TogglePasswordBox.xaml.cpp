import std;
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#if __has_include("UI/Xaml/Control/TogglePasswordBox.g.cpp")
#include "UI/Xaml/Control/TogglePasswordBox.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;

    TogglePasswordBox::TogglePasswordBox()
    {
        InitializeComponent();
    }

    winrt::hstring TogglePasswordBox::Password()
    {
        if (auto box = InnerPasswordBox()) return box.Password();
        return {};
    }

    void TogglePasswordBox::Password(winrt::hstring const& value)
    {
        if (auto box = InnerPasswordBox()) box.Password(value);
    }

    winrt::hstring TogglePasswordBox::PlaceholderText()
    {
        if (auto box = InnerPasswordBox()) return box.PlaceholderText();
        return {};
    }

    void TogglePasswordBox::PlaceholderText(winrt::hstring const& value)
    {
        if (auto box = InnerPasswordBox()) box.PlaceholderText(value);
    }

    DependencyProperty TogglePasswordBox::HeaderProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"Header", winrt::xaml_typename<winrt::hstring>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{winrt::box_value(winrt::hstring{})});
        return property;
    }

    winrt::hstring TogglePasswordBox::Header()
    {
        return winrt::unbox_value_or<winrt::hstring>(GetValue(HeaderProperty()), L"");
    }

    void TogglePasswordBox::Header(winrt::hstring const& value)
    {
        SetValue(HeaderProperty(), winrt::box_value(value));
    }

    int32_t TogglePasswordBox::MaxLength()
    {
        if (auto box = InnerPasswordBox()) return box.MaxLength();
        return 0;
    }

    void TogglePasswordBox::MaxLength(int32_t value)
    {
        if (auto box = InnerPasswordBox()) box.MaxLength(value);
    }

    DependencyProperty TogglePasswordBox::AllowRevealProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"AllowReveal", winrt::xaml_typename<bool>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{winrt::box_value(true), PropertyChangedCallback{&TogglePasswordBox::OnRevealPropertyChanged}});
        return property;
    }

    DependencyProperty TogglePasswordBox::IsPasswordRevealedProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"IsPasswordRevealed", winrt::xaml_typename<bool>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{winrt::box_value(false), PropertyChangedCallback{&TogglePasswordBox::OnRevealPropertyChanged}});
        return property;
    }

    bool TogglePasswordBox::AllowReveal()
    {
        return winrt::unbox_value<bool>(GetValue(AllowRevealProperty()));
    }

    void TogglePasswordBox::AllowReveal(bool value)
    {
        SetValue(AllowRevealProperty(), winrt::box_value(value));
    }

    bool TogglePasswordBox::IsPasswordRevealed()
    {
        return winrt::unbox_value<bool>(GetValue(IsPasswordRevealedProperty()));
    }

    void TogglePasswordBox::IsPasswordRevealed(bool value)
    {
        SetValue(IsPasswordRevealedProperty(), winrt::box_value(AllowReveal() && value));
    }

    void TogglePasswordBox::OnRevealPropertyChanged(DependencyObject const& sender, DependencyPropertyChangedEventArgs const&)
    {
        if (auto box = sender.try_as<class_type>(); box && !box.AllowReveal() && box.IsPasswordRevealed())
            box.IsPasswordRevealed(false);
    }

    bool TogglePasswordBox::FocusPassword(FocusState value)
    {
        auto box = InnerPasswordBox();
        return box && box.Focus(value);
    }

    winrt::event_token TogglePasswordBox::PasswordChanged(RoutedEventHandler const& handler)
    {
        return passwordChanged_.add(handler);
    }

    void TogglePasswordBox::PasswordChanged(winrt::event_token const& token) noexcept
    {
        passwordChanged_.remove(token);
    }

    Visibility TogglePasswordBox::HeaderVisibility(winrt::hstring const& header)
    {
        return header.empty() ? Visibility::Collapsed : Visibility::Visible;
    }

    Visibility TogglePasswordBox::RevealVisibility(bool allowReveal)
    {
        return allowReveal ? Visibility::Visible : Visibility::Collapsed;
    }

    Thickness TogglePasswordBox::RevealPadding(bool allowReveal)
    {
        return allowReveal ? Thickness{11, 5, 36, 6} : Thickness{11, 5, 11, 6};
    }

    PasswordRevealMode TogglePasswordBox::RevealMode(bool allowReveal, bool revealed)
    {
        return allowReveal && revealed ? PasswordRevealMode::Visible : PasswordRevealMode::Hidden;
    }

    winrt::hstring TogglePasswordBox::RevealGlyph(bool allowReveal, bool revealed)
    {
        return allowReveal && revealed ? L"\uE5F3" : L"\uE5F6";
    }

    void TogglePasswordBox::RevealToggleBtn_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!AllowReveal() || !IsEnabled()) return;
        IsPasswordRevealed(!IsPasswordRevealed());
        FocusPassword(FocusState::Programmatic);
    }

    void TogglePasswordBox::InnerPasswordBox_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        auto box = InnerPasswordBox();
        if (Media::VisualTreeHelper::GetChildrenCount(box) == 0) return;
        if (auto root = Media::VisualTreeHelper::GetChild(box, 0).try_as<FrameworkElement>())
        {
            BindVerticalContentAlignment(root.FindName(L"ContentElement"));
            BindVerticalContentAlignment(root.FindName(L"PlaceholderTextContentPresenter"));
        }
    }

    void TogglePasswordBox::BindVerticalContentAlignment(IInspectable const& part)
    {
        if (auto element = part.try_as<FrameworkElement>())
        {
            Data::Binding binding;
            binding.Source(InnerPasswordBox());
            binding.Path(PropertyPath{ L"VerticalContentAlignment" });
            element.SetBinding(FrameworkElement::VerticalAlignmentProperty(), binding);
        }
    }

    void TogglePasswordBox::InnerPasswordBox_PasswordChanged(IInspectable const&, RoutedEventArgs const& args)
    {
        passwordChanged_(*this, args);
    }
}
