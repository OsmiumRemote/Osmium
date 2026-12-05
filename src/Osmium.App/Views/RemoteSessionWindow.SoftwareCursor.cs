using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;
using ShapePath = Microsoft.UI.Xaml.Shapes.Path;

namespace Osmium.App.Views;

/// <summary>
/// Cursor drawn by the client while the host hides its own cursor.
///
/// Smart mouse mode keeps the controller mouse when a fullscreen app grabs the
/// cursor (#40); the host then stops drawing the cursor into the picture, so
/// the client draws it here instead of showing the local system cursor.
/// </summary>
public sealed partial class RemoteSessionWindow
{
    private ShapePath? _softwareCursorPath;
    private float _softwareCursorNormX = 0.5f;
    private float _softwareCursorNormY = 0.5f;

    /// <summary>Places the drawn cursor at the normalized position last sent.</summary>
    private void UpdateSoftwareCursorPosition(float normX, float normY)
    {
        _softwareCursorNormX = normX;
        _softwareCursorNormY = normY;
        if (UseSoftwareCursor)
        {
            UpdateSoftwareCursorVisual();
        }
    }

    private void UpdateSoftwareCursorVisual()
    {
        if (_isClosed) return;
        if (SoftwareCursorCanvas == null) return;

        if (!UseSoftwareCursor)
        {
            if (SoftwareCursorCanvas.Visibility != Visibility.Collapsed)
            {
                SoftwareCursorCanvas.Visibility = Visibility.Collapsed;
            }
            return;
        }

        if (_softwareCursorPath == null)
        {
            var path = new ShapePath
            {
                Fill = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 255, 255, 255)),
                Stroke = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 20, 20, 24)),
                StrokeThickness = 1.0
            };
            var geometry = new PathGeometry();
            geometry.Figures.Add(new PathFigure
            {
                StartPoint = new Windows.Foundation.Point(0, 0),
                IsClosed = true,
                Segments =
                {
                    new LineSegment { Point = new Windows.Foundation.Point(0, 15.5) },
                    new LineSegment { Point = new Windows.Foundation.Point(4.1, 11.9) },
                    new LineSegment { Point = new Windows.Foundation.Point(7.0, 18.2) },
                    new LineSegment { Point = new Windows.Foundation.Point(10.1, 16.8) },
                    new LineSegment { Point = new Windows.Foundation.Point(7.2, 10.9) },
                    new LineSegment { Point = new Windows.Foundation.Point(11.8, 10.9) }
                }
            });
            path.Data = geometry;
            _softwareCursorPath = path;
            SoftwareCursorCanvas.Children.Add(path);
        }

        Rect vp = CurrentVideoViewportDip();
        double x = vp.X + _softwareCursorNormX * vp.Width;
        double y = vp.Y + _softwareCursorNormY * vp.Height;
        Canvas.SetLeft(_softwareCursorPath, x);
        Canvas.SetTop(_softwareCursorPath, y);

        if (SoftwareCursorCanvas.Visibility != Visibility.Visible)
        {
            SoftwareCursorCanvas.Visibility = Visibility.Visible;
        }
    }
}
