using Osmium.Core.Network;
using Windows.Foundation;

namespace Osmium.App.Views;

public sealed partial class RemoteSessionWindow
{
    private const int SmartMouseStatusTimeoutMs = 3500;

    private HostSmartMouseStatusDto? _smartMouseStatus;
    private ulong _lastSmartMouseSequence;
    private long _smartMouseStatusTickMs;
    private bool _smartMousePointerCaptured;
    private bool _smartMouseShortcutShown;

    private bool IsSmartMouse => _mouseMode == 2;

    private HostSmartMouseStatusDto? CurrentSmartMouseStatus =>
        IsSmartMouse && !WaitingForDisplaySwitch &&
        _smartMouseStatus is { DisplayIndex: >= 0 } state && state.DisplayIndex == _hostStatus.ActiveDisplayIndex &&
        Environment.TickCount64 - _smartMouseStatusTickMs <= SmartMouseStatusTimeoutMs
            ? state : null;

    private void UpdateSmartMouseStatus(HostSessionStatusDto status)
    {
        if (status.SmartMouse is not { } smart || smart.Sequence <= _lastSmartMouseSequence) return;

        _lastSmartMouseSequence = smart.Sequence;
        _smartMouseStatusTickMs = Environment.TickCount64;
        _smartMouseStatus = status.MouseMode == 2 && !status.RequiresSecureDesktopInput &&
                            smart.DisplayIndex == status.ActiveDisplayIndex &&
                            Enum.IsDefined(smart.Mode) && Enum.IsDefined(smart.Visibility)
            ? smart : null;
    }

    private bool CanBeginSmartMouseCapture()
    {
        if (!_firstVideoFrameSeen || _isPanningView || _pointerInTopBar ||
            IsTextInputFocused() || IsAnyMouseButtonDown() ||
            VideoInputSurface.XamlRoot is not { } root || !GetCursorPos(out var point) ||
            GetAncestor(WindowFromPoint(point), GaRoot) != _hwnd || !ScreenToClient(_hwnd, ref point))
            return false;

        double scale = root.RasterizationScale;
        var local = new Point((point.X - _surfLeftPx) / scale, (point.Y - _surfTopPx) / scale);
        return local.X >= 0 && local.Y >= 0 && local.X < VideoInputSurface.ActualWidth &&
               local.Y < VideoInputSurface.ActualHeight && CurrentVideoViewportDip().Contains(local);
    }

    private static bool IsAnyMouseButtonDown() =>
        GetAsyncKeyState(0x01) < 0 || GetAsyncKeyState(0x02) < 0 || GetAsyncKeyState(0x04) < 0 ||
        GetAsyncKeyState(0x05) < 0 || GetAsyncKeyState(0x06) < 0;

    private void RestoreSmartMousePosition(HostSmartMouseStatusDto state)
    {
        if (state.X is not float x || state.Y is not float y || x is < 0 or > 1 || y is < 0 or > 1 ||
            !float.IsFinite(x) || !float.IsFinite(y) || VideoInputSurface.XamlRoot is not { } root) return;

        var viewport = CurrentVideoViewportDip();
        var (viewX, viewY) = RotateCoordinates(x, y, _viewQuarterTurns);
        double localX = viewport.X + viewX * viewport.Width;
        double localY = viewport.Y + viewY * viewport.Height;
        if (localX < 0 || localY < 0 || localX >= VideoInputSurface.ActualWidth ||
            localY >= VideoInputSurface.ActualHeight) return;

        double scale = root.RasterizationScale;
        var position = new NativePoint
        {
            X = _surfLeftPx + (int)Math.Round(localX * scale),
            Y = _surfTopPx + (int)Math.Round(localY * scale)
        };
        if (!TryComputeNormFromClientPx(position.X, position.Y, out float normX, out float normY) ||
            !ClientToScreen(_hwnd, ref position) || GetAncestor(WindowFromPoint(position), GaRoot) != _hwnd) return;

        lock (_mousePacerLock)
        {
            if (!SetCursorPos(position.X, position.Y)) return;
            _lastSentNormX = normX;
            _lastSentNormY = normY;
        }
    }
}
