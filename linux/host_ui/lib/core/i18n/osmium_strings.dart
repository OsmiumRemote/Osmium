import 'package:flutter/widgets.dart';

/// Lightweight zh/en string table for the Linux client.
///
/// The Chinese values come from the Windows app's `Strings/zh-CN/Resources.resw`
/// (`Nav_Section*`, `Host_*`, `Set_*`) so the Linux window reads the same as
/// the Windows one instead of inventing new wording.
class OsmiumStrings {
  const OsmiumStrings._(this._values);

  final Map<String, String> _values;

  String get(String key) => _values[key] ?? key;

  /// Long-form row descriptions: the English sentence is the lookup key, so the
  /// settings page keeps one literal while the Chinese table supplies the
  /// matching wording (Windows `*Desc` resources).
  String desc(String en) =>
      _values['desc:$en'] ?? _zhDescriptions[en] ?? en;

  // ---- shell / navigation (Nav_*) ----
  String get navThisDevice => get('navThisDevice');
  String get navMyDevices => get('navMyDevices');
  String get navRemoteAssist => get('navRemoteAssist');
  String get navSettings => get('navSettings');

  // ---- this device page (Host_*) ----
  String get deviceName => get('deviceName');
  String get deviceNameDesc => get('deviceNameDesc');
  String get deviceId => get('deviceId');
  String get accessCode => get('accessCode');
  String get resetAccessCode => get('resetAccessCode');
  String get resetAccessCodeDesc => get('resetAccessCodeDesc');
  String get status => get('status');
  String get statusConnected => get('statusConnected');
  String get statusConnecting => get('statusConnecting');
  String get statusOffline => get('statusOffline');
  String get sessionNone => get('sessionNone');
  String get sessionActive => get('sessionActive');
  String get activityLog => get('activityLog');
  String get copyShare => get('copyShare');
  String get copied => get('copied');
  String get showCode => get('showCode');
  String get hideCode => get('hideCode');

  // ---- my devices page ----
  String get myDevicesTitle => get('myDevicesTitle');
  String get myDevicesEmpty => get('myDevicesEmpty');
  String get myDevicesEmptyDesc => get('myDevicesEmptyDesc');
  String get recentSessions => get('recentSessions');
  String get connect => get('connect');

  // ---- remote assist page ----
  String get remoteAssistTitle => get('remoteAssistTitle');
  String get remoteAssistDesc => get('remoteAssistDesc');
  String get peerDeviceId => get('peerDeviceId');
  String get peerAccessCode => get('peerAccessCode');
  String get connectButton => get('connectButton');

  // ---- settings sections / rows (Host_Sec*, Set_*) ----
  String get secAccess => get('secAccess');
  String get secCapture => get('secCapture');
  String get secAudio => get('secAudio');
  String get secClipboard => get('secClipboard');
  String get secConnection => get('secConnection');
  String get secStartup => get('secStartup');
  String get secGamepad => get('secGamepad');
  String get rowFixedCode => get('rowFixedCode');
  String get rowAllowInput => get('rowAllowInput');
  String get rowRequireApproval => get('rowRequireApproval');
  String get rowApprovalTimeout => get('rowApprovalTimeout');
  String get rowDisplay => get('rowDisplay');
  String get rowFps => get('rowFps');
  String get rowBitrate => get('rowBitrate');
  String get rowCodec => get('rowCodec');
  String get rowEncoder => get('rowEncoder');
  String get rowHdr => get('rowHdr');
  String get rowYuv444 => get('rowYuv444');
  String get rowAudio => get('rowAudio');
  String get rowAudioChannels => get('rowAudioChannels');
  String get rowPrivacy => get('rowPrivacy');
  String get rowMicPlayback => get('rowMicPlayback');
  String get rowCursor => get('rowCursor');
  String get rowClipboard => get('rowClipboard');
  String get rowClipboardImages => get('rowClipboardImages');
  String get rowFileTransfer => get('rowFileTransfer');
  String get rowSignaling => get('rowSignaling');
  String get rowRelayOnly => get('rowRelayOnly');
  String get rowConservativeNat => get('rowConservativeNat');
  String get rowBypassProxy => get('rowBypassProxy');
  String get rowTheme => get('rowTheme');
  String get rowOsd => get('rowOsd');
  String get rowWindowMode => get('rowWindowMode');
  String get rowMinimizeToTray => get('rowMinimizeToTray');
  String get rowSwapFaces => get('rowSwapFaces');
  String get rowSwapTriggers => get('rowSwapTriggers');
  String get rowDeadzone => get('rowDeadzone');
  String get rowLanguage => get('rowLanguage');
  String get appliedFlags => get('appliedFlags');

  // ---- generic options ----
  String get optAuto => get('optAuto');
  String get optSystem => get('optSystem');
  String get optLight => get('optLight');
  String get optDark => get('optDark');
  String get optPrimary => get('optPrimary');
  String get optWindowed => get('optWindowed');
  String get optMaximized => get('optMaximized');
  String get optFullscreen => get('optFullscreen');
  String get optBorderless => get('optBorderless');
  String get optH264 => get('optH264');
  String get optHevc => get('optHevc');
  String get optAv1 => get('optAv1');
  String get optForceHardware => get('optForceHardware');
  String get optForceSoftware => get('optForceSoftware');
  String get optStereo => get('optStereo');
  String get optMono => get('optMono');
  String get optOff => get('optOff');
  String get optZh => get('optZh');
  String get optEn => get('optEn');
  String get optFollowSystem => get('optFollowSystem');

  static const zh = OsmiumStrings._(_zhValues);
  static const en = OsmiumStrings._(_enValues);

  static OsmiumStrings forLanguage(String language) =>
      language == 'en' ? en : zh;

  static OsmiumStrings of(BuildContext context) =>
      context.dependOnInheritedWidgetOfExactType<OsmiumI18n>()?.strings ?? zh;
}

/// Provides the active string table to the widget tree. Rebuilt by [OsmiumApp]
/// when the language preference changes.
class OsmiumI18n extends InheritedWidget {
  const OsmiumI18n({super.key, required this.strings, required super.child});

  final OsmiumStrings strings;

  @override
  bool updateShouldNotify(OsmiumI18n oldWidget) => oldWidget.strings != strings;
}

const Map<String, String> _zhValues = {
  // shell / nav — Nav_Section* in the Windows resources
  'navThisDevice': '本机设备',
  'navMyDevices': '我的设备',
  'navRemoteAssist': '远程协助',
  'navSettings': '设置',

  // this device page — Host_* keys
  'deviceName': '本机显示名称',
  'deviceNameDesc': '被连接时对方看到的名字',
  'deviceId': '设备 ID',
  'accessCode': '临时安全代码',
  'resetAccessCode': '刷新代码',
  'resetAccessCodeDesc': '刷新后旧代码立即失效',
  'status': '状态',
  'statusConnected': '服务器已连接',
  'statusConnecting': '正在连接服务器…',
  'statusOffline': '未连接服务器',
  'sessionNone': '当前没有任何远控会话',
  'sessionActive': '正在被远程控制',
  'activityLog': '运行日志',
  'copyShare': '复制并分享',
  'copied': '已复制 ✓',
  'showCode': '显示代码',
  'hideCode': '隐藏代码',

  // my devices
  'myDevicesTitle': '我的设备',
  'myDevicesEmpty': '还没有设备',
  'myDevicesEmptyDesc': '在另一台设备上登录同一账号，或使用设备 ID 直接连接',
  'recentSessions': '最近连接',
  'connect': '连接',

  // remote assist
  'remoteAssistTitle': '远程协助',
  'remoteAssistDesc': '输入对方的设备 ID 和安全代码，即可发起远程连接',
  'peerDeviceId': '对方设备 ID',
  'peerAccessCode': '安全代码',
  'connectButton': '连接',

  // settings sections — Host_Sec* keys
  'secAccess': '访问与安全',
  'secCapture': '采集与编码',
  'secAudio': '声音与权限',
  'secClipboard': '剪切板与文件',
  'secConnection': '连接',
  'secStartup': '启动',
  'secGamepad': '手柄映射',
  'rowFixedCode': '固定安全代码',
  'rowAllowInput': '允许远端键鼠与手柄操作',
  'rowRequireApproval': '被连接时需要确认',
  'rowApprovalTimeout': '确认超时',
  'rowDisplay': '共享显示器',
  'rowFps': '最高帧率上限',
  'rowBitrate': '最大码率上限',
  'rowCodec': '编码格式偏好',
  'rowEncoder': '编码器模式',
  'rowHdr': '启用 HDR 10-bit 色彩',
  'rowYuv444': '启用 YUV 4:4:4 无损色度采样',
  'rowAudio': '传输系统声音',
  'rowAudioChannels': '声道配置',
  'rowPrivacy': '允许远程开启隐私屏',
  'rowMicPlayback': '播放对方麦克风',
  'rowCursor': '采集本地鼠标指针',
  'rowClipboard': '共享剪切板',
  'rowClipboardImages': '同步剪切板图片',
  'rowFileTransfer': '允许文件传输',
  'rowSignaling': '服务器地址',
  'rowRelayOnly': '仅使用云端中继',
  'rowConservativeNat': '保守打洞模式',
  'rowBypassProxy': '绕过本地代理',
  'rowTheme': '外观主题',
  'rowOsd': '性能与状态 OSD',
  'rowWindowMode': '启动窗口模式',
  'rowMinimizeToTray': '最小化到系统托盘',
  'rowSwapFaces': '交换 A/B 与 X/Y 面键',
  'rowSwapTriggers': '交换左右扳机',
  'rowDeadzone': '摇杆死区',
  'rowLanguage': '界面语言',
  'appliedFlags': '生效的启动参数',

  // options
  'optAuto': '自动',
  'optSystem': '跟随系统',
  'optLight': '浅色',
  'optDark': '深色',
  'optPrimary': '主显示器',
  'optWindowed': '标准窗口',
  'optMaximized': '最大化',
  'optFullscreen': '全屏',
  'optBorderless': '无边框',
  'optH264': 'H.264',
  'optHevc': 'HEVC',
  'optAv1': 'AV1',
  'optForceHardware': '强制硬件编码',
  'optForceSoftware': '强制软件编码',
  'optStereo': '立体声 2.0',
  'optMono': '单声道 1.0',
  'optOff': '关闭',
  'optZh': '简体中文',
  'optEn': 'English',
  'optFollowSystem': '跟随系统',
};

const Map<String, String> _zhDescriptions = {
  'Name shown to peers when they connect': '被连接时对方看到的名字',
  'Resetting immediately invalidates the old access code': '刷新后旧代码立即失效',
  'Ask on this device before each incoming session is accepted': '每次被连接时先在本机确认',
  'Keyboard, mouse and gamepad from the peer; off = view only': '允许对方键鼠与手柄操作；关闭则只看画面',
  'Falls back automatically to keep a picture': '不支持时自动回退，保证出画面',
  'HEVC Main10 capture; falls back when the encoder lacks it': 'HEVC Main10 采集；编码器不支持时回退',
  'Lossless chroma sampling; falls back when unsupported': '无损色度采样；不支持时回退',
  'Hardware (NVENC) is lower latency and lighter on the CPU': '硬件 NVENC 延迟更低、CPU 更轻',
  'Send the system output as Opus to the peer': '把系统声音编码成 Opus 发给对方',
  'Stereo or mono; 5.1/7.1 needs a multistream-capable client': '立体声或单声道；5.1/7.1 需要支持多流的客户端',
  'Peer may switch a cover over this device': '允许对方在本机显示隐私屏',
  'Render the remote mic on the local sink (VirtualMic)': '把对方的麦克风渲染到本机扬声器',
  'Composite the pointer into the captured video': '把鼠标指针合成进画面',
  'Match the face-button layout the peer expects': '对齐对方期望的面键布局',
  'Exchange the analog trigger axes on the virtual pad': '交换虚拟手柄的左右扳机轴',
  'Bidirectional text sync while a session is active': '会话期间双向同步文本',
  'Also mirror screenshots and images, not just text': '除文本外也同步截图与图片',
  'Allow the peer to send files; they land in ~/Downloads': '允许对方发送文件，落到 ~/下载',
  'Fewer, slower P2P probes for routers that drop connections': '路由器易断流时减少探测并发',
  'Clear proxy environment so traffic never uses a local proxy': '清空代理环境，保证不走本地代理',
  'Skip NAT hole punching, always bridge through the cloud relay': '跳过 NAT 打洞，始终走云端中继',
  'Follow the desktop, or force light / dark': '跟随桌面，或强制浅色 / 深色',
  'Windowed / maximized / fullscreen': '标准窗口 / 最大化 / 全屏',
  'Show the status readout overlay in the corner': '在角落显示性能状态浮层',
  'The tray icon is a Stage 2 TODO (only the preference is remembered)': '托盘图标待实现（目前只记住偏好）',
  'Unanswered requests are denied after the timeout': '无人应答时按超时拒绝',
  'Only used when approval is required': '仅在需要确认时生效',
  'Off — raw stick values': '关闭 — 原始摇杆值',
  'Primary monitor': '主显示器',
  'Engine default': '引擎默认',
  'Default (server-advertised)': '默认（服务器下发）',
  'Do not composite the pointer into the captured video': '不把鼠标指针合成进画面',
  'Interface language: 简体中文 / English': '界面语言：简体中文 / English',
  'Optional permanent code, accepted alongside the temporary one': '可选固定代码，与临时安全代码同时有效',
  'Permanent code enabled': '已启用固定代码',
  'Logical monitor': '第',
  'engine defaults': '引擎默认值',
  'Status': '状态',
  'device': '设备',
  'daemon online': '守护进程在线',
  'daemon offline': '守护进程离线',
  'engine loaded': '引擎已加载',
  'engine unavailable': '引擎不可用',
  'caps default': '采集参数默认',
  'Signaling disconnected (auto-reconnecting)': '服务器未连接（自动重连中）',
  'Signaling connecting…': '正在连接服务器…',
  'Signaling registration blocked': '服务器注册被拒绝',
  'Disconnect': '断开连接',
  'Start service': '启动服务',
  'Stop service': '停止服务',
  'Refresh code': '刷新代码',
  'osmium-linux-daemon is running': '守护进程正在运行',
  'Signaling server': '服务器地址',
  'Access code': '安全代码',
  'Osmium Device ID': '设备 ID',
  'Session': '会话',
  'Session status will appear here once a peer connects; ': '对方连接后将在此显示会话状态；',
  'It is occupying this device code (the same identity.txt). Stop the ': '该进程占用了本机设备代码（同一 identity.txt）。先停止 ',
  'osmium-linux-host service first so the UI can accept sessions.': '再启动 osmium-linux-host 服务，界面才能接收会话。',
  'Stop the service to allow sessions.': '停止服务后才能接收会话。',
  'Not probed yet': '尚未探测',
  'not probed': '尚未探测',
  'this machine runs as the host (the controlled side).': '本机当前作为被控端运行。',
  'Linux Host · Stage 2': 'Linux 被控端 · 阶段 2',
};

const Map<String, String> _enValues = {
  'navThisDevice': 'This Device',
  'navMyDevices': 'My Devices',
  'navRemoteAssist': 'Remote Assist',
  'navSettings': 'Settings',

  'deviceName': 'Device name',
  'deviceNameDesc': 'Name shown to peers when they connect',
  'deviceId': 'Device ID',
  'accessCode': 'Temporary access code',
  'resetAccessCode': 'Reset code',
  'resetAccessCodeDesc': 'Resetting immediately invalidates the old code',
  'status': 'Status',
  'statusConnected': 'Signaling connected',
  'statusConnecting': 'Connecting to signaling…',
  'statusOffline': 'Signaling offline',
  'sessionNone': 'No remote-control session',
  'sessionActive': 'Remote-control session in progress',
  'activityLog': 'Activity log',
  'copyShare': 'Copy & share',
  'copied': 'Copied ✓',
  'showCode': 'Show code',
  'hideCode': 'Hide code',

  'myDevicesTitle': 'My Devices',
  'myDevicesEmpty': 'No devices yet',
  'myDevicesEmptyDesc': 'Sign in on another device, or connect with a device ID',
  'recentSessions': 'Recent sessions',
  'connect': 'Connect',

  'remoteAssistTitle': 'Remote Assist',
  'remoteAssistDesc': 'Enter the peer device ID and access code to start a session',
  'peerDeviceId': 'Peer device ID',
  'peerAccessCode': 'Access code',
  'connectButton': 'Connect',

  'secAccess': 'Access & Security',
  'secCapture': 'Capture & Encoding',
  'secAudio': 'Audio & Permissions',
  'secClipboard': 'Clipboard & Files',
  'secConnection': 'Connection',
  'secStartup': 'Startup',
  'secGamepad': 'Gamepad',
  'rowFixedCode': 'Fixed access code',
  'rowAllowInput': 'Allow remote input',
  'rowRequireApproval': 'Require approval to connect',
  'rowApprovalTimeout': 'Approval timeout',
  'rowDisplay': 'Shared display',
  'rowFps': 'Max frame rate',
  'rowBitrate': 'Max bitrate',
  'rowCodec': 'Codec preference',
  'rowEncoder': 'Encoder mode',
  'rowHdr': 'HDR 10-bit',
  'rowYuv444': 'YUV 4:4:4',
  'rowAudio': 'Transmit system audio',
  'rowAudioChannels': 'Audio channels',
  'rowPrivacy': 'Allow privacy screen',
  'rowMicPlayback': 'Play peer microphone',
  'rowCursor': 'Capture local cursor',
  'rowClipboard': 'Shared clipboard',
  'rowClipboardImages': 'Sync clipboard images',
  'rowFileTransfer': 'File transfer',
  'rowSignaling': 'Signaling server',
  'rowRelayOnly': 'Relay only',
  'rowConservativeNat': 'Conservative NAT punching',
  'rowBypassProxy': 'Bypass local proxy',
  'rowTheme': 'Appearance theme',
  'rowOsd': 'Performance OSD',
  'rowWindowMode': 'Window mode',
  'rowMinimizeToTray': 'Minimize to tray on startup',
  'rowSwapFaces': 'Swap A/B and X/Y',
  'rowSwapTriggers': 'Swap left/right triggers',
  'rowDeadzone': 'Stick deadzone',
  'rowLanguage': 'Language',
  'appliedFlags': 'Applied daemon flags',

  'optAuto': 'Auto',
  'optSystem': 'System',
  'optLight': 'Light',
  'optDark': 'Dark',
  'optPrimary': 'Primary monitor',
  'optWindowed': 'Windowed',
  'optMaximized': 'Maximized',
  'optFullscreen': 'Fullscreen',
  'optBorderless': 'Borderless',
  'optH264': 'H.264',
  'optHevc': 'HEVC',
  'optAv1': 'AV1',
  'optForceHardware': 'Force hardware',
  'optForceSoftware': 'Force software',
  'optStereo': 'Stereo 2.0',
  'optMono': 'Mono 1.0',
  'optOff': 'Off',
  'optZh': '简体中文',
  'optEn': 'English',
  'optFollowSystem': 'Follow system',
};