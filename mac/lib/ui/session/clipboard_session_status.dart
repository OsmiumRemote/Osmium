import 'package:flutter/widgets.dart';
import 'package:macos_ui/macos_ui.dart';

import '../../services/session/session_clipboard.dart';
import '../widgets/osmium_card.dart';

class ClipboardSessionStatus extends StatefulWidget {
  const ClipboardSessionStatus({
    super.key,
    required this.clipboard,
    required this.paused,
    required this.isHost,
    required this.chooseFileDestination,
  });

  final SessionClipboard clipboard;
  final bool paused;
  final bool isHost;
  final Future<String?> Function() chooseFileDestination;

  @override
  State<ClipboardSessionStatus> createState() => _ClipboardSessionStatusState();
}

class _ClipboardSessionStatusState extends State<ClipboardSessionStatus> {
  static final _nameControls = RegExp(
    r'[\x00-\x1f\x7f-\x9f\u2028-\u202e\u2066-\u2069]',
  );
  bool _choosing = false;

  Future<void> _pasteFiles(Object offer) async {
    final clipboard = widget.clipboard;
    if (_choosing || clipboard.pendingFileOfferToken != offer) return;
    setState(() => _choosing = true);
    try {
      final path = await widget.chooseFileDestination();
      if (mounted && path != null && identical(clipboard, widget.clipboard)) {
        await clipboard.pasteFilesToDirectory(path, expectedOfferToken: offer);
      }
    } finally {
      if (mounted) setState(() => _choosing = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final offer = widget.paused ? null : widget.clipboard.pendingFileOfferToken;
    return SizedBox(
      height: 30,
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 12),
        child: Row(
          mainAxisAlignment: MainAxisAlignment.end,
          spacing: 8,
          children: [
            Flexible(
              child: Semantics(
                liveRegion: true,
                child: Text(
                  _label(),
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: MacosTheme.of(context).typography.footnote,
                ),
              ),
            ),
            if (offer != null)
              OsmiumButton(
                secondary: true,
                controlSize: ControlSize.small,
                onPressed: _choosing ? null : () => _pasteFiles(offer),
                child: const Text('选择保存位置'),
              ),
          ],
        ),
      ),
    );
  }

  String _label() {
    final status = widget.clipboard.status;
    final peer = widget.isHost ? '控制端' : '被控端';
    final summary = widget.clipboard.pendingFileOfferSummary;
    if (widget.paused) return '剪贴板同步已暂停';
    return switch (status) {
      (phase: 'tooLarge', incoming: _, file: _) => '剪贴板过大，无法粘贴',
      (phase: 'transferring', incoming: _, file: _) => '正在同步剪贴板',
      (phase: 'offered', incoming: true, file: true) when summary != null =>
        '文件：${summary.firstName.replaceAll(_nameControls, ' ')} 已准备好粘贴',
      (phase: 'offered', incoming: true, file: true) => '文件已准备好粘贴',
      (phase: 'synced', incoming: true, file: _) => '剪贴板已从${peer}同步',
      (phase: 'synced', incoming: false, file: _) => '剪贴板已同步至$peer',
      (phase: 'failed', incoming: _, file: _) => '剪贴板同步失败',
      (phase: 'paused', incoming: _, file: _) => '剪贴板同步已暂停',
      (phase: 'cancelled', incoming: _, file: _) => '剪贴板同步已取消',
      _ => '剪贴板未同步',
    };
  }
}
