using System.Runtime.InteropServices.WindowsRuntime;
using Microsoft.UI;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Microsoft.UI.Xaml.Shapes;
using Osmium.App.Controls;
using Osmium.App.Services;
using Windows.Foundation;
using Windows.Graphics.Imaging;
using Windows.Storage;
using Windows.Storage.Streams;
using Windows.UI;

namespace Osmium.App.Helpers;

public readonly record struct AvatarCropResult(bool Confirmed, bool DecodeFailed, string? DataUri);

public static class AvatarCropDialogHelper
{
    private const double ViewportSize = 320.0;
    private const double CropSize = 240.0;
    private const double CropMargin = (ViewportSize - CropSize) / 2.0;
    private const double MinZoom = 1.0;
    private const double MaxZoom = 5.0;
    private const uint MaxDecodeDimension = 1600;

    public static async Task<AvatarCropResult> ShowAsync(
        XamlRoot xamlRoot,
        ElementTheme theme,
        string filePath,
        uint targetDimension = 128,
        int maxCompressedBytes = 48 * 1024)
    {
        var decoded = await LoadOrientedPixelsAsync(filePath);
        if (decoded == null)
        {
            return new AvatarCropResult(Confirmed: false, DecodeFailed: true, DataUri: null);
        }

        int imgW = decoded.Value.Width;
        int imgH = decoded.Value.Height;
        byte[] bgraPixels = decoded.Value.Pixels;

        var previewBitmap = new WriteableBitmap(imgW, imgH);
        using (var pixelStream = previewBitmap.PixelBuffer.AsStream())
        {
            pixelStream.Write(bgraPixels, 0, bgraPixels.Length);
        }
        previewBitmap.Invalidate();

        int quarterTurns = 0;
        double zoom = 1.0;
        double offsetX = 0.0;
        double offsetY = 0.0;
        bool dragging = false;
        bool syncingSlider = false;
        Point dragStartPoint = default;
        double dragStartOffsetX = 0.0;
        double dragStartOffsetY = 0.0;

        double GetRotatedWidth() => quarterTurns % 2 == 0 ? imgW : imgH;
        double GetRotatedHeight() => quarterTurns % 2 == 0 ? imgH : imgW;

        double GetBaseScale()
        {
            double rw = GetRotatedWidth();
            double rh = GetRotatedHeight();
            return Math.Max(CropSize / rw, CropSize / rh);
        }

        void ClampOffset()
        {
            double s = GetBaseScale() * zoom;
            double dispW = GetRotatedWidth() * s;
            double dispH = GetRotatedHeight() * s;
            double maxDx = Math.Max(0.0, (dispW - CropSize) / 2.0);
            double maxDy = Math.Max(0.0, (dispH - CropSize) / 2.0);
            offsetX = Math.Clamp(offsetX, -maxDx, maxDx);
            offsetY = Math.Clamp(offsetY, -maxDy, maxDy);
        }

        var imageTransform = new CompositeTransform();
        var imageView = new Image
        {
            Source = previewBitmap,
            Width = imgW,
            Height = imgH,
            Stretch = Stretch.Fill,
            RenderTransformOrigin = new Point(0.5, 0.5),
            RenderTransform = imageTransform,
            IsHitTestVisible = false
        };
        Canvas.SetLeft(imageView, (ViewportSize - imgW) / 2.0);
        Canvas.SetTop(imageView, (ViewportSize - imgH) / 2.0);

        var imageCanvas = new Canvas
        {
            Width = ViewportSize,
            Height = ViewportSize,
            IsHitTestVisible = false
        };
        imageCanvas.Children.Add(imageView);

        // Outer scrim outside the 1:1 crop square.
        var outerScrimGroup = new GeometryGroup { FillRule = FillRule.EvenOdd };
        outerScrimGroup.Children.Add(new RectangleGeometry { Rect = new Rect(0, 0, ViewportSize, ViewportSize) });
        outerScrimGroup.Children.Add(new RectangleGeometry { Rect = new Rect(CropMargin, CropMargin, CropSize, CropSize) });
        var outerScrim = new Microsoft.UI.Xaml.Shapes.Path
        {
            Data = outerScrimGroup,
            Fill = new SolidColorBrush(Color.FromArgb(0xAD, 0x00, 0x00, 0x00)),
            IsHitTestVisible = false
        };

        // Subtle secondary scrim in the four square corners outside the circular avatar silhouette.
        var cornerScrimGroup = new GeometryGroup { FillRule = FillRule.EvenOdd };
        cornerScrimGroup.Children.Add(new RectangleGeometry { Rect = new Rect(CropMargin, CropMargin, CropSize, CropSize) });
        cornerScrimGroup.Children.Add(new EllipseGeometry
        {
            Center = new Point(ViewportSize / 2.0, ViewportSize / 2.0),
            RadiusX = CropSize / 2.0,
            RadiusY = CropSize / 2.0
        });
        var cornerScrim = new Microsoft.UI.Xaml.Shapes.Path
        {
            Data = cornerScrimGroup,
            Fill = new SolidColorBrush(Color.FromArgb(0x5A, 0x00, 0x00, 0x00)),
            IsHitTestVisible = false
        };

        // Rule-of-thirds guide lines shown while dragging.
        var gridCanvas = new Canvas
        {
            Width = ViewportSize,
            Height = ViewportSize,
            Opacity = 0.0,
            IsHitTestVisible = false
        };
        var gridLineBrush = new SolidColorBrush(Color.FromArgb(0x55, 0xFF, 0xFF, 0xFF));
        for (int i = 1; i <= 2; i++)
        {
            double pos = CropMargin + CropSize * i / 3.0;
            gridCanvas.Children.Add(new Line
            {
                X1 = pos,
                Y1 = CropMargin,
                X2 = pos,
                Y2 = CropMargin + CropSize,
                Stroke = gridLineBrush,
                StrokeThickness = 0.8
            });
            gridCanvas.Children.Add(new Line
            {
                X1 = CropMargin,
                Y1 = pos,
                X2 = CropMargin + CropSize,
                Y2 = pos,
                Stroke = gridLineBrush,
                StrokeThickness = 0.8
            });
        }

        // Crisp 1:1 square guide + circular avatar outline + corner brackets.
        var squareOutline = new Border
        {
            Width = CropSize,
            Height = CropSize,
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            BorderBrush = new SolidColorBrush(Color.FromArgb(0x66, 0xFF, 0xFF, 0xFF)),
            BorderThickness = new Thickness(1),
            IsHitTestVisible = false
        };

        var circleOutline = new Ellipse
        {
            Width = CropSize,
            Height = CropSize,
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            Stroke = new SolidColorBrush(Color.FromArgb(0xE8, 0xFF, 0xFF, 0xFF)),
            StrokeThickness = 1.5,
            IsHitTestVisible = false
        };

        var cornerBrackets = BuildCornerBracketsOverlay();

        var viewport = new CursorLockGrid
        {
            Width = ViewportSize,
            Height = ViewportSize,
            Background = new SolidColorBrush(Color.FromArgb(0xFF, 0x0F, 0x12, 0x18)),
            Clip = new RectangleGeometry { Rect = new Rect(0, 0, ViewportSize, ViewportSize) },
            IsDoubleTapEnabled = true,
            CustomCursor = InputSystemCursor.Create(InputSystemCursorShape.SizeAll)
        };
        viewport.Children.Add(imageCanvas);
        viewport.Children.Add(outerScrim);
        viewport.Children.Add(cornerScrim);
        viewport.Children.Add(gridCanvas);
        viewport.Children.Add(squareOutline);
        viewport.Children.Add(circleOutline);
        viewport.Children.Add(cornerBrackets);

        var viewportFrame = new Border
        {
            Width = ViewportSize,
            Height = ViewportSize,
            CornerRadius = new CornerRadius(10),
            HorizontalAlignment = HorizontalAlignment.Center,
            BorderThickness = new Thickness(1),
            BorderBrush = Application.Current.Resources["CardStrokeColorDefaultBrush"] as Brush,
            Child = viewport
        };

        var zoomSlider = new Slider
        {
            Minimum = MinZoom,
            Maximum = MaxZoom,
            StepFrequency = 0.02,
            Value = 1.0,
            IsThumbToolTipEnabled = false,
            VerticalAlignment = VerticalAlignment.Center
        };

        void ApplyVisualTransform()
        {
            ClampOffset();
            double totalScale = GetBaseScale() * zoom;
            imageTransform.ScaleX = totalScale;
            imageTransform.ScaleY = totalScale;
            imageTransform.Rotation = quarterTurns * 90.0;
            imageTransform.TranslateX = offsetX;
            imageTransform.TranslateY = offsetY;

            syncingSlider = true;
            zoomSlider.Value = zoom;
            syncingSlider = false;
        }

        void ZoomAroundViewportPoint(double nextZoom, Point viewportPoint)
        {
            double clampedZoom = Math.Clamp(nextZoom, MinZoom, MaxZoom);
            if (Math.Abs(clampedZoom - zoom) < 0.0005) return;
            double ratio = clampedZoom / zoom;
            double fx = viewportPoint.X - ViewportSize / 2.0;
            double fy = viewportPoint.Y - ViewportSize / 2.0;
            offsetX = fx - (fx - offsetX) * ratio;
            offsetY = fy - (fy - offsetY) * ratio;
            zoom = clampedZoom;
            ApplyVisualTransform();
        }

        viewport.PointerPressed += (_, e) =>
        {
            PointerPoint pt = e.GetCurrentPoint(viewport);
            if (pt.PointerDeviceType == PointerDeviceType.Mouse && !pt.Properties.IsLeftButtonPressed)
                return;
            dragging = true;
            dragStartPoint = pt.Position;
            dragStartOffsetX = offsetX;
            dragStartOffsetY = offsetY;
            gridCanvas.Opacity = 1.0;
            viewport.CapturePointer(e.Pointer);
            e.Handled = true;
        };

        viewport.PointerMoved += (_, e) =>
        {
            if (!dragging) return;
            Point pos = e.GetCurrentPoint(viewport).Position;
            offsetX = dragStartOffsetX + (pos.X - dragStartPoint.X);
            offsetY = dragStartOffsetY + (pos.Y - dragStartPoint.Y);
            ApplyVisualTransform();
            e.Handled = true;
        };

        void EndDrag(Pointer? pointer)
        {
            if (!dragging) return;
            dragging = false;
            gridCanvas.Opacity = 0.0;
            if (pointer != null)
            {
                viewport.ReleasePointerCapture(pointer);
            }
        }

        viewport.PointerReleased += (_, e) =>
        {
            EndDrag(e.Pointer);
            e.Handled = true;
        };
        viewport.PointerCanceled += (_, e) => EndDrag(e.Pointer);
        viewport.PointerCaptureLost += (_, _) => EndDrag(null);

        viewport.PointerWheelChanged += (_, e) =>
        {
            PointerPoint pt = e.GetCurrentPoint(viewport);
            int delta = pt.Properties.MouseWheelDelta;
            if (delta == 0) return;
            double factor = delta > 0 ? 1.12 : 1.0 / 1.12;
            ZoomAroundViewportPoint(zoom * factor, pt.Position);
            e.Handled = true;
        };

        viewport.DoubleTapped += (_, e) =>
        {
            if (zoom > 1.05)
            {
                zoom = 1.0;
                offsetX = 0.0;
                offsetY = 0.0;
                ApplyVisualTransform();
            }
            else
            {
                ZoomAroundViewportPoint(2.2, e.GetPosition(viewport));
            }
            e.Handled = true;
        };

        zoomSlider.ValueChanged += (_, e) =>
        {
            if (syncingSlider) return;
            ZoomAroundViewportPoint(e.NewValue, new Point(ViewportSize / 2.0, ViewportSize / 2.0));
        };

        var rotateBtn = new Button
        {
            Padding = new Thickness(10, 6, 10, 6),
            CornerRadius = new CornerRadius(6),
            Content = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 6,
                Children =
                {
                    new FontIcon { Glyph = "\uE7AD", FontSize = 13 },
                    new TextBlock
                    {
                        Text = LocalizationService.GetString("Acc_AvatarCropRotateBtn"),
                        FontSize = 12.5,
                        VerticalAlignment = VerticalAlignment.Center
                    }
                }
            }
        };
        rotateBtn.Click += (_, _) =>
        {
            quarterTurns = (quarterTurns + 1) % 4;
            (offsetX, offsetY) = (-offsetY, offsetX);
            ApplyVisualTransform();
        };

        var resetBtn = new Button
        {
            Padding = new Thickness(10, 6, 10, 6),
            CornerRadius = new CornerRadius(6),
            Content = LocalizationService.GetString("Acc_AvatarCropResetBtn"),
            FontSize = 12.5
        };
        resetBtn.Click += (_, _) =>
        {
            quarterTurns = 0;
            zoom = 1.0;
            offsetX = 0.0;
            offsetY = 0.0;
            ApplyVisualTransform();
        };

        var zoomRow = new Grid { ColumnSpacing = 10 };
        zoomRow.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        zoomRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        zoomRow.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

        var zoomOutIcon = new FontIcon
        {
            Glyph = "\uE71F",
            FontSize = 13,
            VerticalAlignment = VerticalAlignment.Center,
            Foreground = Application.Current.Resources["TextFillColorSecondaryBrush"] as Brush
        };
        var zoomInIcon = new FontIcon
        {
            Glyph = "\uE8A3",
            FontSize = 13,
            VerticalAlignment = VerticalAlignment.Center,
            Foreground = Application.Current.Resources["TextFillColorSecondaryBrush"] as Brush
        };
        Grid.SetColumn(zoomOutIcon, 0);
        Grid.SetColumn(zoomSlider, 1);
        Grid.SetColumn(zoomInIcon, 2);
        zoomRow.Children.Add(zoomOutIcon);
        zoomRow.Children.Add(zoomSlider);
        zoomRow.Children.Add(zoomInIcon);

        var toolsRow = new Grid { ColumnSpacing = 12 };
        toolsRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        toolsRow.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        toolsRow.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

        var hintText = new TextBlock
        {
            Text = LocalizationService.GetString("Acc_AvatarCropHint"),
            FontSize = 12,
            TextWrapping = TextWrapping.Wrap,
            VerticalAlignment = VerticalAlignment.Center,
            Foreground = Application.Current.Resources["TextFillColorSecondaryBrush"] as Brush
        };
        Grid.SetColumn(hintText, 0);
        Grid.SetColumn(rotateBtn, 1);
        Grid.SetColumn(resetBtn, 2);
        toolsRow.Children.Add(hintText);
        toolsRow.Children.Add(rotateBtn);
        toolsRow.Children.Add(resetBtn);

        var rootPanel = new StackPanel
        {
            Spacing = 12,
            Width = 340
        };
        rootPanel.Children.Add(viewportFrame);
        rootPanel.Children.Add(zoomRow);
        rootPanel.Children.Add(toolsRow);

        ApplyVisualTransform();

        string? encodedDataUri = null;
        bool confirmed = false;

        var dialog = new ContentDialog
        {
            XamlRoot = xamlRoot,
            RequestedTheme = theme,
            Title = LocalizationService.GetString("Acc_AvatarCropTitle"),
            Content = rootPanel,
            PrimaryButtonText = LocalizationService.GetString("Acc_AvatarCropConfirmBtn"),
            CloseButtonText = LocalizationService.GetString("Dialog_Cancel"),
            DefaultButton = ContentDialogButton.Primary
        };

        dialog.PrimaryButtonClick += async (_, args) =>
        {
            var deferral = args.GetDeferral();
            try
            {
                double baseScale = GetBaseScale();
                double totalScale = baseScale * zoom;
                int finalTurns = quarterTurns;
                double finalOffsetX = offsetX;
                double finalOffsetY = offsetY;

                byte[] croppedBgra = await Task.Run(() => RenderCroppedBgra(
                    bgraPixels,
                    imgW,
                    imgH,
                    finalTurns,
                    totalScale,
                    finalOffsetX,
                    finalOffsetY,
                    (int)targetDimension));

                encodedDataUri = await EncodeBgraToJpegDataUriAsync(
                    croppedBgra,
                    targetDimension,
                    maxCompressedBytes);
                confirmed = true;
            }
            finally
            {
                deferral.Complete();
            }
        };

        await dialog.ShowAsync();
        return new AvatarCropResult(confirmed, DecodeFailed: false, DataUri: encodedDataUri);
    }

    private static Canvas BuildCornerBracketsOverlay()
    {
        var canvas = new Canvas
        {
            Width = ViewportSize,
            Height = ViewportSize,
            IsHitTestVisible = false
        };
        const double len = 16.0;
        double left = CropMargin;
        double top = CropMargin;
        double right = CropMargin + CropSize;
        double bottom = CropMargin + CropSize;
        var brush = new SolidColorBrush(Colors.White);

        void AddBracket(double x1, double y1, double cx, double cy, double x2, double y2)
        {
            var poly = new Polyline
            {
                Stroke = brush,
                StrokeThickness = 2.4,
                StrokeLineJoin = PenLineJoin.Miter,
                StrokeStartLineCap = PenLineCap.Square,
                StrokeEndLineCap = PenLineCap.Square,
                Points =
                {
                    new Point(x1, y1),
                    new Point(cx, cy),
                    new Point(x2, y2)
                }
            };
            canvas.Children.Add(poly);
        }

        AddBracket(left, top + len, left, top, left + len, top);
        AddBracket(right - len, top, right, top, right, top + len);
        AddBracket(left, bottom - len, left, bottom, left + len, bottom);
        AddBracket(right - len, bottom, right, bottom, right, bottom - len);
        return canvas;
    }

    private static async Task<(int Width, int Height, byte[] Pixels)?> LoadOrientedPixelsAsync(string filePath)
    {
        try
        {
            StorageFile file = await StorageFile.GetFileFromPathAsync(filePath);
            using IRandomAccessStream inputStream = await file.OpenReadAsync();
            BitmapDecoder decoder = await BitmapDecoder.CreateAsync(inputStream);

            uint rawW = decoder.PixelWidth;
            uint rawH = decoder.PixelHeight;
            if (rawW == 0 || rawH == 0) return null;

            var transform = new BitmapTransform
            {
                InterpolationMode = BitmapInterpolationMode.Fant
            };

            uint maxRaw = Math.Max(rawW, rawH);
            if (maxRaw > MaxDecodeDimension)
            {
                double factor = (double)MaxDecodeDimension / maxRaw;
                transform.ScaledWidth = Math.Max(1u, (uint)Math.Round(rawW * factor));
                transform.ScaledHeight = Math.Max(1u, (uint)Math.Round(rawH * factor));
            }

            using SoftwareBitmap softBmp = await decoder.GetSoftwareBitmapAsync(
                BitmapPixelFormat.Bgra8,
                BitmapAlphaMode.Premultiplied,
                transform,
                ExifOrientationMode.RespectExifOrientation,
                ColorManagementMode.DoNotColorManage);

            int width = softBmp.PixelWidth;
            int height = softBmp.PixelHeight;
            if (width <= 0 || height <= 0) return null;

            byte[] pixels = new byte[width * height * 4];
            softBmp.CopyToBuffer(pixels.AsBuffer());
            return (width, height, pixels);
        }
        catch
        {
            return null;
        }
    }

    private static byte[] RenderCroppedBgra(
        byte[] srcBgra,
        int srcW,
        int srcH,
        int quarterTurns,
        double totalScale,
        double offsetX,
        double offsetY,
        int outputSize)
    {
        byte[] dst = new byte[outputSize * outputSize * 4];
        double cropPixelStep = CropSize / outputSize;
        double srcStep = cropPixelStep / Math.Max(totalScale, 1e-6);
        int samplesPerAxis = Math.Clamp((int)Math.Ceiling(srcStep), 1, 6);
        double invSampleCount = 1.0 / (samplesPerAxis * samplesPerAxis);
        double halfCrop = CropSize / 2.0;
        double halfSrcW = srcW / 2.0;
        double halfSrcH = srcH / 2.0;
        double invScale = 1.0 / Math.Max(totalScale, 1e-6);
        int turns = ((quarterTurns % 4) + 4) % 4;

        for (int oy = 0; oy < outputSize; oy++)
        {
            int dstRow = oy * outputSize * 4;
            for (int ox = 0; ox < outputSize; ox++)
            {
                double sumB = 0.0;
                double sumG = 0.0;
                double sumR = 0.0;

                for (int sy = 0; sy < samplesPerAxis; sy++)
                {
                    double v = (oy + (sy + 0.5) / samplesPerAxis) * cropPixelStep - halfCrop;
                    double ry = v - offsetY;

                    for (int sx = 0; sx < samplesPerAxis; sx++)
                    {
                        double u = (ox + (sx + 0.5) / samplesPerAxis) * cropPixelStep - halfCrop;
                        double rx = u - offsetX;

                        double rotBackX;
                        double rotBackY;
                        switch (turns)
                        {
                            case 1:
                                rotBackX = ry;
                                rotBackY = -rx;
                                break;
                            case 2:
                                rotBackX = -rx;
                                rotBackY = -ry;
                                break;
                            case 3:
                                rotBackX = -ry;
                                rotBackY = rx;
                                break;
                            default:
                                rotBackX = rx;
                                rotBackY = ry;
                                break;
                        }

                        double srcX = rotBackX * invScale + halfSrcW - 0.5;
                        double srcY = rotBackY * invScale + halfSrcH - 0.5;

                        SamplePremulOverWhiteBilinear(
                            srcBgra,
                            srcW,
                            srcH,
                            srcX,
                            srcY,
                            out double b,
                            out double g,
                            out double r);
                        sumB += b;
                        sumG += g;
                        sumR += r;
                    }
                }

                int dstIdx = dstRow + ox * 4;
                dst[dstIdx] = (byte)Math.Clamp((int)Math.Round(sumB * invSampleCount), 0, 255);
                dst[dstIdx + 1] = (byte)Math.Clamp((int)Math.Round(sumG * invSampleCount), 0, 255);
                dst[dstIdx + 2] = (byte)Math.Clamp((int)Math.Round(sumR * invSampleCount), 0, 255);
                dst[dstIdx + 3] = 255;
            }
        }

        return dst;
    }

    private static void SamplePremulOverWhiteBilinear(
        byte[] srcBgra,
        int srcW,
        int srcH,
        double x,
        double y,
        out double b,
        out double g,
        out double r)
    {
        double clampedX = Math.Clamp(x, 0.0, srcW - 1.0);
        double clampedY = Math.Clamp(y, 0.0, srcH - 1.0);
        int x0 = (int)Math.Floor(clampedX);
        int y0 = (int)Math.Floor(clampedY);
        int x1 = Math.Min(x0 + 1, srcW - 1);
        int y1 = Math.Min(y0 + 1, srcH - 1);
        double fx = clampedX - x0;
        double fy = clampedY - y0;

        double w00 = (1.0 - fx) * (1.0 - fy);
        double w10 = fx * (1.0 - fy);
        double w01 = (1.0 - fx) * fy;
        double w11 = fx * fy;

        int i00 = (y0 * srcW + x0) * 4;
        int i10 = (y0 * srcW + x1) * 4;
        int i01 = (y1 * srcW + x0) * 4;
        int i11 = (y1 * srcW + x1) * 4;

        double pb = srcBgra[i00] * w00 + srcBgra[i10] * w10 + srcBgra[i01] * w01 + srcBgra[i11] * w11;
        double pg = srcBgra[i00 + 1] * w00 + srcBgra[i10 + 1] * w10 + srcBgra[i01 + 1] * w01 + srcBgra[i11 + 1] * w11;
        double pr = srcBgra[i00 + 2] * w00 + srcBgra[i10 + 2] * w10 + srcBgra[i01 + 2] * w01 + srcBgra[i11 + 2] * w11;
        double pa = srcBgra[i00 + 3] * w00 + srcBgra[i10 + 3] * w10 + srcBgra[i01 + 3] * w01 + srcBgra[i11 + 3] * w11;

        double invAlpha = 255.0 - pa;
        b = Math.Clamp(pb + invAlpha, 0.0, 255.0);
        g = Math.Clamp(pg + invAlpha, 0.0, 255.0);
        r = Math.Clamp(pr + invAlpha, 0.0, 255.0);
    }

    private static async Task<string?> EncodeBgraToJpegDataUriAsync(
        byte[] bgraPixels,
        uint dimension,
        int maxCompressedBytes)
    {
        try
        {
            float[] qualities = [0.85f, 0.72f, 0.56f, 0.42f];
            foreach (float q in qualities)
            {
                using var outStream = new InMemoryRandomAccessStream();
                var propSet = new BitmapPropertySet
                {
                    { "ImageQuality", new BitmapTypedValue(q, PropertyType.Single) }
                };
                BitmapEncoder encoder = await BitmapEncoder.CreateAsync(
                    BitmapEncoder.JpegEncoderId,
                    outStream,
                    propSet);
                encoder.SetPixelData(
                    BitmapPixelFormat.Bgra8,
                    BitmapAlphaMode.Ignore,
                    dimension,
                    dimension,
                    96,
                    96,
                    bgraPixels);
                await encoder.FlushAsync();

                if (outStream.Size <= (ulong)maxCompressedBytes)
                {
                    byte[] encoded = new byte[outStream.Size];
                    outStream.Seek(0);
                    await outStream.ReadAsync(
                        encoded.AsBuffer(),
                        (uint)encoded.Length,
                        InputStreamOptions.None);
                    return "data:image/jpeg;base64," + Convert.ToBase64String(encoded);
                }
            }

            return null;
        }
        catch
        {
            return null;
        }
    }
}
