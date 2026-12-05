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
      _nameSavedFlash = 'Saved';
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
                        const OsmiumSectionHeader(title: 'Device'),
                        OsmiumSettingsRow(
                          title: 'Device name',
                          subtitle: 'Name shown to peers when they connect',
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
                                  child: Text(_nameSavedFlash ?? 'Save'),
                                ),
                              ],
                            ),
                          ),
                        ),
                        Divider(height: 1, color: OsmiumLinuxTheme.divider(context)),
                        OsmiumSettingsRow(
                          title: 'Device ID',
                          subtitle: 'Shared with osmium-linux-daemon via '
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
                    title: 'Access',
                    caption: 'A temporary access code is generated every time this window '
                        'starts; it is never written to disk.',
                  ),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Temporary access code',
                          subtitle: 'Resetting immediately invalidates the old access code',
                          control: FilledButton.tonal(
                            onPressed: () {
                              controller.resetAccessCode();
                              ScaffoldMessenger.of(context).showSnackBar(
                                const SnackBar(
                                  content: Text('Access code reset'),
                                  duration: Duration(seconds: 1),
                                ),
                              );
                            },
                            child: const Text('Reset access code'),
                          ),
                        ),
                      ],
                    ),
                  ),
                  const OsmiumSectionHeader(title: 'Startup'),
                  OsmiumCard(
                    padding: EdgeInsets.zero,
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        OsmiumSettingsRow(
                          title: 'Minimize to tray on startup',
                          subtitle: 'The tray icon is a Stage 2 TODO (currently only the preference is remembered)',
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
