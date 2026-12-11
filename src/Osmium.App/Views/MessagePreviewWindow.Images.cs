using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Media.Imaging;
using Osmium.App.Services;
using Osmium.Core.Network;
using Windows.Storage.Streams;
using Windows.UI.ViewManagement;

namespace Osmium.App.Views;

internal sealed partial class MessagePreviewWindow
{
    private static readonly SemaphoreSlim ImageSlots = new(3);
    private static readonly HttpClient Images = new(new HttpClientHandler
    {
        UseCookies = false,
        MaxAutomaticRedirections = 3,
        Proxy = LocalProxyPolicy.Instance
    })
    {
        MaxResponseContentBufferSize = 16 * 1024 * 1024,
        Timeout = TimeSpan.FromSeconds(45)
    };

    private Grid CreateImagePreview(Uri uri, string description, CancellationToken token)
    {
        var skeleton = new Border
        {
            Height = 200,
            VerticalAlignment = VerticalAlignment.Top,
            CornerRadius = new CornerRadius(8),
            Background = (Brush)Application.Current.Resources["OsmiumSubtlePillBrush"]
        };
        var image = new Image
        {
            MaxHeight = 520,
            Stretch = Stretch.Uniform,
            HorizontalAlignment = HorizontalAlignment.Left,
            VerticalAlignment = VerticalAlignment.Top,
            Opacity = 0
        };
        AutomationProperties.SetName(image, description);
        var fallback = new TextBlock
        {
            Text = string.IsNullOrWhiteSpace(description)
                ? LocalizationService.GetString("MessageCenter_ImageFailed")
                : description,
            FontFamily = _font,
            TextWrapping = TextWrapping.Wrap,
            Visibility = Visibility.Collapsed
        };
        var preview = new Grid { MaxWidth = 640, Children = { image, skeleton, fallback } };
        Storyboard? pulse = null;

        void StopPulse()
        {
            pulse?.Stop();
            pulse = null;
        }

        void CompleteImage(bool loaded)
        {
            StopPulse();
            image.ImageOpened -= OnImageOpened;
            image.ImageFailed -= OnImageFailed;
            if (token.IsCancellationRequested) return;

            skeleton.Visibility = Visibility.Collapsed;
            if (loaded)
            {
                image.Opacity = 1;
            }
            else
            {
                image.Visibility = Visibility.Collapsed;
                fallback.Visibility = Visibility.Visible;
            }
        }

        void OnImageOpened(object sender, RoutedEventArgs args) => CompleteImage(loaded: true);
        void OnImageFailed(object sender, ExceptionRoutedEventArgs args) => CompleteImage(loaded: false);

        async void OnLoaded(object sender, RoutedEventArgs args)
        {
            preview.Loaded -= OnLoaded;
            if (token.IsCancellationRequested) return;

            if (new UISettings().AnimationsEnabled)
            {
                image.OpacityTransition = new ScalarTransition { Duration = TimeSpan.FromMilliseconds(180) };
                pulse = CreateImageLoadingPulse(skeleton);
                pulse.Begin();
            }

            try
            {
                await LoadImageSourceAsync(image, uri, token);
            }
            catch
            {
                CompleteImage(loaded: false);
            }
        }

        image.ImageOpened += OnImageOpened;
        image.ImageFailed += OnImageFailed;
        preview.Loaded += OnLoaded;
        preview.Unloaded += (_, _) => StopPulse();
        return preview;
    }

    private static Storyboard CreateImageLoadingPulse(UIElement skeleton)
    {
        var animation = new DoubleAnimation
        {
            From = 0.45,
            To = 1,
            Duration = new Duration(TimeSpan.FromMilliseconds(850)),
            EasingFunction = new SineEase { EasingMode = EasingMode.EaseInOut },
            AutoReverse = true,
            RepeatBehavior = RepeatBehavior.Forever
        };
        Storyboard.SetTarget(animation, skeleton);
        Storyboard.SetTargetProperty(animation, "Opacity");
        return new Storyboard { Children = { animation } };
    }

    private static async Task LoadImageSourceAsync(Image image, Uri uri, CancellationToken token)
    {
        await ImageSlots.WaitAsync(token);
        try
        {
            using var response = await Images.GetAsync(uri, token);
            response.EnsureSuccessStatusCode();
            var data = await response.Content.ReadAsByteArrayAsync(token);
            using var input = new InMemoryRandomAccessStream();
            using var writer = new DataWriter(input);
            writer.WriteBytes(data);
            await writer.StoreAsync();
            writer.DetachStream();
            input.Seek(0);
            token.ThrowIfCancellationRequested();
            var bitmap = new BitmapImage { DecodePixelWidth = 1280 };
            image.Source = bitmap;
            await bitmap.SetSourceAsync(input);
        }
        finally
        {
            ImageSlots.Release();
        }
    }
}
