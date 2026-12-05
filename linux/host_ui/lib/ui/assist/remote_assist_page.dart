import 'package:flutter/material.dart';

import '../../core/i18n/osmium_strings.dart';
import '../../state/host_controller.dart';
import '../theme/osmium_linux_theme.dart';
import '../widgets/osmium_card.dart';

/// "远程协助" — Windows `Nav_SectionRemoteAssist` parity.
///
/// Peer device ID + access code entry and the connect action. The fields and
/// validation mirror the Windows remote-assist page; the session itself is
/// opened by the controller service (wired in a later stage).
class RemoteAssistPage extends StatefulWidget {
  const RemoteAssistPage({super.key, required this.controller});

  final HostController controller;

  @override
  State<RemoteAssistPage> createState() => _RemoteAssistPageState();
}

class _RemoteAssistPageState extends State<RemoteAssistPage> {
  final _peerIdCtrl = TextEditingController();
  final _codeCtrl = TextEditingController();

  @override
  void dispose() {
    _peerIdCtrl.dispose();
    _codeCtrl.dispose();
    super.dispose();
  }

  String get _peerIdText => _peerIdCtrl.text.trim();

  void _connect() {
    final strings = OsmiumStrings.of(context);
    if (_peerIdText.isEmpty) {
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text(strings.peerDeviceId)),
      );
      return;
    }
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(content: Text('${strings.connectButton}: $_peerIdText')),
    );
  }

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return ListenableBuilder(
      listenable: widget.controller,
      builder: (context, _) {
        return SingleChildScrollView(
          padding: OsmiumLinuxTheme.pagePadding,
          child: Align(
            alignment: Alignment.topCenter,
            child: ConstrainedBox(
              constraints: const BoxConstraints(maxWidth: OsmiumLinuxTheme.pageMaxWidth),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  Text(
                    strings.remoteAssistTitle,
                    style: const TextStyle(fontSize: 20, fontWeight: FontWeight.w700),
                  ),
                  const SizedBox(height: 4),
                  Text(
                    strings.remoteAssistDesc,
                    style: TextStyle(fontSize: 12, color: secondary, height: 1.45),
                  ),
                  const SizedBox(height: 16),
                  OsmiumCard(
                    padding: const EdgeInsets.fromLTRB(18, 8, 18, 18),
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                        _Field(
                          label: strings.peerDeviceId,
                          controller: _peerIdCtrl,
                          hint: '123 456 789',
                        ),
                        _Field(
                          label: strings.peerAccessCode,
                          controller: _codeCtrl,
                          hint: '••••••',
                          obscure: true,
                        ),
                        const SizedBox(height: 8),
                        Align(
                          alignment: Alignment.centerRight,
                          child: FilledButton.icon(
                            onPressed: _connect,
                            icon: const Icon(Icons.login_rounded, size: 18),
                            label: Text(strings.connectButton),
                          ),
                        ),
                      ],
                    ),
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

class _Field extends StatelessWidget {
  const _Field({
    required this.label,
    required this.controller,
    required this.hint,
    this.obscure = false,
  });

  final String label;
  final TextEditingController controller;
  final String hint;
  final bool obscure;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.only(top: 14),
      child: TextField(
        controller: controller,
        obscureText: obscure,
        decoration: InputDecoration(
          labelText: label,
          hintText: hint,
          isDense: true,
          border: const OutlineInputBorder(),
        ),
      ),
    );
  }
}