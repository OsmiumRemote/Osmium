import 'package:flutter/material.dart';

import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';
import 'package:osmium_mobile/services/engine/platform_bridge.dart';
import 'package:osmium_mobile/services/storage/session_debug_log.dart';
import 'package:osmium_mobile/ui/shared/osmium_ui_kit.dart';

class SessionDebugLogsPage extends StatefulWidget {
  const SessionDebugLogsPage({super.key, required this.platformBridge});

  final PlatformBridge platformBridge;

  @override
  State<SessionDebugLogsPage> createState() => _SessionDebugLogsPageState();
}

class _SessionDebugLogsPageState extends State<SessionDebugLogsPage> {
  final _logs = SessionDebugLog.listSaved();
  bool _sharing = false;

  Future<void> _share(String name) async {
    if (_sharing) return;
    setState(() => _sharing = true);
    final shared = await widget.platformBridge.shareSessionDebugLog(name);
    if (!mounted) return;
    setState(() => _sharing = false);
    if (!shared) {
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text(context.l10n.sessionDebugLogShareFailed)),
      );
    }
  }

  @override
  Widget build(BuildContext context) {
    final localizations = MaterialLocalizations.of(context);
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return Scaffold(
      backgroundColor: OsmiumColors.pageBg(isDark),
      body: Column(
        children: [
          MobileTopBar(title: context.l10n.sessionDebugLogs),
          Expanded(
            child: FutureBuilder<List<SavedSessionDebugLog>>(
              future: _logs,
              builder: (context, snapshot) {
                if (snapshot.connectionState != ConnectionState.done) {
                  return const Center(child: CircularProgressIndicator());
                }
                if (snapshot.hasError) {
                  return Center(
                    child: Text(context.l10n.sessionDebugLogsLoadFailed),
                  );
                }
                final logs = snapshot.data ?? [];
                if (logs.isEmpty) {
                  return Center(
                    child: Text(context.l10n.sessionDebugLogsEmpty),
                  );
                }
                return ListView.separated(
                  padding: const EdgeInsets.all(16),
                  itemCount: logs.length,
                  separatorBuilder: (_, _) => const SizedBox(height: 8),
                  itemBuilder: (context, index) {
                    final log = logs[index];
                    final date = localizations.formatShortDate(log.startedAt);
                    final time = localizations.formatTimeOfDay(
                      TimeOfDay.fromDateTime(log.startedAt),
                    );
                    return MobileCard(
                      child: MobileListTile(
                        title: log.name,
                        subtitle: '$date $time',
                        icon: Icons.description_outlined,
                        trailing: Tooltip(
                          message: context.l10n.sessionDebugLogShare,
                          child: const Icon(Icons.share_outlined),
                        ),
                        showChevron: false,
                        enabled: !_sharing,
                        onTap: () => _share(log.name),
                      ),
                    );
                  },
                );
              },
            ),
          ),
        ],
      ),
    );
  }
}
