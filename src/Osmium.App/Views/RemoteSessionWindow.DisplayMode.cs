using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Osmium.App.Services;
using Osmium.Core.Interop;
using Osmium.Core.Models;
using Windows.Foundation;

namespace Osmium.App.Views;

/// <summary>
/// Picture placement for the remote surface (#9): keep the host aspect ratio,
/// fill the window, or show one host pixel per output pixel.
/// The native renderer owns the actual placement; this side mirrors the same
/// maths so pointer coordinates stay aligned with what is on screen.
/// </summary>
public sealed partial class RemoteSessionWindow
{
    private RemoteDisplayMode _displayMode = RemoteDisplayMode.Fit;
    private float _viewPanX;
    private float _viewPanY;
    private bool _isPanningView;
    private Point _panLastPoint;
    private float _panStartX;
    private float _panStartY;

    private RemoteDisplayMode InitialDisplayMode()
    {
        var mode = App.Engine.SettingsService.Settings.DisplayMode;
        return Enum.IsDefined(mode) ? mode : RemoteDisplayMode.Fit;
    }

    /// <summary>True when the picture is larger than the surface, so panning is possible.</summary>
    private bool CanPanView
    {
        get
        {
            if (_displayMode != RemoteDisplayMode.Original) return false;
            int srcW = _latestStats.VideoWidth > 0 ? _latestStats.VideoWidth : _hostStatus.StreamWidth;
            int srcH = _latestStats.VideoHeight > 0 ? _latestStats.VideoHeight : _hostStatus.StreamHeight;
            if (srcW <= 0 || srcH <= 0) return false;
            double scale = VideoInputSurface.XamlRoot?.RasterizationScale ?? 1.0;
            if (scale <= 0) scale = 1.0;
            return srcW / scale > VideoInputSurface.ActualWidth + 0.5 ||
                   srcH / scale > VideoInputSurface.ActualHeight + 0.5;
        }
    }

    /// <summary>
    /// Viewport of the picture inside a surface of [surfaceW] x [surfaceH].
    /// [scale] converts host pixels to surface units and only matters for the
    /// original-resolution mode (pass 1 when the surface is already in pixels).
    /// </summary>
    private Rect ComputeVideoViewportRect(double surfaceW, double surfaceH, int srcW, int srcH, double scale)
    {
        double sw = Math.Max(1.0, surfaceW);
        double sh = Math.Max(1.0, surfaceH);
        if (srcW <= 0 || srcH <= 0) return new Rect(0, 0, sw, sh);
        if (scale <= 0.0) scale = 1.0;

        switch (_displayMode)
        {
            case RemoteDisplayMode.Stretch:
                return new Rect(0, 0, sw, sh);

            case RemoteDisplayMode.Original:
            {
                double w = srcW / scale;
                double h = srcH / scale;
                double overflowX = Math.Max(0.0, w - sw);
                double overflowY = Math.Max(0.0, h - sh);
                double x = (sw - w) * 0.5 - _viewPanX * overflowX * 0.5;
                double y = (sh - h) * 0.5 - _viewPanY * overflowY * 0.5;
                return new Rect(x, y, w, h);
            }

            default:
            {
                double srcAspect = (double)srcW / srcH;
                double dstAspect = sw / sh;
                if (srcAspect > dstAspect)
                {
                    double h = sw / srcAspect;
                    return new Rect(0, (sh - h) * 0.5, sw, h);
                }

                double w = sh * srcAspect;
                return new Rect((sw - w) * 0.5, 0, w, sh);
            }
        }
    }

    /// <summary>Viewport in DIP, matching what the renderer draws.</summary>
    private Rect CurrentVideoViewportDip()
    {
        double vw = Math.Max(1.0, VideoInputSurface.ActualWidth);
        double vh = Math.Max(1.0, VideoInputSurface.ActualHeight);
        int srcW = _latestStats.VideoWidth > 0 ? _latestStats.VideoWidth : _hostStatus.StreamWidth;
        int srcH = _latestStats.VideoHeight > 0 ? _latestStats.VideoHeight : _hostStatus.StreamHeight;
        double scale = VideoInputSurface.XamlRoot?.RasterizationScale ?? 1.0;
        return ComputeVideoViewportRect(vw, vh, srcW, srcH, scale);
    }

    private void PushDisplayModeToNative()
    {
        IntPtr handle = _clientHandle;
        if (handle == IntPtr.Zero) return;
        try
        {
            NativeMethods.Osmium_ClientSetDisplayMode(handle, (int)_displayMode);
            NativeMethods.Osmium_ClientSetViewPan(handle, _viewPanX, _viewPanY);
        }
        catch
        {
        }
    }

    private void SetDisplayMode(RemoteDisplayMode mode, bool persist)
    {
        if (!Enum.IsDefined(mode)) mode = RemoteDisplayMode.Fit;
        _displayMode = mode;
        if (mode != RemoteDisplayMode.Original)
        {
            _viewPanX = 0;
            _viewPanY = 0;
            _isPanningView = false;
        }

        PushDisplayModeToNative();
        UpdateDisplayModeMenuChecks();
        UpdateCachedVideoSurfaceBounds();

        if (persist)
        {
            var settings = App.Engine.SettingsService;
            if (settings.Settings.DisplayMode != mode)
            {
                settings.Settings.DisplayMode = mode;
                settings.SaveSettings();
            }
        }
    }

    private void DisplayModeMenuItem_Click(object sender, RoutedEventArgs e)
    {
        if (_isUpdatingUi) return;
        if (sender is not RadioMenuFlyoutItem { Tag: string tagStr }) return;
        if (!int.TryParse(tagStr, out int modeValue)) return;
        if (!Enum.IsDefined((RemoteDisplayMode)modeValue)) return;
        SetDisplayMode((RemoteDisplayMode)modeValue, persist: true);
        ShowTopToast(LocalizationService.GetString("Session_AspectChanged"));
    }

    private void UpdateDisplayModeMenuChecks()
    {
        bool prev = _isUpdatingUi;
        _isUpdatingUi = true;
        try
        {
            AspectFitMenuItem.IsChecked = _displayMode == RemoteDisplayMode.Fit;
            AspectStretchMenuItem.IsChecked = _displayMode == RemoteDisplayMode.Stretch;
            AspectOriginalMenuItem.IsChecked = _displayMode == RemoteDisplayMode.Original;
        }
        finally
        {
            _isUpdatingUi = prev;
        }
    }

    private void ApplyDisplayModeLocalization()
    {
        MenuSubAspect.Text = LocalizationService.GetString("Session_MenuAspect");
        AspectFitMenuItem.Text = LocalizationService.GetString("Session_AspectFit");
        AspectStretchMenuItem.Text = LocalizationService.GetString("Session_AspectStretch");
        AspectOriginalMenuItem.Text = LocalizationService.GetString("Session_AspectOriginal");
        UpdateDisplayModeMenuChecks();
    }

    /// <summary>
    /// Scrolls the original-resolution picture. [delta] is in surface units,
    /// so the same code serves DIP pointer input and raw pixel input.
    /// </summary>
    private bool PanViewBy(Point delta, double surfaceW, double surfaceH, double scale)
    {
        if (!CanPanView) return false;
        int srcW = _latestStats.VideoWidth > 0 ? _latestStats.VideoWidth : _hostStatus.StreamWidth;
        int srcH = _latestStats.VideoHeight > 0 ? _latestStats.VideoHeight : _hostStatus.StreamHeight;
        double overflowX = Math.Max(0.0, srcW / Math.Max(0.1, scale) - surfaceW);
        double overflowY = Math.Max(0.0, srcH / Math.Max(0.1, scale) - surfaceH);
        if (overflowX <= 0.5 && overflowY <= 0.5) return false;

        if (overflowX > 0.5)
        {
            double next = _viewPanX - (float)(delta.X * 2.0 / overflowX);
            _viewPanX = (float)Math.Clamp(next, -1.0, 1.0);
        }
        else
        {
            _viewPanX = 0;
        }

        if (overflowY > 0.5)
        {
            double next = _viewPanY - (float)(delta.Y * 2.0 / overflowY);
            _viewPanY = (float)Math.Clamp(next, -1.0, 1.0);
        }
        else
        {
            _viewPanY = 0;
        }

        PushDisplayModeToNative();
        UpdateCachedVideoSurfaceBounds();
        return true;
    }

    private bool TryBeginViewPan(Point localDip)
    {
        if (!CanPanView) return false;
        _isPanningView = true;
        _panLastPoint = localDip;
        _panStartX = _viewPanX;
        _panStartY = _viewPanY;
        return true;
    }

    private bool TryContinueViewPan(Point localDip)
    {
        if (!_isPanningView) return false;
        var delta = new Point(localDip.X - _panLastPoint.X, localDip.Y - _panLastPoint.Y);
        _panLastPoint = localDip;
        if (delta.X == 0 && delta.Y == 0) return true;
        PanViewBy(delta, VideoInputSurface.ActualWidth, VideoInputSurface.ActualHeight,
            VideoInputSurface.XamlRoot?.RasterizationScale ?? 1.0);
        return true;
    }

    private void EndViewPan()
    {
        _isPanningView = false;
    }
}
