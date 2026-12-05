import 'package:flutter/material.dart';

import '../../core/i18n/osmium_strings.dart';
import '../../services/ui/window_mode.dart';
import '../../state/host_controller.dart';
import '../theme/osmium_linux_theme.dart';
import '../widgets/osmium_card.dart';

/// Host settings page — Windows section parity, Chinese by default.
///
/// Sections mirror the Windows `SettingsPage` group headings (Access &
/// Security / Capture & Encoding / Audio & Permissions / Gamepad /
/// Clipboard & Files / Connection / Startup), and every row maps onto a real
/// osmium-linux-daemon flag; the page ends with the exact applied command line.
class SettingsPage extends StatefulWidget {
  const SettingsPage({super.key, required this.controller});

  final HostController controller;

  @override
  State<SettingsPage> createState() => _SettingsPageState();
}

class _SettingsPageState extends State<SettingsPage> {
  late final TextEditingController _nameCtrl = TextEditingController(
    text: widget.controller.identity.deviceName,
  );
  bool _nameDirty = false;
  String? _nameSavedFlash;

  late final TextEditingController _fixedCodeCtrl = TextEditingController(
    text: widget.controller.settings.fixedAccessCode,
  );
  late final TextEditingController _signalingCtrl = TextEditingController(
    text: widget.controller.settings.signalingOverride,
  );

  HostController get controller => widget.controller;

  @override
  void dispose() {
    _nameCtrl.dispose();
    _fixedCodeCtrl.dispose();
    _signalingCtrl.dispose();
    super.dispose();
  }

  Future<void> _saveName() async {
    await controller.renameDevice(_nameCtrl.text);
    if (!mounted) return;
    setState(() {
      _nameDirty = false;
      _nameSavedFlash = OsmiumStrings.of(context).copied;
    });
    await Future<void>.delayed(const Duration(milliseconds: 1500));
    if (mounted) setState(() => _nameSavedFlash = null);
  }

  Widget _dropdown<T>({
    required T value,
    required Map<T, String> options,
    required ValueChanged<T> onChanged,
  }) {
    return DropdownButton<T>(
      value: value,
      underline: const SizedBox.shrink(),
      items: options.entries
          .map((e) => DropdownMenuItem<T>(value: e.key, child: Text(e.value)))
          .toList(),
      onChanged: (v) {
        if (v != null) onChanged(v);
      },
    );
  }

  Widget _section(String title) => OsmiumSectionHeader(title: title);

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return ListenableBuilder(
      listenable: controller,
      builder: (context, _) {
        final s = controller.settings;
        final fpsText = s.maxFps == 0
            ? strings.desc('Engine default')
            : '${s.maxFps} fps';
        final bitrateText = s.maxBitrateKbps == 0
            ? strings.desc('Engine default')
            : '${(s.maxBitrateKbps / 1000).toStringAsFixed(0)} Mbps';
        final args = s.daemonVideoArgs;
        return SingleChildScrollView(
          padding: OsmiumLinuxTheme.pagePadding,
          child: Align(
            alignment: Alignment.topCenter,
            child: ConstrainedBox(
              constraints: const BoxConstraints(maxWidth: OsmiumLinuxTheme.pageMaxWidth),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  // ---- 访问与安全 -----------------------------------------
                  _section(strings.secAccess),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.deviceName,
                          subtitle: _nameSavedFlash ?? strings.desc('Name shown to peers when they connect'),
                          control: SizedBox(
                            width: 220,
                            child: TextField(
                              controller: _nameCtrl,
                              decoration: const InputDecoration(
                                isDense: true,
                                border: OutlineInputBorder(),
                              ),
                              onChanged: (_) {
                                if (!_nameDirty) setState(() => _nameDirty = true);
                              },
                              onSubmitted: (_) => _saveName(),
                            ),
                          ),
                        ),
                        if (_nameDirty)
                          Padding(
                            padding: const EdgeInsets.fromLTRB(16, 0, 16, 12),
                            child: Align(
                              alignment: Alignment.centerRight,
                              child: FilledButton(
                                onPressed: _saveName,
                                child: Text(strings.copied.isEmpty ? '' : strings.copied),
                              ),
                            ),
                          ),
                        OsmiumSettingsRow(
                          title: strings.deviceId,
                          subtitle: controller.identity.deviceId,
                          control: const SizedBox.shrink(),
                        ),
                        OsmiumSettingsRow(
                          title: strings.accessCode,
                          subtitle: strings.desc('Resetting immediately invalidates the old access code'),
                          control: Row(
                            mainAxisSize: MainAxisSize.min,
                            children: [
                              Text(
                                controller.accessCode,
                                style: const TextStyle(
                                  fontFeatures: [FontFeature.tabularFigures()],
                                  letterSpacing: 2,
                                  fontWeight: FontWeight.w600,
                                ),
                              ),
                              const SizedBox(width: 12),
                              OutlinedButton(
                                onPressed: controller.resetAccessCode,
                                child: Text(strings.resetAccessCode),
                              ),
                            ],
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowFixedCode,
                          subtitle: s.fixedAccessCode.isEmpty
                              ? strings.desc('Optional permanent code, accepted alongside the temporary one')
                              : strings.desc('Permanent code enabled'),
                          control: SizedBox(
                            width: 180,
                            child: TextField(
                              controller: _fixedCodeCtrl,
                              obscureText: true,
                              decoration: const InputDecoration(
                                isDense: true,
                                border: OutlineInputBorder(),
                                hintText: '••••••',
                              ),
                              onSubmitted: (v) => controller.setFixedAccessCode(v),
                            ),
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowRequireApproval,
                          subtitle: strings.desc('Ask on this device before each incoming session is accepted'),
                          control: Switch(
                            value: s.requireApproval,
                            onChanged: controller.setRequireApproval,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowApprovalTimeout,
                          subtitle: strings.desc('Only used when approval is required'),
                          control: _dropdown<int>(
                            value: s.approvalTimeoutSec,
                            options: const {15: '15 s', 30: '30 s', 60: '60 s', 120: '120 s'},
                            onChanged: controller.setApprovalTimeoutSec,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowAllowInput,
                          subtitle: strings.desc(
                              'Keyboard, mouse and gamepad from the peer; off = view only'),
                          control: Switch(
                            value: s.allowInput,
                            onChanged: controller.setAllowInput,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- 采集与编码 -----------------------------------------
                  _section(strings.secCapture),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.rowDisplay,
                          subtitle: s.displayIndex == 0
                              ? strings.optPrimary
                              : '${strings.desc('Logical monitor')} ${s.displayIndex}',
                          control: _dropdown<int>(
                            value: s.displayIndex,
                            options: {
                              0: strings.optPrimary,
                              1: '#2',
                              2: '#3',
                            },
                            onChanged: controller.setVideoDisplayIndex,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowFps,
                          subtitle: fpsText,
                          control: _dropdown<int>(
                            value: s.maxFps,
                            options: {
                              0: strings.optAuto,
                              30: '30 fps',
                              60: '60 fps',
                              120: '120 fps',
                            },
                            onChanged: controller.setVideoMaxFps,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowBitrate,
                          subtitle: bitrateText,
                          control: _dropdown<int>(
                            value: s.maxBitrateKbps,
                            options: {
                              0: strings.optAuto,
                              5000: '5 Mbps',
                              10000: '10 Mbps',
                              20000: '20 Mbps',
                              40000: '40 Mbps',
                            },
                            onChanged: controller.setVideoMaxBitrateKbps,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowCodec,
                          subtitle: strings.desc('Falls back automatically to keep a picture'),
                          control: _dropdown<String>(
                            value: s.codec,
                            options: {
                              'auto': strings.optAuto,
                              'h264': strings.optH264,
                              'hevc': strings.optHevc,
                              'av1': strings.optAv1,
                            },
                            onChanged: controller.setVideoCodec,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowHdr,
                          subtitle: strings.desc('HEVC Main10 capture; falls back when the encoder lacks it'),
                          control: Switch(
                            value: s.hdr,
                            onChanged: controller.setHdr,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowYuv444,
                          subtitle: strings.desc('Lossless chroma sampling; falls back when unsupported'),
                          control: Switch(
                            value: s.yuv444,
                            onChanged: controller.setYuv444,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowEncoder,
                          subtitle: strings.desc('Hardware (NVENC) is lower latency and lighter on the CPU'),
                          control: _dropdown<String>(
                            value: s.encoder,
                            options: {
                              'auto': strings.optAuto,
                              'hardware': strings.optForceHardware,
                              'software': strings.optForceSoftware,
                            },
                            onChanged: controller.setVideoEncoder,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- 声音与权限 -----------------------------------------
                  _section(strings.secAudio),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.rowAudio,
                          subtitle: strings.desc('Send the system output as Opus to the peer'),
                          control: Switch(
                            value: !s.audioMuted,
                            onChanged: (v) => controller.setAudioMuted(!v),
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowAudioChannels,
                          subtitle: strings.desc(
                              'Stereo or mono; 5.1/7.1 needs a multistream-capable client'),
                          control: _dropdown<int>(
                            value: s.audioChannels,
                            options: {2: strings.optStereo, 1: strings.optMono},
                            onChanged: controller.setAudioChannels,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowPrivacy,
                          subtitle: strings.desc('Peer may switch a cover over this device'),
                          control: Switch(
                            value: s.privacyScreen,
                            onChanged: controller.setPrivacyScreen,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowMicPlayback,
                          subtitle: strings.desc('Render the remote mic on the local sink (VirtualMic)'),
                          control: Switch(
                            value: s.micPlayback,
                            onChanged: controller.setMicPlayback,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowCursor,
                          subtitle: strings.desc('Composite the pointer into the captured video'),
                          control: Switch(
                            value: !s.hideCursor,
                            onChanged: (v) => controller.setHideCursor(!v),
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- 手柄映射 -------------------------------------------
                  _section(strings.secGamepad),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.rowSwapFaces,
                          subtitle: strings.desc('Match the face-button layout the peer expects'),
                          control: Switch(
                            value: s.gamepadSwapFaces,
                            onChanged: controller.setGamepadSwapFaces,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowSwapTriggers,
                          subtitle: strings.desc('Exchange the analog trigger axes on the virtual pad'),
                          control: Switch(
                            value: s.gamepadSwapTriggers,
                            onChanged: controller.setGamepadSwapTriggers,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowDeadzone,
                          subtitle: s.gamepadDeadzone == 0
                              ? strings.desc('Off — raw stick values')
                              : '${s.gamepadDeadzone}%',
                          control: _dropdown<int>(
                            value: s.gamepadDeadzone,
                            options: const {0: '0', 5: '5%', 10: '10%', 20: '20%', 30: '30%'},
                            onChanged: controller.setGamepadDeadzone,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- 剪切板与文件 ---------------------------------------
                  _section(strings.secClipboard),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.rowClipboard,
                          subtitle: strings.desc('Bidirectional text sync while a session is active'),
                          control: Switch(
                            value: s.sharedClipboard,
                            onChanged: controller.setSharedClipboard,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowClipboardImages,
                          subtitle: strings.desc('Also mirror screenshots and images, not just text'),
                          control: Switch(
                            value: s.sharedClipboardImages,
                            onChanged: controller.setSharedClipboardImages,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowFileTransfer,
                          subtitle: strings.desc('Allow the peer to send files; they land in ~/Downloads'),
                          control: Switch(
                            value: s.fileTransfer,
                            onChanged: controller.setFileTransfer,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- 连接 -----------------------------------------------
                  _section(strings.secConnection),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.rowSignaling,
                          subtitle: s.signalingOverride.isEmpty
                              ? strings.desc('Default (server-advertised)')
                              : s.signalingOverride,
                          control: SizedBox(
                            width: 260,
                            child: TextField(
                              controller: _signalingCtrl,
                              decoration: const InputDecoration(
                                isDense: true,
                                border: OutlineInputBorder(),
                                hintText: 'wss://host:port',
                              ),
                              onSubmitted: controller.setSignalingOverride,
                            ),
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowConservativeNat,
                          subtitle: strings.desc(
                              'Fewer, slower P2P probes for routers that drop connections'),
                          control: Switch(
                            value: s.conservativeNat,
                            onChanged: controller.setConservativeNat,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowBypassProxy,
                          subtitle: strings.desc(
                              'Clear proxy environment so traffic never uses a local proxy'),
                          control: Switch(
                            value: s.bypassLocalProxy,
                            onChanged: controller.setBypassLocalProxy,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowRelayOnly,
                          subtitle: strings.desc(
                              'Skip NAT hole punching, always bridge through the cloud relay'),
                          control: Switch(
                            value: s.relayOnly,
                            onChanged: controller.setRelayOnly,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- 启动 -----------------------------------------------
                  _section(strings.secStartup),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.rowLanguage,
                          subtitle: strings.desc('Interface language: 简体中文 / English'),
                          control: _dropdown<String>(
                            value: s.language,
                            options: {'zh': strings.optZh, 'en': strings.optEn},
                            onChanged: controller.setLanguage,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowTheme,
                          subtitle: strings.desc('Follow the desktop, or force light / dark'),
                          control: _dropdown<String>(
                            value: s.theme,
                            options: {
                              'system': strings.optFollowSystem,
                              'light': strings.optLight,
                              'dark': strings.optDark,
                            },
                            onChanged: controller.setTheme,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowOsd,
                          subtitle: strings.desc('Show the status readout overlay in the corner'),
                          control: Switch(
                            value: s.showOsd,
                            onChanged: controller.setShowOsd,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowWindowMode,
                          subtitle: strings.desc('Windowed / maximized / fullscreen'),
                          control: _dropdown<String>(
                            value: s.windowMode,
                            options: {
                              'windowed': strings.optWindowed,
                              'maximized': strings.optMaximized,
                              'fullscreen': strings.optFullscreen,
                              'borderless': strings.optBorderless,
                            },
                            onChanged: (v) {
                              controller.setWindowMode(v);
                              WindowModeService.apply(v);
                            },
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: strings.rowMinimizeToTray,
                          subtitle: strings.desc(
                              'The tray icon is a Stage 2 TODO (only the preference is remembered)'),
                          control: Switch(
                            value: s.startMinimizedToTray,
                            onChanged: controller.setStartMinimizedToTray,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- 生效参数 -------------------------------------------
                  _section(strings.appliedFlags),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          first: true,
                          title: strings.appliedFlags,
                          subtitle: args.isEmpty
                              ? 'osmium-linux-daemon (${strings.desc('engine defaults')})'
                              : 'osmium-linux-daemon ${args.join(' ')}',
                          control: const SizedBox.shrink(),
                        ),
                      ],
                    ),
                  ),

                  const SizedBox(height: 18),
                  Text(
                    'Osmium Linux · ${strings.desc('Flutter shell')}',
                    style: TextStyle(fontSize: 11, color: secondary, height: 1.5),
                  ),
                ],
              ),
            ),
          ),
        );
      },
    );
  }
}