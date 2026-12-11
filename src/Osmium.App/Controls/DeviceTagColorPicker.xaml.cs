using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Osmium.App.Services;

namespace Osmium.App.Controls;

public sealed partial class DeviceTagColorPicker : UserControl
{
    public DeviceTagColorPicker() => InitializeComponent();

    internal DeviceTagColorPicker(DeviceTagColorOption[] options, string? savedColor) : this()
    {
        ColorOptions.Header = LocalizationService.GetString("DeviceAnnotation_Color");
        ColorOptions.ItemsSource = options;
        ColorOptions.SelectedItem = options.FirstOrDefault(option => option.Key == savedColor) ?? options.FirstOrDefault();
    }

    internal string? SelectedKey => (ColorOptions.SelectedItem as DeviceTagColorOption)?.Key;
}

public sealed record DeviceTagColorOption(string? Key, string Label, Brush Foreground)
{
    public override string ToString() => Label;
}
