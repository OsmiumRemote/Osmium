import 'package:flutter/material.dart';

import '../../services/ui/window_mode.dart';
import '../../state/host_controller.dart';
import '../theme/osmium_linux_theme.dart';
import '../widgets/osmium_card.dart';

/// Host settings, grouped like the Windows app so the same control surface is
/// recognisable across platforms: Access & Security, Capture & Encoding,
/// Audio & Permissions, Clipboard & Files, Connection, Startup.
///
/// Every control maps onto a real osmium-linux-daemon flag; the block at the
/// bottom prints the exact command line so the persisted preferences can be
/// applied to the service unit.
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
      _nameSavedFlash = 'Saved';
    });
    await Future<void>.delayed(const Duration(milliseconds: 1500));
    if (mounted) setState(() => _nameSavedFlash = null);
  }

  String get _fpsText => controller.settings.maxFps == 0
      ? 'Engine default'
      : 'Capped at ${controller.settings.maxFps} fps';

  String get _bitrateText => controller.settings.maxBitrateKbps == 0
      ? 'Engine default'
      : 'Capped at ${(controller.settings.maxBitrateKbps / 1000).toStringAsFixed(0)} Mbps';

  String get _daemonArgsLine {
    final args = controller.settings.daemonVideoArgs;
    return args.isEmpty
        ? 'osmium-linux-daemon (engine defaults)'
        : 'osmium-linux-daemon ${args.join(' ')}';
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

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return ListenableBuilder(
      listenable: controller,
      builder: (context, _) {
        final s = controller.settings;
        return SingleChildScrollView(
          padding: OsmiumLinuxTheme.pagePadding,
          child: Center(
            child: ConstrainedBox(
              constraints: const BoxConstraints(
                maxWidth: OsmiumLinuxTheme.pageMaxWidth,
              ),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  // ---- Access & Security -------------------------------------
                  const OsmiumSectionHeader(title: 'Access & Security'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Device name',
                          subtitle: _nameSavedFlash ?? 'Name shown to peers when they connect',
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
                                child: const Text('Save name'),
                              ),
                            ),
                          ),
                        OsmiumSettingsRow(
                          title: 'Device ID',
                          subtitle: 'Shared with osmium-linux-daemon via '
                              '${controller.identity.deviceId}',
                          control: const SizedBox.shrink(),
                        ),
                        OsmiumSettingsRow(
                          title: 'Temporary access code',
                          subtitle: 'Resetting immediately invalidates the old access code',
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
                                child: const Text('Reset access code'),
                              ),
                            ],
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Fixed access code',
                          subtitle: s.fixedAccessCode.isEmpty
                              ? 'Optional permanent code, accepted alongside the temporary one'
                              : 'Permanent code enabled',
                          control: SizedBox(
                            width: 180,
                            child: TextField(
                              controller: _fixedCodeCtrl,
                              obscureText: true,
                              decoration: const InputDecoration(
                                isDense: true,
                                border: OutlineInputBorder(),
                                hintText: 'at least 4 chars',
                              ),
                              onSubmitted: (v) => controller.setFixedAccessCode(v),
                            ),
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Require approval to connect',
                          subtitle: 'Ask on this device before each incoming session is accepted',
                          control: Switch(
                            value: s.requireApproval,
                            onChanged: controller.setRequireApproval,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Approval timeout',
                          subtitle: s.requireApproval
                              ? 'Unanswered requests are denied after ${s.approvalTimeoutSec}s'
                              : 'Only used when approval is required',
                          control: _dropdown<int>(
                            value: s.approvalTimeoutSec,
                            options: const {
                              15: '15 s',
                              30: '30 s',
                              60: '60 s',
                              120: '120 s',
                            },
                            onChanged: controller.setApprovalTimeoutSec,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Allow remote input',
                          subtitle: 'Keyboard, mouse and gamepad from the peer; off = view only',
                          control: Switch(
                            value: s.allowInput,
                            onChanged: controller.setAllowInput,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- Capture & Encoding ------------------------------------
                  const OsmiumSectionHeader(title: 'Capture & Encoding'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Shared display',
                          subtitle: s.displayIndex == 0
                              ? 'Primary monitor'
                              : 'Logical monitor ${s.displayIndex}',
                          control: _dropdown<int>(
                            value: s.displayIndex,
                            options: const {0: 'Primary', 1: '#2', 2: '#3'},
                            onChanged: controller.setVideoDisplayIndex,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Max frame rate',
                          subtitle: _fpsText,
                          control: _dropdown<int>(
                            value: s.maxFps,
                            options: const {
                              0: 'Auto',
                              30: '30 fps',
                              60: '60 fps',
                              120: '120 fps',
                            },
                            onChanged: controller.setVideoMaxFps,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Max bitrate',
                          subtitle: _bitrateText,
                          control: _dropdown<int>(
                            value: s.maxBitrateKbps,
                            options: const {
                              0: 'Auto',
                              5000: '5 Mbps',
                              10000: '10 Mbps',
                              20000: '20 Mbps',
                              40000: '40 Mbps',
                            },
                            onChanged: controller.setVideoMaxBitrateKbps,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Codec preference',
                          subtitle: 'Falls back automatically to keep a picture',
                          control: _dropdown<String>(
                            value: s.codec,
                            options: const {
                              'auto': 'Auto',
                              'h264': 'H.264',
                              'hevc': 'HEVC',
                              'av1': 'AV1',
                            },
                            onChanged: controller.setVideoCodec,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'HDR 10-bit',
                          subtitle: 'HEVC Main10 capture; falls back when the encoder lacks it',
                          control: Switch(
                            value: s.hdr,
                            onChanged: controller.setHdr,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'YUV 4:4:4',
                          subtitle: 'Lossless chroma sampling; falls back when unsupported',
                          control: Switch(
                            value: s.yuv444,
                            onChanged: controller.setYuv444,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Encoder mode',
                          subtitle: 'Hardware (NVENC) is lower latency and lighter on the CPU',
                          control: _dropdown<String>(
                            value: s.encoder,
                            options: const {
                              'auto': 'Auto',
                              'hardware': 'Force hardware',
                              'software': 'Force software',
                            },
                            onChanged: controller.setVideoEncoder,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- Audio & Permissions -----------------------------------
                  const OsmiumSectionHeader(title: 'Audio & Permissions'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Transmit system audio',
                          subtitle: 'Send the system output as Opus to the peer',
                          control: Switch(
                            value: !s.audioMuted,
                            onChanged: (v) => controller.setAudioMuted(!v),
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Audio channels',
                          subtitle: 'Stereo or mono; 5.1/7.1 needs a multistream-capable client',
                          control: _dropdown<int>(
                            value: s.audioChannels,
                            options: const {2: 'Stereo 2.0', 1: 'Mono 1.0'},
                            onChanged: controller.setAudioChannels,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Allow privacy screen',
                          subtitle: 'Peer may switch a cover over this device',
                          control: Switch(
                            value: s.privacyScreen,
                            onChanged: controller.setPrivacyScreen,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Play peer microphone',
                          subtitle: 'Render the remote mic on the local sink (VirtualMic)',
                          control: Switch(
                            value: s.micPlayback,
                            onChanged: controller.setMicPlayback,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Capture local cursor',
                          subtitle: 'Composite the pointer into the captured video',
                          control: Switch(
                            value: !s.hideCursor,
                            onChanged: (v) => controller.setHideCursor(!v),
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- Gamepad -----------------------------------------------
                  const OsmiumSectionHeader(title: 'Gamepad'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Swap A/B and X/Y',
                          subtitle: 'Match the face-button layout the peer expects',
                          control: Switch(
                            value: s.gamepadSwapFaces,
                            onChanged: controller.setGamepadSwapFaces,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Swap left/right triggers',
                          subtitle: 'Exchange the analog trigger axes on the virtual pad',
                          control: Switch(
                            value: s.gamepadSwapTriggers,
                            onChanged: controller.setGamepadSwapTriggers,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Stick deadzone',
                          subtitle: s.gamepadDeadzone == 0
                              ? 'Off — raw stick values'
                              : 'Ignores the inner ${s.gamepadDeadzone}% of stick travel',
                          control: _dropdown<int>(
                            value: s.gamepadDeadzone,
                            options: const {
                              0: 'Off',
                              5: '5%',
                              10: '10%',
                              20: '20%',
                              30: '30%',
                            },
                            onChanged: controller.setGamepadDeadzone,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- Clipboard & Files -------------------------------------
                  const OsmiumSectionHeader(title: 'Clipboard & Files'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Shared clipboard',
                          subtitle: 'Bidirectional text sync while a session is active',
                          control: Switch(
                            value: s.sharedClipboard,
                            onChanged: controller.setSharedClipboard,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Sync clipboard images',
                          subtitle: 'Also mirror screenshots and images, not just text',
                          control: Switch(
                            value: s.sharedClipboardImages,
                            onChanged: controller.setSharedClipboardImages,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'File transfer',
                          subtitle: 'Allow the peer to send files; they land in ~/Downloads',
                          control: Switch(
                            value: s.fileTransfer,
                            onChanged: controller.setFileTransfer,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- Connection --------------------------------------------
                  const OsmiumSectionHeader(title: 'Connection'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Signaling server',
                          subtitle: s.signalingOverride.isEmpty
                              ? 'Default (server-advertised)'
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
                          title: 'Conservative NAT punching',
                          subtitle: 'Fewer, slower P2P probes for routers that drop connections',
                          control: Switch(
                            value: s.conservativeNat,
                            onChanged: controller.setConservativeNat,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Bypass local proxy',
                          subtitle: 'Clear proxy environment so traffic never uses a local proxy',
                          control: Switch(
                            value: s.bypassLocalProxy,
                            onChanged: controller.setBypassLocalProxy,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Relay only',
                          subtitle: 'Skip NAT hole punching, always bridge through the cloud relay',
                          control: Switch(
                            value: s.relayOnly,
                            onChanged: controller.setRelayOnly,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- Startup -----------------------------------------------
                  const OsmiumSectionHeader(title: 'Startup'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Appearance theme',
                          subtitle: 'Follow the desktop, or force light / dark',
                          control: _dropdown<String>(
                            value: s.theme,
                            options: const {
                              'system': 'System',
                              'light': 'Light',
                              'dark': 'Dark',
                            },
                            onChanged: controller.setTheme,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Window mode',
                          subtitle: 'Windowed / maximized / fullscreen',
                          control: _dropdown<String>(
                            value: s.windowMode,
                            options: const {
                              'windowed': 'Windowed',
                              'maximized': 'Maximized',
                              'fullscreen': 'Fullscreen',
                              'borderless': 'Borderless',
                            },
                            onChanged: (v) {
                              controller.setWindowMode(v);
                              WindowModeService.apply(v);
                            },
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Performance OSD',
                          subtitle: 'Show the status readout overlay in the corner',
                          control: Switch(
                            value: s.showOsd,
                            onChanged: controller.setShowOsd,
                          ),
                        ),
                        OsmiumSettingsRow(
                          title: 'Minimize to tray on startup',
                          subtitle: 'The tray icon is a Stage 2 TODO (only the preference is remembered)',
                          control: Switch(
                            value: controller.settings.startMinimizedToTray,
                            onChanged: controller.setStartMinimizedToTray,
                          ),
                        ),
                      ],
                    ),
                  ),

                  // ---- Applied daemon flags ----------------------------------
                  const OsmiumSectionHeader(title: 'Applied daemon flags'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Command line',
                          subtitle: _daemonArgsLine,
                          control: const SizedBox.shrink(),
                        ),
                      ],
                    ),
                  ),

                  const SizedBox(height: 18),
                  Text(
                    'Osmium Linux Host · Stage 1 (Flutter shell + signaling)\n'
                    'engine: ${controller.engineStatus}',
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