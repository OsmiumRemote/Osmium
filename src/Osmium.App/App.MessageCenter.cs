using Microsoft.Windows.AppNotifications;
using Microsoft.Windows.AppNotifications.Builder;
using Osmium.App.Services;

namespace Osmium.App;

public partial class App
{
    internal MessageCenterService? MessageCenter { get; private set; }
    private AppNotificationManager? _notificationManager;

    private void InitializeMessageCenter(MainWindow window)
    {
        try
        {
            var manager = AppNotificationManager.Default;
            if (AppNotificationManager.IsSupported())
            {
                manager.NotificationInvoked += OnMessageNotificationInvoked;
                manager.Register();
                _notificationManager = manager;
            }
        }
        catch
        {
        }
        MessageCenter = new MessageCenterService(Engine.AccountService.GetServiceBaseUri,
            Engine.SettingsService.Settings, () => Engine.SettingsService.SaveSettings(), message =>
            {
                try
                {
                    if (_notificationManager is { } manager)
                    {
                        manager.Show(new AppNotificationBuilder().AddText(message.Title).AddText(message.Preview).BuildNotification());
                        return;
                    }
                }
                catch
                {
                }
                window.ShowMessageNotification(message.Title, message.Preview);
            });
        MessageCenter.Changed += window.UpdateMessageCenterBadge;
        Engine.Signaling.MessageCenterChanged += OnMessageCenterChanged;
        _ = MessageCenter.RefreshAsync();
    }

    private void OnMessageCenterChanged() =>
        MainWindowInstance?.DispatcherQueue.TryEnqueue(() => _ = MessageCenter?.RefreshAsync(queueIfBusy: true));

    private void OnMessageNotificationInvoked(AppNotificationManager sender, AppNotificationActivatedEventArgs args)
    {
        MainWindowInstance?.DispatcherQueue.TryEnqueue(() =>
        {
            MainWindowInstance?.RestoreFromTray();
            MainWindowInstance?.OpenMessageCenter();
        });
    }

    private void StopMessageCenter(MainWindow window)
    {
        Engine.Signaling.MessageCenterChanged -= OnMessageCenterChanged;
        window.CloseMessagePreviews();
        if (MessageCenter is { } center)
        {
            center.Changed -= window.UpdateMessageCenterBadge;
            center.Dispose();
            MessageCenter = null;
        }
        if (_notificationManager is { } manager)
        {
            manager.NotificationInvoked -= OnMessageNotificationInvoked;
            try { manager.Unregister(); } catch { }
            _notificationManager = null;
        }
    }
}
