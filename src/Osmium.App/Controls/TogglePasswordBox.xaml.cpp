import std;
#include "Controls/TogglePasswordBox.xaml.h"
#if __has_include("Controls/TogglePasswordBox.g.cpp")
#include "Controls/TogglePasswordBox.g.cpp"
#endif

namespace winrt::Osmium::App::Controls::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;

    TogglePasswordBox::TogglePasswordBox()
    {
        InitializeComponent();
        RegisterPropertyChangedCallback(CornerRadiusProperty(), [weak = get_weak()](auto&&, auto&&)
        {
            if (auto self = weak.get(); self && self->InnerPasswordBox())
                self->InnerPasswordBox().CornerRadius(self->CornerRadius());
        });
        RegisterPropertyChangedCallback(FontFamilyProperty(), [weak = get_weak()](auto&&, auto&&)
        {
            if (auto self = weak.get(); self && self->InnerPasswordBox() && self->FontFamily())
                self->InnerPasswordBox().FontFamily(self->FontFamily());
        });
        RegisterPropertyChangedCallback(FontSizeProperty(), [weak = get_weak()](auto&&, auto&&)
        {
            if (auto self = weak.get(); self && self->InnerPasswordBox() && self->FontSize() > 0)
                self->InnerPasswordBox().FontSize(self->FontSize());
        });
        ApplyRevealVisuals();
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

    winrt::hstring TogglePasswordBox::Header()
    {
        if (auto text = HeaderText()) return text.Text();
        return {};
    }

    void TogglePasswordBox::Header(winrt::hstring const& value)
    {
        if (auto text = HeaderText())
        {
            text.Text(value);
            text.Visibility(value.empty() ? Visibility::Collapsed : Visibility::Visible);
        }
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

    bool TogglePasswordBox::AllowReveal() const noexcept { return allowReveal_; }

    void TogglePasswordBox::AllowReveal(bool value)
    {
        allowReveal_ = value;
        if (!allowReveal_) isPasswordRevealed_ = false;
        ApplyRevealVisuals();
    }

    bool TogglePasswordBox::IsPasswordRevealed() const noexcept { return isPasswordRevealed_; }

    void TogglePasswordBox::IsPasswordRevealed(bool value)
    {
        isPasswordRevealed_ = allowReveal_ && value;
        ApplyRevealVisuals();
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

    void TogglePasswordBox::ApplyRevealVisuals()
    {
        auto box = InnerPasswordBox();
        auto button = RevealToggleBtn();
        auto icon = RevealIcon();
        if (!box || !button || !icon) return;

        const bool revealed = allowReveal_ && isPasswordRevealed_;
        box.PasswordRevealMode(revealed ? PasswordRevealMode::Visible : PasswordRevealMode::Hidden);
        button.Visibility(allowReveal_ ? Visibility::Visible : Visibility::Collapsed);
        box.Padding(allowReveal_ ? Thickness{11, 5, 36, 6} : Thickness{11, 5, 11, 6});
        icon.Glyph(revealed ? L"\uE5F3" : L"\uE5F6");
    }

    void TogglePasswordBox::RevealToggleBtn_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (!allowReveal_ || !IsEnabled()) return;
        IsPasswordRevealed(!isPasswordRevealed_);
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
