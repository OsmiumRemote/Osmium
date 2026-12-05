using System.Buffers.Binary;
using System.Collections.Concurrent;
using System.Net;
using System.Net.Sockets;
using System.Text;
using Command = Osmium.Core.Network.PortMappingWire.Command;

namespace Osmium.Core.Network;

public sealed record PortMappingRule(
    Guid Id, string DeviceId, string Name, int LocalPort, string TargetAddress, int TargetPort);

public sealed class PortMappingClient : IDisposable
{
    private sealed class Mapping(PortMappingRule rule, uint id, CancellationToken lifetime)
    {
        internal readonly PortMappingRule Rule = rule;
        internal readonly uint Id = id;
        internal readonly TcpListener Listener = new(IPAddress.Loopback, rule.LocalPort);
        internal readonly CancellationTokenSource Stop = CancellationTokenSource.CreateLinkedTokenSource(lifetime);
        internal readonly TaskCompletionSource<int> Approval = new(TaskCreationOptions.RunContinuationsAsynchronously);
        internal volatile bool Listening;
    }

    private sealed class Connection(Mapping mapping, TcpClient socket)
    {
        internal readonly Mapping Mapping = mapping;
        internal readonly TcpClient Socket = socket;
        internal readonly TaskCompletionSource<bool> Ready = new(TaskCreationOptions.RunContinuationsAsynchronously);
        internal readonly TaskCompletionSource<bool> RemoteEnd = new(TaskCreationOptions.RunContinuationsAsynchronously);
    }

    private readonly AuxTransferChannel _channel;
    private readonly CancellationTokenSource _stop = new();
    private readonly ConcurrentDictionary<Guid, Mapping> _mappings = new();
    private readonly ConcurrentDictionary<uint, Connection> _connections = new();
    private readonly SemaphoreSlim _connectionSlots = new(16, 16);
    private int _nextId;

    public PortMappingClient(AuxTransferChannel channel)
    {
        _channel = channel;
        channel.PortPacketReceived = ReceiveAsync;
    }

    public bool IsEnabled(Guid rule) =>
        _mappings.TryGetValue(rule, out var mapping) && mapping.Listening;

    public bool IsPending(Guid rule) =>
        _mappings.TryGetValue(rule, out var mapping) && !mapping.Listening;

    public static bool IsTargetAddress(string value) =>
        value.Length <= 253 && (IPAddress.TryParse(value, out _) ||
        Uri.CheckHostName(value) == UriHostNameType.Dns);

    public async Task<string?> StartAsync(PortMappingRule rule)
    {
        if (rule.LocalPort is < 1 or > 65535 || rule.TargetPort is < 1 or > 65535 ||
            !IsTargetAddress(rule.TargetAddress))
            return "请输入有效的地址和端口。";
        if (_stop.IsCancellationRequested) return "远程会话已结束。";
        var mapping = new Mapping(rule, NextId(), _stop.Token);
        CancellationToken cancellation = mapping.Stop.Token;
        if (!_mappings.TryAdd(rule.Id, mapping))
        {
            mapping.Stop.Dispose();
            return "这条规则正在使用。";
        }

        try
        {
            var address = Encoding.UTF8.GetBytes(rule.TargetAddress);
            var target = new byte[2 + address.Length];
            BinaryPrimitives.WriteUInt16LittleEndian(target, (ushort)rule.TargetPort);
            address.CopyTo(target, 2);
            if (!await SendAsync(Command.Allow, mapping.Id, target, cancellation).ConfigureAwait(false))
                return "对端不支持端口映射，或当前传输通道不可用。";

            int approval = await mapping.Approval.Task.WaitAsync(TimeSpan.FromSeconds(60), cancellation)
                .ConfigureAwait(false);
            if (approval != 0) return approval == 1 ? "被控端拒绝了此映射。" : "被控端暂时无法启用此映射。";
            cancellation.ThrowIfCancellationRequested();
            mapping.Listener.Start(16);
            mapping.Listening = true;
            if (cancellation.IsCancellationRequested)
            {
                mapping.Listener.Stop();
                return "已关闭映射。";
            }
            _ = AcceptAsync(mapping, cancellation);
            return null;
        }
        catch (SocketException ex)
        {
            return ex.SocketErrorCode == SocketError.AddressAlreadyInUse
                ? "本地端口已被占用。" : "无法监听本地端口。";
        }
        catch (TimeoutException)
        {
            return "等待被控端确认超时。";
        }
        catch (OperationCanceledException)
        {
            return "已关闭映射。";
        }
        finally
        {
            if (!mapping.Listening) Stop(mapping, notifyPeer: true);
        }
    }

    public void Stop(Guid rule)
    {
        if (_mappings.TryGetValue(rule, out var mapping)) Stop(mapping, notifyPeer: true);
    }

    private void Stop(Mapping mapping, bool notifyPeer)
    {
        if (!_mappings.TryRemove(new KeyValuePair<Guid, Mapping>(mapping.Rule.Id, mapping))) return;
        mapping.Stop.Cancel();
        mapping.Listener.Stop();
        foreach (var connection in _connections.Values)
        {
            if (connection.Mapping == mapping) connection.Socket.Dispose();
        }
        mapping.Stop.Dispose();
        if (notifyPeer) _ = SendAsync(Command.Stop, mapping.Id, ReadOnlyMemory<byte>.Empty, _stop.Token);
    }

    private async Task AcceptAsync(Mapping mapping, CancellationToken cancellation)
    {
        try
        {
            while (!cancellation.IsCancellationRequested)
            {
                TcpClient socket = await mapping.Listener.AcceptTcpClientAsync(cancellation).ConfigureAwait(false);
                if (!_connectionSlots.Wait(0))
                {
                    socket.Dispose();
                    continue;
                }
                uint id = NextId();
                var connection = new Connection(mapping, socket);
                _connections[id] = connection;
                _ = RunConnectionAsync(id, connection, cancellation);
            }
        }
        catch (OperationCanceledException) { }
        catch (SocketException) { }
        finally
        {
            Stop(mapping, notifyPeer: true);
        }
    }

    private async Task RunConnectionAsync(uint id, Connection connection, CancellationToken cancellation)
    {
        bool ended = false;
        try
        {
            var mappingId = new byte[4];
            BinaryPrimitives.WriteUInt32LittleEndian(mappingId, connection.Mapping.Id);
            if (!await SendAsync(Command.Open, id, mappingId, cancellation).ConfigureAwait(false) ||
                !await connection.Ready.Task.WaitAsync(TimeSpan.FromSeconds(12), cancellation).ConfigureAwait(false))
                return;

            var stream = connection.Socket.GetStream();
            if (await PortMappingWire.SendSocketAsync(_channel, id, stream, cancellation).ConfigureAwait(false))
                ended = await connection.RemoteEnd.Task.WaitAsync(cancellation).ConfigureAwait(false);
        }
        catch (Exception ex) when (ex is SocketException or IOException or TimeoutException or
            OperationCanceledException or ObjectDisposedException or InvalidOperationException) { }
        finally
        {
            _connections.TryRemove(id, out _);
            connection.Socket.Dispose();
            _connectionSlots.Release();
            if (!ended && !cancellation.IsCancellationRequested)
                _ = SendAsync(Command.Reset, id, ReadOnlyMemory<byte>.Empty, _stop.Token);
        }
    }

    private async Task<bool> ReceiveAsync(byte[] packet)
    {
        if (_stop.IsCancellationRequested || packet.Length < 5) return false;
        var command = (Command)packet[0];
        uint id = BinaryPrimitives.ReadUInt32LittleEndian(packet.AsSpan(1, 4));
        if (command == Command.Allowed && packet.Length == 6)
        {
            var mapping = _mappings.Values.FirstOrDefault(mapping => mapping.Id == id);
            mapping?.Approval.TrySetResult(packet[5]);
            return true;
        }
        if (!_connections.TryGetValue(id, out var connection))
            return command == Command.Reset;

        switch (command)
        {
            case Command.Opened when packet.Length == 6:
                connection.Ready.TrySetResult(packet[5] == 0);
                return true;
            case Command.Data when packet.Length > 5 && connection.Ready.Task.IsCompletedSuccessfully &&
                connection.Ready.Task.Result && !connection.RemoteEnd.Task.IsCompleted:
                try
                {
                    using var write = new CancellationTokenSource(TimeSpan.FromSeconds(12));
                    await connection.Socket.GetStream().WriteAsync(packet.AsMemory(5), write.Token)
                        .ConfigureAwait(false);
                    return true;
                }
                catch (Exception ex) when (ex is SocketException or IOException or
                    OperationCanceledException or ObjectDisposedException or InvalidOperationException)
                {
                    connection.Socket.Dispose();
                    return false;
                }
            case Command.End when packet.Length == 5 && !connection.RemoteEnd.Task.IsCompleted:
                try
                {
                    connection.Socket.Client.Shutdown(SocketShutdown.Send);
                    connection.RemoteEnd.TrySetResult(true);
                    return true;
                }
                catch (Exception ex) when (ex is SocketException or ObjectDisposedException)
                {
                    connection.RemoteEnd.TrySetResult(false);
                    connection.Socket.Dispose();
                    return false;
                }
            case Command.Reset when packet.Length == 5:
                connection.Ready.TrySetResult(false);
                connection.RemoteEnd.TrySetResult(false);
                connection.Socket.Dispose();
                return true;
            default:
                return false;
        }
    }

    private uint NextId() => unchecked((uint)Interlocked.Increment(ref _nextId));

    private Task<bool> SendAsync(Command command, uint id, ReadOnlyMemory<byte> payload, CancellationToken cancellation)
        => PortMappingWire.SendAsync(_channel, command, id, payload, cancellation);

    public void Dispose()
    {
        _stop.Cancel();
        _channel.PortPacketReceived = null;
        foreach (var mapping in _mappings.Values)
            Stop(mapping, notifyPeer: false);
    }
}

internal static class PortMappingWire
{
    internal enum Command : byte { Allow = 1, Allowed, Stop, Open, Opened, Data, End, Reset }

    internal static Task<bool> SendAsync(AuxTransferChannel channel, Command command, uint id,
        ReadOnlyMemory<byte> payload, CancellationToken cancellation)
    {
        var packet = new byte[5 + payload.Length];
        packet[0] = (byte)command;
        BinaryPrimitives.WriteUInt32LittleEndian(packet.AsSpan(1, 4), id);
        payload.CopyTo(packet.AsMemory(5));
        return channel.SendPortPacketAsync(packet, cancellation);
    }

    internal static async Task<bool> SendSocketAsync(AuxTransferChannel channel, uint id,
        NetworkStream stream, CancellationToken cancellation)
    {
        var buffer = new byte[AuxTransferChannel.MaxPortPacketBytes - 5];
        int count;
        while ((count = await stream.ReadAsync(buffer, cancellation).ConfigureAwait(false)) > 0)
        {
            if (!await SendAsync(channel, Command.Data, id, buffer.AsMemory(0, count), cancellation)
                    .ConfigureAwait(false))
                return false;
        }
        return await SendAsync(channel, Command.End, id, ReadOnlyMemory<byte>.Empty, cancellation)
            .ConfigureAwait(false);
    }
}
