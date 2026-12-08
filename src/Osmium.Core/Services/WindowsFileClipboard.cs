using System.Buffers.Binary;
using System.Runtime.InteropServices;
using Osmium.Core.Network;
using Windows.Win32;
using Windows.Win32.Foundation;
using Windows.Win32.UI.Input.KeyboardAndMouse;
using Windows.Win32.UI.WindowsAndMessaging;

namespace Osmium.Core.Services;

internal sealed class WindowsFileClipboard : IDisposable
{
    internal const int MessageSize = 9;
    private const int RequestStartTimeoutMs = 12000;
    private const int VkControl = 0x11;
    private const int VkV = 0x56;
    private const uint WmQuit = 0x12;
    private const int ReplayMarker = 0x4F534D50;

    private enum MessageKind : byte { Offer = 1, Withdraw, Request, Unavailable }

    private sealed record Selection(uint Revision, uint Sequence, List<string> Paths,
        AuxTransferChannel.FileBatchBuildResult? Batch = null);

    private sealed class VirtualOffer(uint revision, byte[] manifest)
    {
        public uint Revision { get; } = revision;
        public byte[] Manifest { get; } = manifest;
        public WindowsVirtualClipboard? Clipboard { get; set; }
        public ClipboardPasteDownload? Download { get; set; }
    }
    private sealed record Paste(uint RequestId, uint Sequence, IntPtr Window, IntPtr Focus, long StartedAt);

    private readonly AuxTransferChannel _channel;
    private readonly Func<long> _outgoingLimit;
    private readonly Action<uint> _clipboardWritten;
    private readonly Func<IntPtr, bool>? _isRemoteSessionWindow;
    private readonly HookProc _hookProc;
    private readonly LoggingService? _log;
    private readonly Timer _offerWatch;
    private readonly Func<Func<bool>, Task<bool>>? _onClipboardThread;
    private readonly Dictionary<uint, ClipboardPasteDownload> _downloads = [];
    private VirtualOffer? _virtualOffer;
    private readonly object _gate = new();
    private Selection? _selection;
    private Selection? _previousSelection;
    private long _previousSelectionUntil;
    private bool _selectionSent;
    private uint _revision;
    private uint _remoteRevision;
    private uint? _offerSequence;
    private Paste? _paste;
    private uint _nextRequest;
    private uint _lastServedRequest;
    private readonly Queue<uint> _servedDemandRequests = new();
    private bool _sending;
    private bool _swallowV;
    private volatile bool _disposed;
    private Thread? _hookThread;
    private TaskCompletionSource<bool>? _hookReady;
    private uint _hookThreadId;
    private bool _hookStopping;

    internal WindowsFileClipboard(AuxTransferChannel channel, Func<long> outgoingLimit, Action<uint> clipboardWritten,
        Func<IntPtr, bool>? isRemoteSessionWindow, LoggingService? log, Func<Func<bool>, Task<bool>>? onClipboardThread)
    {
        _channel = channel;
        _outgoingLimit = outgoingLimit;
        _clipboardWritten = clipboardWritten;
        _isRemoteSessionWindow = isRemoteSessionWindow;
        _hookProc = OnKeyboard;
        _log = log;
        _offerWatch = new Timer(CheckOffer);
        _onClipboardThread = onClipboardThread;
    }

    internal bool CanPublishNative => _onClipboardThread != null;
    internal bool CanPublish => !_disposed && _outgoingLimit() > 0;

    internal async Task<bool> PublishSelectionAsync(Func<bool> keepSending)
    {
        Selection selection;
        long limit;
        lock (_gate)
        {
            if (_disposed || !keepSending()) return true;
            limit = _outgoingLimit();
            if (limit <= 0)
            {
                WithdrawSelection();
                return true;
            }

            uint sequence = WindowsClipboardHelper.GetSequenceNumber();
            if (_selectionSent && _selection?.Sequence == sequence) return true;
            if (!WindowsClipboardHelper.TryReadDropFiles(out var paths, out uint readSequence, localOnly: true)) return false;
            if (!keepSending()) return true;

            // Reading a delayed CF_HDROP can advance the Windows clipboard sequence.
            RetireSelection();
            _selection = selection = new Selection(++_revision, readSequence, paths);
            _selectionSent = false;
        }

        bool SelectionIsCurrent() => keepSending() && _outgoingLimit() >= limit &&
            ReferenceEquals(Volatile.Read(ref _selection), selection) &&
            WindowsClipboardHelper.GetSequenceNumber() == selection.Sequence;
        if (_channel.PeerCanReceiveDemandClipboard)
        {
            var batch = _channel.PrepareClipboardFileManifest(selection.Paths, limit);
            if (batch == null) return false;
            lock (_gate)
            {
                if (!SelectionIsCurrent()) return true;
                _selection = selection = selection with { Batch = batch };
            }
        }
        else if (_channel.PeerUsesEagerFileClipboard || _channel.PeerSupportsDemandClipboard)
        {
            return false; // This peer has no on-demand file receiver.
        }

        bool sent = await _channel.SendFileClipboardOfferAsync(
            Encode(MessageKind.Offer, selection.Revision, manifest: selection.Batch?.Stream?.Manifest.ToArray()),
            SelectionIsCurrent).ConfigureAwait(false);
        lock (_gate)
        {
            if (ReferenceEquals(_selection, selection))
            {
                if (sent) _selectionSent = true;
                else _selection = null;
            }
        }

        return sent;
    }

    internal void WithdrawSelection(Func<bool>? isCurrent = null)
    {
        lock (_gate)
        {
            if (_disposed || _selection == null || isCurrent?.Invoke() == false) return;
            RetireSelection();
            _selection = null;
            ++_revision;
            if (_channel.PeerCanReceiveDemandClipboard || !_channel.PeerUsesEagerFileClipboard)
                Send(MessageKind.Withdraw, _revision);
        }
    }

    private void RetireSelection()
    {
        if (_selection is not { Batch: not null } previous) return;
        _previousSelection = previous;
        _previousSelectionUntil = Environment.TickCount64 + RequestStartTimeoutMs;
    }

    internal async Task<bool> HandleMessageAsync(byte[] message, uint? expectedSequence)
    {
        if (message.Length < MessageSize) return false;
        var kind = (MessageKind)message[0];
        uint revision = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(1));
        uint request = BinaryPrimitives.ReadUInt32LittleEndian(message.AsSpan(5));

        if (message.Length > MessageSize)
            return kind == MessageKind.Offer && _channel.PeerSupportsDemandClipboard &&
                await PublishVirtualOfferAsync(revision, message[MessageSize..], expectedSequence).ConfigureAwait(false);

        if (kind == MessageKind.Request && request != 0)
        {
            _ = ServeRequestAsync(revision, request);
            return true;
        }

        Task<bool>? ready;
        lock (_gate)
        {
            if (_disposed) return false;
            if (kind == MessageKind.Unavailable)
            {
                if (_paste?.RequestId == request) _paste = null;
                if (_downloads.Remove(request, out var download)) download.Finish(false);
                return true;
            }
            if (kind is not (MessageKind.Offer or MessageKind.Withdraw)) return false;
            int order = unchecked((int)(revision - _remoteRevision));
            if (order < 0) return true;
            if (kind == MessageKind.Withdraw)
            {
                _remoteRevision = revision;
                ClearOffer();
                SyncPasteHook();
                return true;
            }
            if (!CanReceiveFiles()) return false;
            if (order != 0 || !HasValidOffer())
            {
                if (expectedSequence is not uint expected) return true;
                bool installed = false;
                var result = WindowsClipboardHelper.SetFileOffer(sequence =>
                {
                    _remoteRevision = revision;
                    _offerSequence = sequence;
                    _paste = null;
                    _clipboardWritten(sequence);
                    installed = true;
                }, expected, resolveStale: true);
                if (result == null) return false;
                if (!installed) return true;
            }

            SyncPasteHook();
            ready = _hookStopping ? null : _hookReady?.Task;
        }
        return ready != null && await ready.ConfigureAwait(false);
    }

    private Task<bool> PublishVirtualOfferAsync(uint revision, byte[] manifest, uint? expectedSequence)
    {
        if (ClipboardFileOffer.Read(manifest) is not { } files || _onClipboardThread == null)
            return Task.FromResult(false);
        return _onClipboardThread(() =>
        {
            lock (_gate)
            {
                if (_disposed || !CanReceiveFiles()) return false;
                if (unchecked((int)(revision - _remoteRevision)) <= 0) return true;
                if (expectedSequence is not uint expected || WindowsClipboardHelper.GetSequenceNumber() != expected)
                    return true;

                var offer = new VirtualOffer(revision, manifest);
                var clipboard = new WindowsVirtualClipboard(files, () => BeginDemand(offer), () => CancelDemand(offer));
                if (!clipboard.Publish()) return false;
                offer.Clipboard = clipboard;
                _virtualOffer = offer;
                _remoteRevision = revision;
                _offerSequence = null;
                _paste = null;
                _clipboardWritten(WindowsClipboardHelper.GetSequenceNumber());
                SyncPasteHook();
                return true;
            }
        });
    }

    private ClipboardPasteDownload? BeginDemand(VirtualOffer offer)
    {
        uint request;
        ClipboardPasteDownload download;
        lock (_gate)
        {
            if (_disposed || !CanReceiveFiles()) return null;
            if (offer.Download is { Failed: false } active) return active;
            if (_virtualOffer != offer || offer.Clipboard?.IsCurrent != true) return null;
            request = ++_nextRequest;
            offer.Download = download = new ClipboardPasteDownload(offer.Manifest);
            _downloads.Add(request, download);
        }
        Send(MessageKind.Request, offer.Revision, request);
        _ = ExpireUnstartedPasteAsync(request, download);
        return download;
    }

    private void CancelDemand(VirtualOffer offer)
    {
        uint request;
        lock (_gate)
        {
            if (offer.Download is not { } download) return;
            request = _downloads.FirstOrDefault(entry => entry.Value == download).Key;
            if (request == 0 || !_downloads.Remove(request)) return;
            download.Finish(false);
        }
        _channel.CancelClipboardPaste(request);
    }

    private async Task ExpireUnstartedPasteAsync(uint request, ClipboardPasteDownload download)
    {
        await Task.Delay(RequestStartTimeoutMs).ConfigureAwait(false);
        lock (_gate)
            if (!download.HasStarted && _downloads.Remove(request)) download.Finish(false);
    }

    internal ClipboardPasteDownload? GetDownload(uint request)
    {
        lock (_gate) return _downloads.GetValueOrDefault(request);
    }

    internal void EndDownload(uint request)
    {
        lock (_gate) _downloads.Remove(request);
    }

    private async Task ServeRequestAsync(uint revision, uint request)
    {
        Selection selection;
        long limit;
        lock (_gate)
        {
            if (_disposed) return;
            if (_channel.PeerSupportsDemandClipboard)
            {
                if (_servedDemandRequests.Contains(request)) return;
                _servedDemandRequests.Enqueue(request);
                if (_servedDemandRequests.Count > 64) _servedDemandRequests.Dequeue();
            }
            else
            {
                if (unchecked((int)(request - _lastServedRequest)) <= 0) return;
                _lastServedRequest = request;
            }
            limit = _outgoingLimit();
            var current = _selection?.Revision == revision ? _selection :
                Environment.TickCount64 <= _previousSelectionUntil ? _previousSelection : null;
            if (current == null || current.Revision != revision || limit <= 0 ||
                current.Batch == null && (_sending || _channel.HasActiveOutgoingFileTransfer))
            {
                Send(MessageKind.Unavailable, revision, request);
                return;
            }
            selection = current;
            if (selection.Batch == null) _sending = true;
        }

        try
        {
            bool IsCurrentSelection() => !_disposed && _outgoingLimit() >= limit;
            if (!await _channel.StartSendFilesAsync(selection.Paths, limit, request,
                    IsCurrentSelection, () => !_disposed && _outgoingLimit() > 0,
                    prepared: selection.Batch))
                Send(MessageKind.Unavailable, revision, request);
        }
        finally
        {
            lock (_gate)
                if (selection.Batch == null) _sending = false;
        }
    }

    internal bool IsExpectedRequest(uint request)
    {
        lock (_gate)
        {
            return !_disposed && CanReceiveFiles() && (_downloads.ContainsKey(request) ||
                _paste is { } paste && paste.RequestId == request &&
                WindowsClipboardHelper.IsCurrentFileOffer(paste.Sequence));
        }
    }

    internal bool ReceiveFiles(IReadOnlyList<string> roots, uint request, uint? expectedSequence)
    {
        lock (_gate)
        {
            if (_disposed || !CanReceiveFiles()) return false;
            if (request == 0)
            {
                // Explicit file sends and older peers still deliver a normal file clipboard.
                if (expectedSequence is uint expected &&
                    WindowsClipboardHelper.TrySetDropFiles(roots, _clipboardWritten, expected))
                {
                    _paste = null;
                    _offerSequence = null;
                }
                return false;
            }

            if (_paste is not { } paste || paste.RequestId != request) return false;
            _paste = null;
            if (!WindowsClipboardHelper.IsCurrentFileOffer(paste.Sequence)) return false;
            uint stagedSequence = 0;
            if (!WindowsClipboardHelper.TrySetDropFiles(roots, sequence =>
                {
                    stagedSequence = sequence;
                    _clipboardWritten(sequence);
                }, paste.Sequence)) return false;

            _offerSequence = null;
            SyncPasteHook();
            return GetForegroundWindow() == paste.Window && GetFocusedWindow(paste.Window) == paste.Focus &&
                   WindowsClipboardHelper.GetSequenceNumber() == stagedSequence && !HasOtherModifiers() &&
                   ReplayPaste();
        }
    }

    private bool CanReceiveFiles() =>
        _channel.ValidateIncomingTransfer?.Invoke(AuxTransferType.FileBatch, 0) == AuxTransferRejectReason.None;

    private bool TryBeginPaste()
    {
        IntPtr window = GetForegroundWindow();
        if (window == IntPtr.Zero || _isRemoteSessionWindow?.Invoke(window) == true ||
            !Monitor.TryEnter(_gate)) return false;
        try
        {
            if (_disposed || _offerSequence is not uint sequence ||
                !WindowsClipboardHelper.IsCurrentFileOffer(sequence) || !CanReceiveFiles()) return false;
            long now = Environment.TickCount64;
            if (_paste is { } pending && (now - pending.StartedAt < RequestStartTimeoutMs ||
                _channel.HasIncomingFileRequest(pending.RequestId))) return true;

            _paste = new Paste(++_nextRequest, sequence, window, GetFocusedWindow(window), now);
            Paste paste = _paste;
            uint revision = _remoteRevision;
            _ = Task.Run(() =>
            {
                lock (_gate)
                {
                    if (!_disposed && ReferenceEquals(_paste, paste) && HasValidOffer())
                        Send(MessageKind.Request, revision, paste.RequestId);
                }
            });
            return true;
        }
        finally
        {
            Monitor.Exit(_gate);
        }
    }

    private void Send(MessageKind kind, uint revision, uint request = 0) =>
        _channel.SendFileClipboardMessage(Encode(kind, revision, request));

    private static byte[] Encode(MessageKind kind, uint revision, uint request = 0, byte[]? manifest = null)
    {
        var message = new byte[MessageSize + (manifest?.Length ?? 0)];
        message[0] = (byte)kind;
        BinaryPrimitives.WriteUInt32LittleEndian(message.AsSpan(1), revision);
        BinaryPrimitives.WriteUInt32LittleEndian(message.AsSpan(5), request);
        manifest?.CopyTo(message, MessageSize);
        return message;
    }

    private void ClearOffer()
    {
        _paste = null;
        if (_virtualOffer?.Clipboard is { } clipboard)
        {
            _virtualOffer = null;
            _ = _onClipboardThread?.Invoke(() => { clipboard.ClearIfCurrent(); return true; });
        }
        if (_offerSequence is uint sequence)
        {
            _offerSequence = null;
            WindowsClipboardHelper.ClearFileOffer(sequence, _clipboardWritten);
        }
    }

    // Hook registration and the Windows file-offer lifetime are serialized by _gate.
    private bool HasValidOffer() => !_disposed && _offerSequence is uint sequence &&
        sequence == WindowsClipboardHelper.GetSequenceNumber() && CanReceiveFiles();

    private void CheckOffer(object? state)
    {
        lock (_gate)
        {
            if (_disposed || HasValidOffer()) return;
            ClearOffer();
            SyncPasteHook();
        }
    }

    private void SyncPasteHook()
    {
        bool needed = HasValidOffer();
        _offerWatch.Change(needed ? 250 : Timeout.Infinite, needed ? 250 : Timeout.Infinite);
        if (needed)
        {
            if (_hookThread != null) return;
            var ready = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
            _hookReady = ready;
            _hookThread = new Thread(() => RunKeyboardHook(ready)) { IsBackground = true, Name = "OsmiumFilePaste" };
            _hookThread.Start();
        }
        else if (_hookThreadId != 0 && !_hookStopping)
        {
            _hookStopping = PostThreadMessageW(_hookThreadId, WmQuit, 0, 0);
        }
    }

    public void Dispose()
    {
        lock (_gate)
        {
            if (_disposed) return;
            _disposed = true;
            foreach (var download in _downloads.Values) download.Finish(false);
            _downloads.Clear();
            ClearOffer();
            SyncPasteHook();
            _offerWatch.Dispose();
        }
    }

    private void RunKeyboardHook(TaskCompletionSource<bool> ready)
    {
        IntPtr hook = IntPtr.Zero;
        bool registrationFailed = false;
        try
        {
            PeekMessageW(out _, IntPtr.Zero, 0, 0, 0);
            lock (_gate)
            {
                if (!HasValidOffer()) return;
                _hookThreadId = PInvoke.GetCurrentThreadId();
                hook = SetWindowsHookExW(13, _hookProc, GetModuleHandleW(null), 0);
                if (hook == IntPtr.Zero)
                {
                    registrationFailed = true;
                    _log?.Warn($"Cannot monitor file clipboard paste: {Marshal.GetLastWin32Error()}");
                    ClearOffer();
                    SyncPasteHook();
                    return;
                }
            }
            ready.TrySetResult(true);
            while (GetMessageW(out _, IntPtr.Zero, 0, 0) > 0) { }
        }
        finally
        {
            lock (_gate)
            {
                if (hook != IntPtr.Zero && !UnhookWindowsHookEx(hook))
                    _log?.Warn($"Cannot remove file clipboard paste hook: {Marshal.GetLastWin32Error()}");
                bool restart = _hookStopping || (hook == IntPtr.Zero && !registrationFailed);
                ready.TrySetResult(false);
                _hookThread = null;
                _hookReady = null;
                _hookThreadId = 0;
                _hookStopping = false;
                _swallowV = false;
                if (restart && HasValidOffer()) SyncPasteHook();
            }
        }
    }

    private IntPtr OnKeyboard(int code, IntPtr message, IntPtr data)
    {
        if (code == 0 && !_disposed && Marshal.ReadInt32(data) == VkV &&
            Marshal.ReadIntPtr(data, 16) != (IntPtr)ReplayMarker)
        {
            if (message == (IntPtr)0x101 && _swallowV)
            {
                _swallowV = false;
                return (IntPtr)1;
            }
            if (message == (IntPtr)0x100)
            {
                _swallowV = KeyDown(VkControl) && !HasOtherModifiers() && TryBeginPaste();
                if (_swallowV) return (IntPtr)1;
            }
        }
        return CallNextHookEx(IntPtr.Zero, code, message, data);
    }

    private static bool KeyDown(int vk) => PInvoke.GetAsyncKeyState(vk) < 0;
    private static bool HasOtherModifiers() => KeyDown(0x10) || KeyDown(0x12) || KeyDown(0x5B) || KeyDown(0x5C);

    private static IntPtr GetFocusedWindow(IntPtr window)
    {
        var info = new GuiThreadInfo { Size = (uint)Marshal.SizeOf<GuiThreadInfo>() };
        return GetGUIThreadInfo(GetWindowThreadProcessId(window, IntPtr.Zero), ref info) ? info.Focus : IntPtr.Zero;
    }

    private static bool ReplayPaste()
    {
        Input[] keys = KeyDown(VkControl)
            ? [Input.Key(VkV), Input.Key(VkV, up: true)]
            : [Input.Key(VkControl), Input.Key(VkV), Input.Key(VkV, up: true), Input.Key(VkControl, up: true)];
        return SendInput((uint)keys.Length, keys, Marshal.SizeOf<Input>()) == keys.Length;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct GuiThreadInfo
    {
        public uint Size, Flags;
        public IntPtr Active, Focus, Capture, MenuOwner, MoveSize, Caret;
        public int Left, Top, Right, Bottom;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Message
    {
        public IntPtr Window;
        public uint Id;
        public UIntPtr WParam;
        public IntPtr LParam;
        public uint Time;
        public int X, Y;
        public uint Private;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Input
    {
        public uint Type;
        public InputData Data;

        public static Input Key(ushort key, bool up = false) => new()
        {
            Type = 1,
            Data = new InputData { Keyboard = new KeyboardInput
                { Key = key, Flags = up ? 2u : 0u, ExtraInfo = (UIntPtr)ReplayMarker } }
        };
    }

    [StructLayout(LayoutKind.Explicit)]
    private struct InputData
    {
        [FieldOffset(0)] public KeyboardInput Keyboard;
        [FieldOffset(0)] public MouseInput Mouse;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct KeyboardInput
    {
        public ushort Key, Scan;
        public uint Flags, Time;
        public UIntPtr ExtraInfo;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct MouseInput
    {
        public int X, Y;
        public uint Data, Flags, Time;
        public UIntPtr ExtraInfo;
    }

    private delegate IntPtr HookProc(int code, IntPtr message, IntPtr data);
    private static unsafe IntPtr SetWindowsHookExW(int id, HookProc proc, IntPtr module, uint threadId)
    {
        IntPtr result = (IntPtr)PInvoke.SetWindowsHookExW(
            (WINDOWS_HOOK_ID)id,
            (delegate* unmanaged[Stdcall]<int, WPARAM, LPARAM, LRESULT>)Marshal.GetFunctionPointerForDelegate(proc),
            (HINSTANCE)module, threadId);
        GC.KeepAlive(proc);
        return result;
    }
    private static bool UnhookWindowsHookEx(IntPtr hook) => PInvoke.UnhookWindowsHookEx((HHOOK)hook);
    private static IntPtr CallNextHookEx(IntPtr hook, int code, IntPtr message, IntPtr data) =>
        (IntPtr)PInvoke.CallNextHookEx((HHOOK)hook, code, (WPARAM)(nuint)message, (LPARAM)data);
    private static unsafe bool PeekMessageW(out Message message, IntPtr window, uint min, uint max, uint remove)
    {
        message = default;
        fixed (Message* pMessage = &message)
        {
            return PInvoke.PeekMessageW((MSG*)pMessage, (HWND)window, min, max, (PEEK_MESSAGE_REMOVE_TYPE)remove);
        }
    }
    private static unsafe int GetMessageW(out Message message, IntPtr window, uint min, uint max)
    {
        message = default;
        fixed (Message* pMessage = &message)
        {
            return PInvoke.GetMessageW((MSG*)pMessage, (HWND)window, min, max).Value;
        }
    }
    private static bool PostThreadMessageW(uint threadId, uint message, nuint wParam, nint lParam) =>
        PInvoke.PostThreadMessageW(threadId, message, (WPARAM)(nuint)wParam, (LPARAM)lParam);

    private static IntPtr GetForegroundWindow() => (IntPtr)PInvoke.GetForegroundWindow();
    private static unsafe uint GetWindowThreadProcessId(IntPtr window, IntPtr processId) =>
        PInvoke.GetWindowThreadProcessId((HWND)window, (uint*)processId);
    private static unsafe bool GetGUIThreadInfo(uint threadId, ref GuiThreadInfo info)
    {
        fixed (GuiThreadInfo* pInfo = &info)
        {
            return PInvoke.GetGUIThreadInfo(threadId, (GUITHREADINFO*)pInfo);
        }
    }
    private static unsafe uint SendInput(uint count, Input[] inputs, int size)
    {
        fixed (Input* pInputs = inputs)
        {
            return PInvoke.SendInput(count, (INPUT*)pInputs, size);
        }
    }

    private static unsafe IntPtr GetModuleHandleW(string? name)
    {
        fixed (char* pName = name)
        {
            return (IntPtr)PInvoke.GetModuleHandleW(new PCWSTR(pName));
        }
    }
}
