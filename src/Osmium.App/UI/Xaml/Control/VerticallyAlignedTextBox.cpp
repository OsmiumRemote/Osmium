#include "XamlWorkaround.h"
#include "UI/Xaml/Control/VerticallyAlignedTextBox.h"
#if __has_include("UI/Xaml/Control/VerticallyAlignedTextBox.g.cpp")
#include "UI/Xaml/Control/VerticallyAlignedTextBox.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;

    VerticallyAlignedTextBox::VerticallyAlignedTextBox()
    {
        DefaultStyleKey(winrt::box_value(winrt::xaml_typename<TextBox>()));
    }

    void VerticallyAlignedTextBox::OnApplyTemplate()
    {
        VerticallyAlignedTextBoxT<VerticallyAlignedTextBox>::OnApplyTemplate();
        BindVerticalContentAlignment(L"ContentElement");
        BindVerticalContentAlignment(L"PlaceholderTextContentPresenter");
    }

    void VerticallyAlignedTextBox::BindVerticalContentAlignment(winrt::hstring const& name)
    {
        if (auto element = GetTemplateChild(name).try_as<FrameworkElement>())
        {
            Data::Binding binding;
            binding.Source(*this);
            binding.Path(PropertyPath{ L"VerticalContentAlignment" });
            element.SetBinding(FrameworkElement::VerticalAlignmentProperty(), binding);
        }
    }
}
