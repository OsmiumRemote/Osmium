using System.Text;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Osmium.App.Services;
using Osmium.Core.Models;

namespace Osmium.App.Helpers;

internal static class DeviceAnnotationDialogHelper
{
    private const int NoteLimit = 160;

    private static readonly (string? Key, string Name, uint Light, uint Dark)[] Colors =
    [
        (null, "DeviceAnnotation_NoColor", 0, 0),
        ("blue", "DeviceAnnotation_Blue", 0x0059A8, 0x82BFFF),
        ("green", "DeviceAnnotation_Green", 0x17663C, 0x7CDAA0),
        ("orange", "DeviceAnnotation_Orange", 0x974509, 0xFFC183),
        ("red", "DeviceAnnotation_Red", 0xA92932, 0xFF9DA4),
        ("purple", "DeviceAnnotation_Purple", 0x6943A5, 0xC6ADFF)
    ];

    internal static Brush? GetTagBrush(string? key, ElementTheme theme)
    {
        var tag = Colors.FirstOrDefault(entry => entry.Key == key);
        if (tag.Key is null) return null;
        uint color = theme == ElementTheme.Dark ? tag.Dark : tag.Light;
        return new SolidColorBrush(ColorHelper.FromArgb(255, (byte)(color >> 16), (byte)(color >> 8), (byte)color));
    }

    internal static void ShowNote(TextBlock target, string? note)
    {
        target.Text = note ?? string.Empty;
        target.Visibility = string.IsNullOrWhiteSpace(note) ? Visibility.Collapsed : Visibility.Visible;
    }

    internal static async Task ShowAsync(XamlRoot root, ElementTheme theme, AccountDeviceDto device)
    {
        var account = App.Engine.AccountService;
        string userId = account.CurrentUserId;
        var note = new TextBox
        {
            Header = LocalizationService.GetString("DeviceAnnotation_Note"),
            PlaceholderText = LocalizationService.Format("DeviceAnnotation_NoteLimit", NoteLimit),
            Text = device.Note ?? string.Empty,
            AcceptsReturn = true,
            TextWrapping = TextWrapping.Wrap,
            MinHeight = 80,
            MaxHeight = 180,
            MaxLength = NoteLimit * 2
        };
        var color = new ComboBox
        {
            Header = LocalizationService.GetString("DeviceAnnotation_Color"),
            HorizontalAlignment = HorizontalAlignment.Stretch
        };
        foreach (var item in Colors)
        {
            string name = LocalizationService.GetString(item.Name);
            var option = new ComboBoxItem
            {
                Tag = item.Key,
                Content = new Border
                {
                    Width = 18,
                    Height = 18,
                    CornerRadius = new CornerRadius(9),
                    Background = GetTagBrush(item.Key, theme),
                    BorderBrush = (Brush)Application.Current.Resources["TextFillColorSecondaryBrush"],
                    BorderThickness = new Thickness(1)
                }
            };
            AutomationProperties.SetName(option, name);
            ToolTipService.SetToolTip(option, name);
            color.Items.Add(option);
            if (item.Key == device.TagColor) color.SelectedItem = option;
        }
        if (color.SelectedIndex < 0) color.SelectedIndex = 0;

        var error = new TextBlock { TextWrapping = TextWrapping.Wrap, Visibility = Visibility.Collapsed };
        var panel = new StackPanel { Spacing = 12, MaxWidth = 400 };
        panel.Children.Add(note);
        panel.Children.Add(color);
        panel.Children.Add(error);
        var dialog = new ContentDialog
        {
            XamlRoot = root,
            RequestedTheme = theme,
            Title = LocalizationService.GetString("DeviceAnnotation_Edit"),
            Content = panel,
            PrimaryButtonText = LocalizationService.GetString("Acc_SaveBtn"),
            CloseButtonText = LocalizationService.GetString("Dialog_Cancel"),
            DefaultButton = ContentDialogButton.Primary
        };
        dialog.PrimaryButtonClick += async (_, args) =>
        {
            if (!account.IsLoggedIn || account.CurrentUserId != userId) return;
            var deferral = args.GetDeferral();
            try
            {
                string text = note.Text.Replace("\r\n", "\n").Replace('\r', '\n').Trim();
                int length = 0;
                foreach (var rune in text.EnumerateRunes()) length++;
                if (length > NoteLimit)
                {
                    args.Cancel = true;
                    ShowNote(error, LocalizationService.Format("DeviceAnnotation_NoteLimit", NoteLimit));
                    return;
                }
                var result = await account.UpdateDeviceAnnotationsAsync(device.DeviceId, text,
                    (color.SelectedItem as ComboBoxItem)?.Tag as string);
                if (!result.Ok)
                {
                    args.Cancel = true;
                    ShowNote(error, account.FormatFriendlyError(result.Code, result.HttpStatusCode));
                }
            }
            finally
            {
                deferral.Complete();
            }
        };
        await dialog.ShowAsync();
    }
}
