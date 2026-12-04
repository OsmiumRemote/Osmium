import 'package:flutter/material.dart';

import '../../state/host_controller.dart';
import '../theme/osmium_linux_theme.dart';
import '../widgets/osmium_card.dart';

/// Minimal host settings (Stage 1): device name, access code reset and the
/// start-minimized-to-tray switch (tray icon stubbed as a Stage 2 TODO).
/// Row layout follows the mac settings page rhythm.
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

  HostController get controller => widget.controller;

  @override
  void dispose() {
    _nameCtrl.dispose();
    super.dispose();
  }

  Future<void> _saveName() async {
    await controller.renameDevice(_nameCtrl.text);
    if (!mounted) return;
    setState(() {
      _nameDirty = false;
      _nameSavedFlash = '已保存';
    });
    await Future<void>.delayed(const Duration(milliseconds: 1500));
    if (mounted) setState(() => _nameSavedFlash = null);
  }

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return ListenableBuilder(
      listenable: controller,
      builder: (context, _) {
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
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        const OsmiumSectionHeader(title: '设备'),
                        OsmiumSettingsRow(
                          title: '设备名',
                          subtitle: '对端连接时显示的名称',
                          control: SizedBox(
                            width: 260,
                            child: Row(
                              children: [
                                Expanded(
                                  child: TextField(
                                    controller: _nameCtrl,
                                    decoration: const InputDecoration(
                                      isDense: true,
                                      border: OutlineInputBorder(),
                                    ),
                                    onChanged: (_) =>
                                        setState(() => _nameDirty = true),
                                    onSubmitted: (_) => _saveName(),
                                  ),
                                ),
                                const SizedBox(width: 8),
                                TextButton(
                                  onPressed: _nameDirty ? _saveName : null,
                                  child: Text(_nameSavedFlash ?? '保存'),
                                ),
                              ],
                            ),
                          ),
                        ),
                        Divider(height: 1, color: OsmiumLinuxTheme.divider(context)),
                        OsmiumSettingsRow(
                          title: '本设备ID',
                          subtitle: '与 osmium-linux-daemon 共享 '
                              '~/.config/osmium-linux-host/identity.txt',
                          control: Text(
                            controller.formattedDeviceId,
                            style: const TextStyle(
                              fontSize: 14,
                              fontWeight: FontWeight.w600,
                              fontFeatures: OsmiumLinuxTheme.tabular,
                            ),
                          ),
                        ),
                      ],
                    ),
                  ),
                  const OsmiumSectionHeader(
                    title: '访问',
                    caption: '临时访问码在本窗口每次启动时生成，不会写入磁盘。',
                  ),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: '临时访问码',
                          subtitle: '重置后旧访问码立即失效',
                          control: FilledButton.tonal(
                            onPressed: () {
                              controller.resetAccessCode();
                              ScaffoldMessenger.of(context).showSnackBar(
                                const SnackBar(
                                  content: Text('访问码已重置'),
                                  duration: Duration(seconds: 1),
                                ),
                              );
                            },
                            child: const Text('重置访问码'),
                          ),
                        ),
                      ],
                    ),
                  ),
                  const OsmiumSectionHeader(title: '启动'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: '启动时最小化到托盘',
                          subtitle: '托盘图标为 Stage 2 TODO（当前仅记住偏好）',
                          control: Switch(
                            value: controller.settings.startMinimizedToTray,
                            onChanged: controller.setStartMinimizedToTray,
                          ),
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
