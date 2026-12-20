using Microsoft.UI.Xaml.Controls;

namespace Osmium.App.Services;

public static partial class LocalizationService
{
    public static void SetComboItems(ComboBox combo, params (string resKey, string tag)[] items)
    {
        string? selectedTag = (combo.SelectedItem as ComboBoxItem)?.Tag?.ToString();
        combo.Items.Clear();
        int matchIdx = 0;
        for (int i = 0; i < items.Length; i++)
        {
            combo.Items.Add(new ComboBoxItem
            {
                Content = GetString(items[i].resKey),
                Tag = items[i].tag
            });
            if (items[i].tag == selectedTag)
            {
                matchIdx = i;
            }
        }

        if (combo.Items.Count > 0)
        {
            combo.SelectedIndex = matchIdx;
        }
    }
}
