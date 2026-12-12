using System.Runtime.InteropServices;
using Windows.Win32;
using Windows.Win32.Foundation;
using Windows.Win32.UI.WindowsAndMessaging;
using Windows.Win32.UI.Shell;

namespace Osmium.App.Helpers;

internal sealed record TrayMenuSnapshot(
    string OpenLabel,
    string AutoStartLabel,
    bool AutoStartChecked,
    bool ShowDisconnect,
    string DisconnectLabel,
    string ExitLabel,
    string Tooltip,
    bool ShowExit = true);

internal sealed class TrayIconHelper : IDisposable
{
    private const uint NimAdd = 0x00000000;
    private const uint NimModify = 0x00000001;
    private const uint NimDelete = 0x00000002;
    private const uint NifMessage = 0x00000001;
    private const uint NifIcon = 0x00000002;
    private const uint NifTip = 0x00000004;
    private const uint NifInfo = 0x00000010;

    private const uint NiifInfo = 0x00000001;
    private const uint NiifUser = 0x00000004;
    private const uint NiifLargeIcon = 0x00000020;
    private const uint NinBalloonHide = 0x0403;
    private const uint NinBalloonTimeout = 0x0404;
    private const uint NinBalloonUserClick = 0x0405;

    private const uint WmNull = 0x0000;
    private const uint WmQueryEndSession = 0x0011;
    private const uint WmEndSession = 0x0016;
    private const uint WmContextMenu = 0x007B;
    private const uint WmLButtonUp = 0x0202;
    private const uint WmLButtonDblClk = 0x0203;
    private const uint WmRButtonUp = 0x0205;
    private const uint WmTrayCallback = 0x802A;

    private const uint WsPopup = 0x80000000;
    private const uint WsExToolWindow = 0x00000080;
    private const uint ImageIcon = 1;
    private const uint LrLoadFromFile = 0x00000010;
    private const int SmCxSmIcon = 49;
    private const int SmCySmIcon = 50;
    private const int IdiApplication = 32512;

    private const uint MfString = 0x00000000;
    private const uint MfSeparator = 0x00000800;
    private const uint MfChecked = 0x00000008;
    private const uint MfUnchecked = 0x00000000;
    private const uint TpmRightButton = 0x0002;
    private const uint TpmReturnCmd = 0x0100;
    private const uint TpmNoNotify = 0x0080;

    private const uint CmdOpen = 1001;
    private const uint CmdAutoStart = 1002;
    private const uint CmdDisconnect = 1003;
    private const uint CmdExit = 1004;

    private delegate IntPtr WndProcDelegate(IntPtr hwnd, uint msg, IntPtr wParam, IntPtr lParam);

    private readonly WndProcDelegate _wndProcDel;
    private readonly IntPtr _hInstance;
    private readonly string _className;
    private readonly uint _taskbarCreatedMsg;
    private readonly IntPtr _hIcon;
    private readonly bool _ownsIcon;
    private readonly IntPtr _hBalloonIcon;
    private readonly bool _ownsBalloonIcon;

    private readonly Action _onRestore;
    private readonly Action _onToggleAutoStart;
    private readonly Action _onDisconnectHost;
    private readonly Action _onExit;
    private readonly Action _onSystemShutdown;
    private readonly Func<TrayMenuSnapshot> _getSnapshot;

    private IntPtr _hwnd;
    private bool _iconAdded;
    private bool _visible;
    private bool _menuOpen;
    private bool _disposed;

    public event Action? NotificationFinished;

    public TrayIconHelper(
        string? iconFilePath,
        Action onRestore,
        Action onToggleAutoStart,
        Action onDisconnectHost,
        Action onExit,
        Action onSystemShutdown,
        Func<TrayMenuSnapshot> getSnapshot)
    {
        _onRestore = onRestore;
        _onToggleAutoStart = onToggleAutoStart;
        _onDisconnectHost = onDisconnectHost;
        _onExit = onExit;
        _onSystemShutdown = onSystemShutdown;
        _getSnapshot = getSnapshot;

        _hInstance = GetModuleHandle(null);
        _className = $"OsmiumTrayHost_{Environment.ProcessId}_{Guid.NewGuid():N}";
        _taskbarCreatedMsg = RegisterWindowMessage("TaskbarCreated");
        _wndProcDel = TrayWndProc;

        int cx = Math.Max(16, GetSystemMetrics(SmCxSmIcon));
        int cy = Math.Max(16, GetSystemMetrics(SmCySmIcon));
        if (!string.IsNullOrEmpty(iconFilePath) && File.Exists(iconFilePath))
        {
            _hIcon = LoadImage(IntPtr.Zero, iconFilePath, ImageIcon, cx, cy, LrLoadFromFile);
            _ownsIcon = _hIcon != IntPtr.Zero;
            _hBalloonIcon = LoadImage(IntPtr.Zero, iconFilePath, ImageIcon, 32, 32, LrLoadFromFile);
            _ownsBalloonIcon = _hBalloonIcon != IntPtr.Zero;
        }

        if (_hIcon == IntPtr.Zero)
        {
            _hIcon = LoadIcon(IntPtr.Zero, (IntPtr)IdiApplication);
            _ownsIcon = false;
        }

        var wc = new WndClassEx
        {
            lpfnWndProc = Marshal.GetFunctionPointerForDelegate(_wndProcDel),
            hInstance = _hInstance,
            lpszClassName = _className
        };
        RegisterClassEx(in wc);

        _hwnd = CreateWindowEx(
            WsExToolWindow,
            _className,
            "OsmiumTrayHost",
            WsPopup,
            0, 0, 0, 0,
            IntPtr.Zero,
            IntPtr.Zero,
            _hInstance,
            IntPtr.Zero);
    }

    public void SetVisible(bool visible, string? tooltip = null)
    {
        if (_disposed || _hwnd == IntPtr.Zero) return;
        _visible = visible;

        if (visible)
        {
            string tip = string.IsNullOrWhiteSpace(tooltip) ? _getSnapshot().Tooltip : tooltip;
            AddOrModifyIcon(tip);
        }
        else if (_iconAdded)
        {
            var nid = CreateBaseNotifyIconData();
            ShellNotifyIcon(NimDelete, ref nid);
            _iconAdded = false;
        }
    }

    public void UpdateTooltip(string tooltip)
    {
        if (_disposed || !_visible || !_iconAdded || _hwnd == IntPtr.Zero) return;
        var nid = CreateBaseNotifyIconData();
        nid.uFlags = NifTip;
        nid.szTip = TruncateTip(tooltip);
        ShellNotifyIcon(NimModify, ref nid);
    }

    public bool ShowNotification(string title, string message)
    {
        if (_disposed || _hwnd == IntPtr.Zero) return false;
        if (!_iconAdded)
        {
            AddOrModifyIcon(_getSnapshot().Tooltip);
            if (!_iconAdded) return false;
        }

        var nid = CreateBaseNotifyIconData();
        nid.uFlags = NifInfo;
        nid.szInfoTitle = TruncateString(title, 63, "Osmium");
        nid.szInfo = TruncateString(message, 255, string.Empty);
        nid.dwInfoFlags = _hBalloonIcon != IntPtr.Zero ? (NiifUser | NiifLargeIcon) : NiifInfo;
        nid.hBalloonIcon = _hBalloonIcon;
        return ShellNotifyIcon(NimModify, ref nid);
    }

    private static string TruncateString(string? text, int maxLen, string fallback)
    {
        if (string.IsNullOrWhiteSpace(text)) return fallback;
        string trimmed = text.Trim();
        return trimmed.Length <= maxLen ? trimmed : trimmed[..maxLen];
    }

    private void AddOrModifyIcon(string tooltip)
    {
        var nid = CreateBaseNotifyIconData();
        nid.uFlags = NifMessage | NifIcon | NifTip;
        nid.uCallbackMessage = WmTrayCallback;
        nid.hIcon = _hIcon;
        nid.szTip = TruncateTip(tooltip);

        if (!_iconAdded)
        {
            _iconAdded = ShellNotifyIcon(NimAdd, ref nid);
        }
        else
        {
            ShellNotifyIcon(NimModify, ref nid);
        }
    }

    private NotifyIconData CreateBaseNotifyIconData() => new()
    {
        hWnd = _hwnd,
        uID = 1,
        szTip = string.Empty,
        szInfo = string.Empty,
        szInfoTitle = string.Empty
    };

    private static string TruncateTip(string tip)
    {
        if (string.IsNullOrWhiteSpace(tip)) return "Osmium";
        return tip.Length <= 127 ? tip : tip[..127];
    }

    private IntPtr TrayWndProc(IntPtr hwnd, uint msg, IntPtr wParam, IntPtr lParam)
    {
        if (!_disposed)
        {
            if (msg == WmTrayCallback)
            {
                uint trayEvent = unchecked((uint)(lParam.ToInt64() & 0xFFFF));
                if (trayEvent is NinBalloonHide or NinBalloonTimeout or NinBalloonUserClick)
                {
                    NotificationFinished?.Invoke();
                }
                if (trayEvent == WmLButtonUp || trayEvent == WmLButtonDblClk || trayEvent == NinBalloonUserClick)
                {
                    _onRestore();
                }
                else if (trayEvent == WmRButtonUp || trayEvent == WmContextMenu)
                {
                    ShowContextMenu();
                }

                return IntPtr.Zero;
            }

            if (_taskbarCreatedMsg != 0 && msg == _taskbarCreatedMsg)
            {
                _iconAdded = false;
                if (_visible)
                {
                    AddOrModifyIcon(_getSnapshot().Tooltip);
                }

                return IntPtr.Zero;
            }

            if (msg == WmQueryEndSession)
            {
                return new IntPtr(1);
            }

            if (msg == WmEndSession && wParam != IntPtr.Zero)
            {
                _onSystemShutdown();
                return IntPtr.Zero;
            }
        }

        return DefWindowProc(hwnd, msg, wParam, lParam);
    }

    private void ShowContextMenu()
    {
        if (_menuOpen || _hwnd == IntPtr.Zero || _disposed) return;
        _menuOpen = true;
        IntPtr hMenu = IntPtr.Zero;
        try
        {
            TrayMenuSnapshot snap = _getSnapshot();
            hMenu = CreatePopupMenu();
            if (hMenu == IntPtr.Zero) return;

            AppendMenu(hMenu, MfString, (UIntPtr)CmdOpen, snap.OpenLabel);
            SetMenuDefaultItem(hMenu, CmdOpen, false);
            AppendMenu(hMenu, MfSeparator, UIntPtr.Zero, null);
            AppendMenu(hMenu, MfString | (snap.AutoStartChecked ? MfChecked : MfUnchecked),
                (UIntPtr)CmdAutoStart, snap.AutoStartLabel);

            if (snap.ShowDisconnect)
            {
                AppendMenu(hMenu, MfString, (UIntPtr)CmdDisconnect, snap.DisconnectLabel);
            }

            if (snap.ShowExit)
            {
                AppendMenu(hMenu, MfSeparator, UIntPtr.Zero, null);
                AppendMenu(hMenu, MfString, (UIntPtr)CmdExit, snap.ExitLabel);
            }

            GetCursorPos(out var pt);
            SetForegroundWindow(_hwnd);
            uint cmd = TrackPopupMenuEx(hMenu, TpmRightButton | TpmReturnCmd | TpmNoNotify, pt.X, pt.Y, _hwnd,
                IntPtr.Zero);
            PostMessage(_hwnd, WmNull, IntPtr.Zero, IntPtr.Zero);

            switch (cmd)
            {
                case CmdOpen:
                    _onRestore();
                    break;
                case CmdAutoStart:
                    _onToggleAutoStart();
                    break;
                case CmdDisconnect:
                    _onDisconnectHost();
                    break;
                case CmdExit:
                    _onExit();
                    break;
            }
        }
        finally
        {
            if (hMenu != IntPtr.Zero) DestroyMenu(hMenu);
            _menuOpen = false;
        }
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;

        if (_iconAdded && _hwnd != IntPtr.Zero)
        {
            var nid = CreateBaseNotifyIconData();
            ShellNotifyIcon(NimDelete, ref nid);
            _iconAdded = false;
        }

        if (_hwnd != IntPtr.Zero)
        {
            DestroyWindow(_hwnd);
            _hwnd = IntPtr.Zero;
        }

        UnregisterClass(_className, _hInstance);

        if (_ownsIcon && _hIcon != IntPtr.Zero)
        {
            DestroyIcon(_hIcon);
        }

        if (_ownsBalloonIcon && _hBalloonIcon != IntPtr.Zero)
        {
            DestroyIcon(_hBalloonIcon);
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct NativePoint
    {
        public int X;
        public int Y;
    }

    private struct WndClassEx
    {
        public IntPtr lpfnWndProc;
        public IntPtr hInstance;
        public string lpszClassName;
    }

    private struct NotifyIconData
    {
        public IntPtr hWnd;
        public uint uID;
        public uint uFlags;
        public uint uCallbackMessage;
        public IntPtr hIcon;
        public string szTip;
        public string szInfo;
        public string szInfoTitle;
        public uint dwInfoFlags;
        public IntPtr hBalloonIcon;
    }

    private static unsafe bool ShellNotifyIcon(uint message, ref NotifyIconData data)
    {
        var native = new NOTIFYICONDATAW
        {
            cbSize = (uint)sizeof(NOTIFYICONDATAW),
            hWnd = (HWND)data.hWnd,
            uID = data.uID,
            uFlags = (NOTIFY_ICON_DATA_FLAGS)data.uFlags,
            uCallbackMessage = data.uCallbackMessage,
            hIcon = (HICON)data.hIcon,
            dwInfoFlags = (NOTIFY_ICON_INFOTIP_FLAGS)data.dwInfoFlags,
            hBalloonIcon = (HICON)data.hBalloonIcon
        };
        data.szTip.AsSpan().CopyTo(native.szTip.AsSpan());
        data.szInfo.AsSpan().CopyTo(native.szInfo.AsSpan());
        data.szInfoTitle.AsSpan().CopyTo(native.szInfoTitle.AsSpan());
        return PInvoke.Shell_NotifyIconW((NOTIFY_ICON_MESSAGE)message, &native);
    }

    private static unsafe uint RegisterWindowMessage(string lpString)
    {
        fixed (char* pLpString = lpString)
        {
            return PInvoke.RegisterWindowMessageW(new PCWSTR(pLpString));
        }
    }

    private static unsafe ushort RegisterClassEx(in WndClassEx windowClass)
    {
        fixed (char* className = windowClass.lpszClassName)
        {
            var native = new WNDCLASSEXW
            {
                cbSize = (uint)sizeof(WNDCLASSEXW),
                hInstance = (HINSTANCE)windowClass.hInstance,
                lpszClassName = new PCWSTR(className),
                lpfnWndProc = (delegate* unmanaged[Stdcall]<HWND, uint, WPARAM, LPARAM, LRESULT>)windowClass.lpfnWndProc
            };
            return PInvoke.RegisterClassExW(&native);
        }
    }

    private static unsafe bool UnregisterClass(string lpClassName, IntPtr hInstance)
    {
        fixed (char* pLpClassName = lpClassName)
        {
            return PInvoke.UnregisterClassW(new PCWSTR(pLpClassName), (HINSTANCE)hInstance);
        }
    }

    private static unsafe IntPtr CreateWindowEx(
        uint dwExStyle, string lpClassName, string lpWindowName, uint dwStyle,
        int x, int y, int nWidth, int nHeight,
        IntPtr hWndParent, IntPtr hMenu, IntPtr hInstance, IntPtr lpParam)
    {
        fixed (char* pLpClassName = lpClassName)
        fixed (char* pLpWindowName = lpWindowName)
        {
            return (IntPtr)PInvoke.CreateWindowExW(
                (WINDOW_EX_STYLE)dwExStyle, new PCWSTR(pLpClassName), new PCWSTR(pLpWindowName),
                (WINDOW_STYLE)dwStyle, x, y, nWidth, nHeight, (HWND)hWndParent, (HMENU)hMenu, (HINSTANCE)hInstance,
                (void*)lpParam);
        }
    }

    private static bool DestroyWindow(IntPtr hWnd) => PInvoke.DestroyWindow((HWND)hWnd);

    private static IntPtr DefWindowProc(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam) =>
        (IntPtr)PInvoke.DefWindowProcW((HWND)hWnd, msg, (WPARAM)(nuint)wParam, (LPARAM)lParam);

    private static unsafe IntPtr LoadImage(IntPtr hInst, string lpszName, uint uType, int cxDesired, int cyDesired,
        uint fuLoad)
    {
        fixed (char* pLpszName = lpszName)
        {
            return (IntPtr)PInvoke.LoadImageW(
                (HINSTANCE)hInst, new PCWSTR(pLpszName), (GDI_IMAGE_TYPE)uType, cxDesired, cyDesired,
                (IMAGE_FLAGS)fuLoad);
        }
    }

    private static unsafe IntPtr LoadIcon(IntPtr hInstance, IntPtr lpIconName) =>
        (IntPtr)PInvoke.LoadIconW((HINSTANCE)hInstance, new PCWSTR((char*)lpIconName));

    private static bool DestroyIcon(IntPtr hIcon) => PInvoke.DestroyIcon((HICON)hIcon);

    private static int GetSystemMetrics(int nIndex) => PInvoke.GetSystemMetrics((SYSTEM_METRICS_INDEX)nIndex);

    private static IntPtr CreatePopupMenu() => (IntPtr)PInvoke.CreatePopupMenu();

    private static bool DestroyMenu(IntPtr hMenu) => PInvoke.DestroyMenu((HMENU)hMenu);

    private static unsafe bool AppendMenu(IntPtr hMenu, uint uFlags, UIntPtr uIdNewItem, string? lpNewItem)
    {
        fixed (char* pLpNewItem = lpNewItem)
        {
            return PInvoke.AppendMenuW((HMENU)hMenu, (MENU_ITEM_FLAGS)uFlags, (nuint)uIdNewItem, new PCWSTR(pLpNewItem));
        }
    }

    private static bool SetMenuDefaultItem(IntPtr hMenu, uint uItem, bool fByPos) =>
        PInvoke.SetMenuDefaultItem((HMENU)hMenu, uItem, fByPos ? 1u : 0u);

    private static unsafe uint TrackPopupMenuEx(IntPtr hMenu, uint uFlags, int x, int y, IntPtr hwnd, IntPtr lptpm) =>
        unchecked((uint)PInvoke.TrackPopupMenuEx((HMENU)hMenu, uFlags, x, y, (HWND)hwnd, (TPMPARAMS*)lptpm).Value);

    private static unsafe bool GetCursorPos(out NativePoint lpPoint)
    {
        lpPoint = default;
        fixed (NativePoint* pLpPoint = &lpPoint)
        {
            return PInvoke.GetCursorPos((global::System.Drawing.Point*)pLpPoint);
        }
    }

    private static bool SetForegroundWindow(IntPtr hWnd) => PInvoke.SetForegroundWindow((HWND)hWnd);

    private static bool PostMessage(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam) =>
        PInvoke.PostMessageW((HWND)hWnd, msg, (WPARAM)(nuint)wParam, (LPARAM)lParam);

    private static unsafe IntPtr GetModuleHandle(string? moduleName)
    {
        fixed (char* pModuleName = moduleName)
        {
            return (IntPtr)PInvoke.GetModuleHandleW(new PCWSTR(pModuleName));
        }
    }
}
