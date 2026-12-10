using Osmium.Core.Interop;

namespace Osmium.Core.Network;

public sealed partial class P2PCoordinator
{
    private const byte FileWorkspacePacket = 0x40;
    private const int FileWorkspacePacketCapacity = 1240;

    // A service in session 0 must never expose its SYSTEM profile as a user folder.
    private static readonly bool IsStandaloneFileUserSession = System.Diagnostics.Process.GetCurrentProcess().SessionId != 0;

    private bool CanHostStandaloneFiles() => IsStandaloneFileUserSession && _settings.Settings.HostAllowStandaloneFileTransfer;

    private AuxTransferChannel CreateFileWorkspaceChannel(IntPtr transport, bool controller, bool reliable) =>
        new(controller, (data, length) => NativeMethods.Osmium_TransportSendPacket(
            transport, FileWorkspacePacket, data, length) == 1, _log, reliable)
        {
            // This channel has no clipboard, port mapping or ordinary file batch endpoint.
            ValidateIncomingTransfer = (_, _) => AuxTransferRejectReason.Disabled,
        };

    private static Task PumpFileWorkspaceAsync(IntPtr transport, AuxTransferChannel channel,
        Func<bool> authorized, CancellationToken cancellation) => Task.Run(() =>
    {
        var buffer = new byte[FileWorkspacePacketCapacity];
        long lastReceived = Environment.TickCount64;
        long heartbeat = lastReceived;
        while (!cancellation.IsCancellationRequested && authorized())
        {
            long now = Environment.TickCount64;
            if (now - lastReceived >= 20_000) return;
            if (now >= heartbeat)
            {
                NativeMethods.Osmium_TransportSendPacket(transport, FileWorkspacePacket, null, 0);
                heartbeat = now + 2_000;
            }
            int result = NativeMethods.Osmium_TransportReceivePacket(transport, out byte packetType,
                buffer, buffer.Length, 150, out int length);
            if (result < 0 && result != -2) return;
            if (result != 1 || packetType != FileWorkspacePacket) continue;
            lastReceived = Environment.TickCount64;
            if (length > 0) channel.HandleIncomingPacket(buffer.AsSpan(0, length));
        }
    });
}
