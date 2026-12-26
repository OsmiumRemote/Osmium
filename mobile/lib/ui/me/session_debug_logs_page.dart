import 'package:flutter/material.dart';

import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';
import 'package:osmium_mobile/ui/shared/app_background.dart';
import 'package:osmium_mobile/services/engine/platform_bridge.dart';
import 'package:osmium_mobile/services/storage/session_debug_log.dart';
import 'package:osmium_mobile/ui/shared/miuix_dialogs.dart';
import 'package:osmium_mobile/ui/shared/osmium_ui_kit.dart';

class SessionDebugLogsPage extends StatefulWidget {
  const SessionDebugLogsPage({super.key, required this.platformBridge});

  final PlatformBridge platformBridge;

  @override
  State<SessionDebugLogsPage> createState() => _SessionDebugLogsPageState();
}

class _SessionDebugLogsPageState extends State<SessionDebugLogsPage> {
  var _logs = SessionDebugLog.listSaved();
  final _selected = <String>{};
  bool _selecting = false;
  bool _busy = false;

  Future<void> _refresh() async {
    if (_busy || _selecting) return;
    final next = SessionDebugLog.listSaved();
    setState(() {
      _logs = next;
    });
    try {
      await next;
    } catch (_) {
      // FutureBuilder displays the retry action.
    }
  }

  void _toggleSelection() {
    if (_busy) return;
    setState(() {
      _selecting = !_selecting;
      _selected.clear();
    });
  }

  void _toggle(SavedSessionDebugLog log) {
    if (_busy || log.isActive) return;
    setState(() {
      _selecting = true;
      if (!_selected.add(log.name)) _selected.remove(log.name);
    });
  }

  Future<void> _share(Iterable<String> names) async {
    if (_busy || names.isEmpty) return;
    setState(() => _busy = true);
    var shared = false;
    try {
      final name = await SessionDebugLog.prepareShare(names.toList());
      if (mounted && name != null) {
        shared = await widget.platformBridge.shareSessionDebugLog(name);
      }
    } catch (_) {
      shared = false;
    } finally {
      if (mounted) {
        setState(() => _busy = false);
        if (!shared) {
          showMiuixToast(context, context.l10n.sessionDebugLogShareFailed);
        }
      }
    }
  }

  Future<void> _delete(Iterable<String> names) async {
    if (_busy || names.isEmpty) return;
    final targets = names.toSet();
    setState(() => _busy = true);
    final l10n = context.l10n;
    try {
      final confirmed = await showMiuixConfirmDialog(
        context: context,
        title: l10n.sessionDebugLogDelete,
        message: l10n.sessionDebugLogDeleteConfirm(targets.length),
        confirmLabel: l10n.actionDelete,
        destructive: true,
      );
      if (!mounted || !confirmed) return;
      final failures = await SessionDebugLog.deleteMany(targets);
      if (!mounted) return;
      setState(() {
        _selected.clear();
        _selecting = false;
        _logs = SessionDebugLog.listSaved();
      });
      if (failures.isNotEmpty) {
        showMiuixToast(
          context,
          l10n.sessionDebugLogDeleteFailures(failures.length),
        );
      }
    } catch (_) {
      if (mounted) {
        showMiuixToast(
          context,
          l10n.sessionDebugLogDeleteFailures(targets.length),
        );
      }
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final l10n = context.l10n;
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return PopScope<void>(
      canPop: !_selecting,
      onPopInvokedWithResult: (didPop, _) {
        if (!didPop && _selecting) _toggleSelection();
      },
      child: AppBackgroundScaffold(
        backgroundColor: OsmiumColors.pageBg(isDark),
        body: FutureBuilder<List<SavedSessionDebugLog>>(
          future: _logs,
          builder: (context, snapshot) {
            final selectable = [
              for (final log in snapshot.data ?? const <SavedSessionDebugLog>[])
                if (!log.isActive) log.name,
            ];
            final loading = snapshot.connectionState != ConnectionState.done;
            return Column(
              children: [
                MobileTopBar(
                  title: _selecting
                      ? l10n.sessionDebugLogSelected(_selected.length)
                      : l10n.sessionDebugLogs,
                  centerTitle: false,
                  onBack: _selecting ? _toggleSelection : null,
                  trailing: !loading && selectable.isNotEmpty
                      ? TextButton(
                          onPressed: _busy ? null : _toggleSelection,
                          child: Text(
                            _selecting
                                ? l10n.actionCancel
                                : l10n.sessionDebugLogSelect,
                          ),
                        )
                      : null,
                ),
                Expanded(
                  child: SafeArea(
                    top: false,
                    bottom: !_selecting,
                    child: loading
                        ? const Center(child: CircularProgressIndicator())
                        : _logList(snapshot.data),
                  ),
                ),
                if (_selecting) _selectionBar(selectable, isDark),
              ],
            );
          },
        ),
      ),
    );
  }

  Widget _logList(List<SavedSessionDebugLog>? logs) {
    final l10n = context.l10n;
    if (logs == null) {
      return Center(
        child: TextButton(
          onPressed: _refresh,
          child: Text(
            '${l10n.sessionDebugLogsLoadFailed} · ${l10n.actionRetry}',
          ),
        ),
      );
    }
    return RefreshIndicator(
      onRefresh: _refresh,
      notificationPredicate: (notification) =>
          !_selecting && !_busy && notification.depth == 0,
      child: logs.isEmpty
          ? CustomScrollView(
              physics: const AlwaysScrollableScrollPhysics(),
              slivers: [
                SliverFillRemaining(
                  hasScrollBody: false,
                  child: Center(child: Text(l10n.sessionDebugLogsEmpty)),
                ),
              ],
            )
          : ListView.separated(
              physics: const AlwaysScrollableScrollPhysics(),
              padding: const EdgeInsets.all(16),
              itemCount: logs.length,
              separatorBuilder: (_, _) => const SizedBox(height: 8),
              itemBuilder: (context, index) => _logCard(logs[index]),
            ),
    );
  }

  Widget _selectionBar(List<String> selectable, bool isDark) {
    final l10n = context.l10n;
    final all = _selected.length == selectable.length;
    final enabled = !_busy && _selected.isNotEmpty;
    return SafeArea(
      top: false,
      minimum: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
      child: Wrap(
        alignment: WrapAlignment.spaceEvenly,
        crossAxisAlignment: WrapCrossAlignment.center,
        children: [
          TextButton(
            onPressed: _busy
                ? null
                : () => setState(() {
                    _selected.clear();
                    if (!all) _selected.addAll(selectable);
                  }),
            child: Text(
              all
                  ? l10n.sessionDebugLogDeselectAll
                  : l10n.sessionDebugLogSelectAll,
            ),
          ),
          TextButton(
            onPressed: enabled ? () => _share(_selected) : null,
            child: Text(
              _selected.length > 1
                  ? l10n.sessionDebugLogShareMerged
                  : l10n.sessionDebugLogShare,
            ),
          ),
          TextButton(
            style: TextButton.styleFrom(
              foregroundColor: OsmiumColors.dangerFg(isDark),
            ),
            onPressed: enabled ? () => _delete(_selected) : null,
            child: Text(l10n.actionDelete),
          ),
        ],
      ),
    );
  }

  Widget _logCard(SavedSessionDebugLog log) {
    final l10n = context.l10n;
    final date = MaterialLocalizations.of(context)
        .formatShortDate(log.startedAt);
    final start = _time(log.startedAt);
    final end = _time(log.updatedAt);
    final time = start == end ? start : '$start – $end';
    final attempts = l10n.sessionDebugLogAttempts(log.attemptCount);
    final enabled = !_busy && (!_selecting || !log.isActive);
    return MobileCard(
      key: ValueKey(log.name),
      onLongPress: _busy || log.isActive || _selecting
          ? null
          : () => _toggle(log),
      child: MobileListTile(
        title: log.isActive ? '${l10n.sessionDebugLogActive} · $date' : date,
        subtitle: '$time\n$attempts · ${_fileSize(log.sizeBytes)}',
        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 14),
        trailing: _selecting
            ? Checkbox(
                value: _selected.contains(log.name),
                onChanged: enabled ? (_) => _toggle(log) : null,
              )
            : Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  IconButton(
                    tooltip: l10n.sessionDebugLogShare,
                    icon: const Icon(Icons.share_outlined),
                    onPressed: _busy ? null : () => _share([log.name]),
                  ),
                  if (!log.isActive)
                    IconButton(
                      tooltip: l10n.sessionDebugLogDelete,
                      icon: const Icon(Icons.delete_outline_rounded),
                      onPressed: _busy ? null : () => _delete([log.name]),
                    ),
                ],
              ),
        showChevron: false,
        enabled: enabled,
        onTap: _selecting ? () => _toggle(log) : () => _share([log.name]),
      ),
    );
  }

  String _time(DateTime value) {
    String two(int part) => part.toString().padLeft(2, '0');
    return '${two(value.hour)}:${two(value.minute)}:${two(value.second)}';
  }

  String _fileSize(int bytes) {
    if (bytes < 1024) return '$bytes B';
    if (bytes < 1024 * 1024) return '${(bytes / 1024).toStringAsFixed(1)} KB';
    return '${(bytes / (1024 * 1024)).toStringAsFixed(1)} MB';
  }
}
