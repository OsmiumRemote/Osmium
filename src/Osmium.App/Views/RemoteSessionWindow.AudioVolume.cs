using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Osmium.App.Services;
using Osmium.Core.Interop;
using Osmium.Core.Models;

namespace Osmium.App.Views;

/// <summary>
/// Local playback volume for the audio coming from the host.
///
/// The gain is applied by the client audio player only: the host keeps
/// capturing and sending audio exactly as before, so muting here never stops
/// the remote side from recording or playing anything.
/// </summary>
public sealed partial class RemoteSessionWindow
{
    private int _outputVolumePercent = 100;
    private bool _outputMuted;
    private int _volumeBeforeMute = 100;

    private void InitializeOutputVolume()
    {
        var s = App.Engine.SettingsService.Settings;
        _outputVolumePercent = Math.Clamp(s.ClientOutputVolume, 0, 100);
        _volumeBeforeMute = _outputVolumePercent > 0 ? _outputVolumePercent : 100;
        _outputMuted = _outputVolumePercent == 0;
    }

    private void ApplyOutputVolume()
    {
        if (_clientHandle == IntPtr.Zero) return;
        try
        {
            float gain = Math.Clamp(_outputVolumePercent, 0, 100) / 100.0f;
            NativeMethods.Osmium_ClientSetOutputVolume(_clientHandle, gain);
        }
        catch
        {
        }
    }

    private void OutputVolumeMenuItem_Click(object sender, RoutedEventArgs e)
    {
        if (_isUpdatingUi) return;
        if (sender is not RadioMenuFlyoutItem { Tag: string tagStr } ||
            !int.TryParse(tagStr, out int percent))
        {
            return;
        }

        _outputVolumePercent = Math.Clamp(percent, 0, 100);
        _volumeBeforeMute = _outputVolumePercent > 0 ? _outputVolumePercent : _volumeBeforeMute;
        _outputMuted = _outputVolumePercent == 0;

        var settings = App.Engine.SettingsService;
        settings.Settings.ClientOutputVolume = _outputVolumePercent;
        settings.SaveSettings();

        ApplyOutputVolume();
        UpdateOutputVolumeMenuState();
    }

    private void MuteOutputMenuItem_Click(object sender, RoutedEventArgs e)
    {
        if (_isUpdatingUi) return;
        if (sender is not ToggleMenuFlyoutItem item) return;

        _outputMuted = item.IsChecked;
        if (_outputMuted)
        {
            if (_outputVolumePercent > 0)
            {
                _volumeBeforeMute = _outputVolumePercent;
            }
            _outputVolumePercent = 0;
        }
        else
        {
            _outputVolumePercent = _volumeBeforeMute > 0 ? _volumeBeforeMute : 100;
        }

        var settings = App.Engine.SettingsService;
        settings.Settings.ClientOutputVolume = _outputVolumePercent;
        settings.SaveSettings();

        ApplyOutputVolume();
        UpdateOutputVolumeMenuState();
    }

    private void UpdateOutputVolumeMenuState()
    {
        bool prev = _isUpdatingUi;
        _isUpdatingUi = true;
        try
        {
            MuteOutputMenuItem.IsChecked = _outputMuted;
            OutputVolume25Item.IsChecked = _outputVolumePercent == 25;
            OutputVolume50Item.IsChecked = _outputVolumePercent == 50;
            OutputVolume75Item.IsChecked = _outputVolumePercent == 75;
            OutputVolume100Item.IsChecked = _outputVolumePercent == 100;
        }
        finally
        {
            _isUpdatingUi = prev;
        }
    }

    private void ApplyOutputVolumeLocalization()
    {
        MenuSubOutputVolume.Text = LocalizationService.GetString("Session_OutputVolume");
        OutputVolume25Item.Text = LocalizationService.Format("Session_OutputVolumePercentFmt", 25);
        OutputVolume50Item.Text = LocalizationService.Format("Session_OutputVolumePercentFmt", 50);
        OutputVolume75Item.Text = LocalizationService.Format("Session_OutputVolumePercentFmt", 75);
        OutputVolume100Item.Text = LocalizationService.Format("Session_OutputVolumePercentFmt", 100);
        MuteOutputMenuItem.Text = LocalizationService.GetString("Session_MuteOutput");
        UpdateOutputVolumeMenuState();
    }
}
