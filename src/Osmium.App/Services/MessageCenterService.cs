using System.Net.Http.Json;
using System.Text.Json;
using Osmium.Core.Models;
using Osmium.Core.Network;

namespace Osmium.App.Services;

internal sealed record InboxMessage(long Id, string Title, string Preview, long PublishedAt);
internal sealed record MessageRun(string Text, bool Bold, bool Italic, bool Code, string? Link, string? Image);
internal sealed record MessageBlock(string Kind, int Level, int Indent, string? Marker, List<MessageRun> Runs);
internal sealed record MessageDocument(long Id, string Title, long PublishedAt, List<MessageBlock> Blocks);

internal sealed class MessageCenterService(
    Func<Uri> getBaseUri, OsmiumSettings settings, Action saveSettings, Action<InboxMessage> notify) : IDisposable
{
    private const string Path = "/api/message-center";
    private sealed record Envelope<T>(bool Ok, T? Data);
    private sealed record Page(List<InboxMessage> Items, long LatestId, long? NextBefore);

    private static readonly HttpClient Client = new(new HttpClientHandler
    {
        AllowAutoRedirect = false,
        UseCookies = false,
        Proxy = LocalProxyPolicy.Instance
    })
    {
        Timeout = TimeSpan.FromSeconds(10),
        MaxResponseContentBufferSize = 160 * 1024
    };

    private readonly CancellationTokenSource _lifetime = new();
    private Task? _refreshTask;
    private Uri? _origin;
    private MessageCenterReadState _read = new();
    private long _latest;
    private bool _queued;
    private bool _acknowledge;
    private bool _disposed;
    private long? _before;

    public IReadOnlyList<InboxMessage> Messages { get; private set; } = [];
    public bool HasNew => _latest > _read.SeenThrough;
    public bool HasMore => _before.HasValue;
    public bool CanMarkAllRead => !_disposed && _latest > _read.ReadThrough && (HasMore || Messages.Any(IsUnread));
    public bool HasLoaded { get; private set; }
    public bool Failed { get; private set; }
    public event Action? Changed;

    public bool IsUnread(InboxMessage message) =>
        message.Id > _read.ReadThrough && !_read.ReadIds.Contains(message.Id);

    public void MarkAllRead()
    {
        if (!CanMarkAllRead) return;
        _read.ReadThrough = _latest;
        _read.SeenThrough = Math.Max(_read.SeenThrough, _latest);
        _read.ReadIds.RemoveWhere(id => id <= _read.ReadThrough);
        saveSettings();
        Changed?.Invoke();
    }

    public Task EnterAsync()
    {
        if (_disposed) return Task.CompletedTask;
        _acknowledge = true;
        MarkInboxSeen();
        return RefreshAsync();
    }

    public void MarkInboxSeen()
    {
        if (!_disposed && Acknowledge()) Changed?.Invoke();
    }

    public Task RefreshAsync(bool queueIfBusy = false)
    {
        if (_disposed) return Task.CompletedTask;
        if (_refreshTask is { } pending)
        {
            _queued |= queueIfBusy;
            return pending;
        }

        _queued = true;
        return _refreshTask = DrainAsync();
    }

    private async Task DrainAsync()
    {
        await Task.Yield();
        try
        {
            while (_queued && !_disposed)
            {
                _queued = false;
                try
                {
                    var origin = new Uri(getBaseUri().GetLeftPart(UriPartial.Authority));
                    if (_origin != origin)
                    {
                        _origin = origin;
                        _latest = 0;
                        _before = null;
                        Messages = [];
                        if (!settings.MessageCenterReadStates.TryGetValue(origin.AbsoluteUri, out var prior))
                            settings.MessageCenterReadStates[origin.AbsoluteUri] = prior = new();
                        _read = prior;
                    }
                    var page = await GetAsync<Page>(origin, Path, _lifetime.Token);
                    if (_disposed) return;
                    Messages = page.Items;
                    _latest = page.LatestId;
                    _before = page.NextBefore;
                    if (_acknowledge)
                    {
                        Acknowledge();
                        _acknowledge = false;
                    }
                    if (_latest > _read.NotifiedThrough && Messages.FirstOrDefault() is { } newest)
                    {
                        _read.NotifiedThrough = _latest;
                        saveSettings();
                        notify(newest);
                    }
                    Failed = false;
                }
                catch (Exception error) when (error is HttpRequestException or JsonException or
                    OperationCanceledException or InvalidDataException or UriFormatException)
                {
                    Failed = true;
                }
                HasLoaded = true;
                Changed?.Invoke();
            }
        }
        finally
        {
            _refreshTask = null;
        }
    }

    private bool Acknowledge()
    {
        if (_latest <= _read.SeenThrough) return false;
        _read.SeenThrough = _latest;
        saveSettings();
        return true;
    }

    public async Task LoadMoreAsync()
    {
        if (_disposed || _origin is not { } origin || _before is not long before) return;
        var page = await GetAsync<Page>(origin, $"{Path}?before={before}", _lifetime.Token);
        if (_disposed || origin != _origin || before != _before) return;
        Messages = [.. Messages, .. page.Items];
        _before = page.NextBefore;
        Changed?.Invoke();
    }

    public async Task<MessageDocument> OpenAsync(InboxMessage message, CancellationToken token)
    {
        var origin = _origin ?? throw new InvalidDataException();
        var document = await GetAsync<MessageDocument>(origin, $"{Path}/{message.Id}", token);
        if (_disposed || origin != _origin || message.Id != document.Id) throw new InvalidDataException();
        if (message.Id > _read.ReadThrough && _read.ReadIds.Add(message.Id))
        {
            saveSettings();
            Changed?.Invoke();
        }
        return document;
    }

    private static async Task<T> GetAsync<T>(Uri origin, string path, CancellationToken token) where T : class
    {
        using var request = new HttpRequestMessage(HttpMethod.Get, new Uri(origin, path));
        request.Headers.TryAddWithoutValidation("X-Client-Version", AppVersionInfo.Current);
        using var response = await Client.SendAsync(request, token);
        response.EnsureSuccessStatusCode();
        var payload = await response.Content.ReadFromJsonAsync<Envelope<T>>(cancellationToken: token);
        return payload is { Ok: true, Data: { } data } ? data : throw new InvalidDataException();
    }

    public void Dispose()
    {
        _disposed = true;
        _lifetime.Cancel();
        _lifetime.Dispose();
    }
}
