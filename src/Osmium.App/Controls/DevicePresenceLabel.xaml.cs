using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Osmium.App.Helpers;
using Osmium.App.Services;

namespace Osmium.App.Controls;

public sealed partial class DevicePresenceLabel : UserControl
{
    private static readonly SolidColorBrush OnlineBrush = new(ColorHelper.FromArgb(255, 40, 157, 79));
    private static readonly SolidColorBrush OfflineBrush = new(ColorHelper.FromArgb(255, 125, 125, 125));

    private string? _tagColor;

    public DevicePresenceLabel()
    {
        InitializeComponent();
        ActualThemeChanged += (_, _) => RefreshTagColor();
    }

    private void RefreshTagColor()
    {
        if (DeviceAnnotationDialogHelper.GetTagBrush(_tagColor, ActualTheme) is { } brush)
            DeviceName.Foreground = brush;
        else
            DeviceName.ClearValue(TextBlock.ForegroundProperty);
    }

    public IconElement ShortcutIcon
    {
        get => (IconElement)IconSlot.Content;
        set => IconSlot.Content = value;
    }

    internal void SetShortcutName(string name)
    {
        Dot.Opacity = 0;
        DeviceName.Text = name;
        AutomationProperties.SetName(this, name);
    }

    internal void Update(string name, bool online, bool isLocal = false, string? tagColor = null)
    {
        Dot.Fill = online ? OnlineBrush : OfflineBrush;
        IconSlot.Opacity = online || isLocal ? 1.0 : 0.55;
        DeviceName.Text = name;
        DeviceName.Opacity = online || isLocal || tagColor != null ? 1.0 : 0.65;
        _tagColor = tagColor;
        RefreshTagColor();
        LocalBadge.Visibility = isLocal ? Visibility.Visible : Visibility.Collapsed;
        LocalLabel.Text = isLocal ? LocalizationService.GetString("Nav_LocalDeviceBadge") : string.Empty;
        var status = LocalizationService.GetString(online ? "Status_Online" : "Status_Offline");
        AutomationProperties.SetName(this, isLocal ? $"{name}, {LocalLabel.Text}, {status}" : $"{name}, {status}");
    }
}
