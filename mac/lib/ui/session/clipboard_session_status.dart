import 'dart:async';

import 'package:flutter/cupertino.dart' show CupertinoIcons;
import 'package:flutter/widgets.dart';
import 'package:macos_glass/macos_glass.dart' show GlassMenuItem, showGlassMenu;
import 'package:macos_ui/macos_ui.dart';

import '../../services/session/session_clipboard.dart';
import '../widgets/osmium_card.dart';
import '../widgets/osmium_dialogs.dart';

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
  static final _singleLineControls = RegExp(
    r'[\x00-\x1f\x7f-\x9f\u2028-\u202e\u2066-\u2069]',
  );

  bool _choosingFileDestination = false;

  Future<void> _pasteFiles(Object token) async {
    final clipboard = widget.clipboard;
    if (_choosingFileDestination) return;
    if (clipboard.pendingFileOfferToken != token) {
      OsmiumToast.show(context, '待接收文件已更改或过期');
      return;
    }
    setState(() => _choosingFileDestination = true);
    String? destination;
    try {
      destination = await widget.chooseFileDestination();
    } on Exception {
      if (mounted) OsmiumToast.show(context, '无法打开文件夹选择器');
    } finally {
      if (mounted) setState(() => _choosingFileDestination = false);
    }
    if (!mounted ||
        !identical(widget.clipboard, clipboard) ||
        destination == null) {
      return;
    }
    if (clipboard.pendingFileOfferToken != token) {
      OsmiumToast.show(context, '待接收文件已更改或过期');
      return;
    }
    await clipboard.pasteFilesToDirectory(
      destination,
      expectedOfferToken: token,
    );
  }

  @override
  Widget build(BuildContext context) {
    final clipboard = widget.clipboard;
    final incomingContent = clipboard.incomingContentStatus;
    final outgoingContent = clipboard.outgoingContentStatus;
    final incomingFile = clipboard.incomingFileStatus;
    final outgoingFile = clipboard.outgoingFileStatus;
    final offer = clipboard.incomingContentOffer;
    final fileOffer = clipboard.pendingFileOfferToken;
    final fileSummary = clipboard.pendingFileOfferSummary;
    final receivingFiles = incomingFile?.phase == 'transferring';
    final actions = <GlassMenuItem<VoidCallback?>>[
      if (receivingFiles)
        GlassMenuItem(value: clipboard.cancelFileRequest, label: '取消文件接收'),
      if (fileOffer != null)
        GlassMenuItem(
          value: () => unawaited(_pasteFiles(fileOffer)),
          label: '选择文件保存位置',
          enabled: !_choosingFileDestination,
        ),
      if (clipboard.canCancelContentRequest)
        GlassMenuItem(value: clipboard.cancelContentRequest, label: '取消内容接收')
      else if (offer != null)
        GlassMenuItem(
          value: () async {
            await clipboard.requestContent(offer);
          },
          label: '接收剪贴板',
        ),
    ];
    final statuses = <({String phase, bool incoming, bool file, String label})>[
      if (!widget.paused) ...[
        if (fileSummary != null)
          (
            phase: 'offered',
            incoming: true,
            file: true,
            label: _readyFileLabel(fileSummary.firstName, fileSummary.count),
          ),
        if (incomingFile != null &&
            (incomingFile.phase != 'offered' || fileSummary == null))
          (
            phase: incomingFile.phase,
            incoming: true,
            file: true,
            label: _label(
              incomingFile.phase,
              incoming: true,
              file: true,
              progress: incomingFile.progress,
            ),
          ),
        if (outgoingFile != null)
          (
            phase: outgoingFile.phase,
            incoming: false,
            file: true,
            label: _label(
              outgoingFile.phase,
              incoming: false,
              file: true,
              progress: outgoingFile.progress,
            ),
          ),
        if (incomingContent != null)
          (
            phase: incomingContent.phase,
            incoming: true,
            file: false,
            label: _label(incomingContent.phase, incoming: true),
          ),
        if (outgoingContent != null)
          (
            phase: outgoingContent.phase,
            incoming: false,
            file: false,
            label: _label(outgoingContent.phase, incoming: false),
          ),
      ],
    ];
    String label = widget.paused ? '剪贴板同步已暂停' : '剪贴板未同步';
    var priority = 0;
    for (final status in statuses) {
      final next = switch (status.phase) {
        'transferring' => 6,
        'offered' when status.incoming => 5,
        'failed' || 'cancelled' || 'expired' || 'paused' => 4,
        'offered' => 3,
        'synced' => 2,
        _ => 1,
      };
      if (next > priority) {
        priority = next;
        label = status.label;
      }
    }
    final menu = <GlassMenuItem<VoidCallback?>>[
      for (final status in statuses)
        GlassMenuItem(
          value: null,
          label:
              '${status.incoming ? '接收' : '发送'}${status.file ? '文件' : '内容'} · ${status.label}',
          enabled: false,
        ),
      if (!widget.paused) ...actions,
    ];
    final theme = MacosTheme.of(context);
    return Container(
      height: 34,
      padding: const EdgeInsets.symmetric(horizontal: 12),
      decoration: BoxDecoration(
        color: theme.canvasColor,
        border: Border(bottom: BorderSide(color: theme.dividerColor)),
      ),
      child: Align(
        alignment: Alignment.centerRight,
        child: Builder(
          builder: (buttonContext) {
            final text = Text(
              label,
              maxLines: 1,
              overflow: TextOverflow.ellipsis,
            );
            if (widget.paused || (menu.length < 2 && actions.isEmpty)) {
              return Semantics(
                liveRegion: true,
                child: DefaultTextStyle(
                  style: theme.typography.footnote,
                  child: text,
                ),
              );
            }
            return OsmiumButton(
              secondary: true,
              controlSize: ControlSize.small,
              onPressed: () async {
                final box = buttonContext.findRenderObject()! as RenderBox;
                final item = await showGlassMenu(
                  buttonContext,
                  anchor: box.localToGlobal(Offset.zero) & box.size,
                  minWidth: 248,
                  items: menu,
                );
                if (context.mounted) item?.value?.call();
              },
              child: Row(
                mainAxisSize: MainAxisSize.min,
                spacing: 5,
                children: [
                  Flexible(child: Semantics(liveRegion: true, child: text)),
                  const Icon(CupertinoIcons.chevron_down, size: 9),
                ],
              ),
            );
          },
        ),
      ),
    );
  }

  String _readyFileLabel(String firstName, int count) {
    final name = firstName.replaceAll(_singleLineControls, ' ');
    final summary = count == 1 ? name : '$name 等 $count 项';
    return '文件：$summary 已准备好粘贴';
  }

  String _label(
    String phase, {
    required bool incoming,
    bool file = false,
    double? progress,
  }) {
    final item = file ? '剪贴板文件' : '剪贴板';
    final percent = progress == null ? '' : ' ${(progress * 100).round()}%';
    final peerRole = widget.isHost ? '控制端' : '被控端';
    return switch (phase) {
      'offered' when file && incoming => '剪贴板文件已准备好粘贴',
      'offered' when incoming => '剪贴板已准备好粘贴',
      'offered' => '等待${peerRole}接收$item',
      'transferring' when file =>
        incoming ? '正在接收$item$percent' : '正在发送$item$percent',
      'transferring' => '正在同步剪贴板',
      'synced' when file && incoming => '已接收剪贴板文件',
      'synced' when file => '${peerRole}已接收剪贴板文件',
      'synced' when incoming => '剪贴板已从${peerRole}同步',
      'synced' => '剪贴板已同步至$peerRole',
      'failed' => incoming ? '接收$item失败' : '发送$item失败',
      'expired' => '$item已过期',
      'paused' => '$item同步已暂停',
      'cancelled' => incoming ? '已取消接收$item' : '已取消发送$item',
      _ => '剪贴板未同步',
    };
  }
}
