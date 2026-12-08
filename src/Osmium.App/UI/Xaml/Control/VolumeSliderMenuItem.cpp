#include "XamlWorkaround.h"
#include "UI/Xaml/Control/VolumeSliderMenuItem.h"
#if __has_include("UI/Xaml/Control/VolumeSliderMenuItem.g.cpp")
#include "UI/Xaml/Control/VolumeSliderMenuItem.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;

    VolumeSliderMenuItem::VolumeSliderMenuItem()
    {
        DefaultStyleKey(winrt::box_value(winrt::xaml_typename<class_type>()));
        IsTabStop(false);
        UseSystemFocusVisuals(false);
    }

    double VolumeSliderMenuItem::Volume()
    {
        return slider_ ? slider_.Value() : volume_;
    }

    void VolumeSliderMenuItem::Volume(double value)
    {
        volume_ = value;
        SetSliderValue();
    }

    winrt::hstring VolumeSliderMenuItem::ValueLabel()
    {
        return valueLabel_;
    }

    void VolumeSliderMenuItem::ValueLabel(winrt::hstring const& value)
    {
        valueLabel_ = value;
        if (valueText_) valueText_.Text(valueLabel_);
    }

    winrt::event_token VolumeSliderMenuItem::VolumeChanged(Primitives::RangeBaseValueChangedEventHandler const& handler)
    {
        return volumeChanged_.add(handler);
    }

    void VolumeSliderMenuItem::VolumeChanged(winrt::event_token const& token) noexcept
    {
        volumeChanged_.remove(token);
    }

    void VolumeSliderMenuItem::SetSliderValue()
    {
        if (!slider_) return;
        struct RestoreFlag
        {
            bool& flag;
            bool previous;
            ~RestoreFlag() { flag = previous; }
        } restore{syncingValue_, std::exchange(syncingValue_, true)};
        slider_.Value(volume_);
    }

    void VolumeSliderMenuItem::OnApplyTemplate()
    {
        sliderChanged_.revoke();
        slider_ = nullptr;
        valueText_ = nullptr;
        VolumeSliderMenuItemT<VolumeSliderMenuItem>::OnApplyTemplate();
        slider_ = GetTemplateChild(L"PART_Slider").try_as<Slider>();
        valueText_ = GetTemplateChild(L"PART_Value").try_as<TextBlock>();
        if (slider_)
        {
            sliderChanged_ = slider_.ValueChanged(winrt::auto_revoke, [weak = get_weak()](IInspectable const&, Primitives::RangeBaseValueChangedEventArgs const& args)
            {
                if (auto self = weak.get(); self && !self->syncingValue_)
                {
                    self->volume_ = args.NewValue();
                    self->volumeChanged_(*self, args);
                }
            });
            SetSliderValue();
        }
        if (valueText_) valueText_.Text(valueLabel_);
    }
}
