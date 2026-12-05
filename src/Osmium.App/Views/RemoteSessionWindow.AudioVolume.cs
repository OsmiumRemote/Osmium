using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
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

    private void OutputVolumeSliderItem_Click(object sender, RoutedEventArgs e)
    {
        OutputVolumeFlyout.ShowAt(OutputVolumeSliderItem);
    }

    private void OutputVolumeFlyout_Opening(object sender, object e)
    {
        UpdateOutputVolumeMenuState();
    }

    private void OutputVolumeSlider_ValueChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_isUpdatingUi) return;
        int percent = Math.Clamp((int)Math.Round(e.NewValue), 0, 100);
        _outputVolumePercent = percent;
        if (percent > 0) _volumeBeforeMute = percent;
        _outputMuted = percent == 0;

        var settings = App.Engine.SettingsService;
        settings.Settings.ClientOutputVolume = percent;
        settings.SaveSettings();

        ApplyOutputVolume();
        OutputVolumeValueText.Text = $"{percent}%";
        MuteOutputMenuItem.IsChecked = _outputMuted;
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
            OutputVolumeSlider.Value = _outputVolumePercent;
            OutputVolumeValueText.Text = $"{_outputVolumePercent}%";
        }
        finally
        {
            _isUpdatingUi = prev;
        }
    }

    private void ApplyOutputVolumeLocalization()
    {
        MenuSubOutputVolume.Text = LocalizationService.GetString("Session_OutputVolume");
        MuteOutputMenuItem.Text = LocalizationService.GetString("Session_MuteOutput");
        UpdateOutputVolumeMenuState();
    }
}
