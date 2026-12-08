import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';

import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';
import 'package:osmium_mobile/services/signaling/signaling_client.dart';
import 'package:osmium_mobile/ui/shared/miuix_dialogs.dart';

Future<bool> showServerAnnouncementDialog(
  BuildContext context,
  ServerAnnouncement announcement,
) async {
  final isImportant = announcement.important && announcement.closeDelaySec > 0;
  final result = await showMiuixModalDialog<bool>(
    context: context,
    barrierDismissible: !isImportant,
    canPop: !isImportant,
    contentBuilder: (ctx) => _ServerAnnouncementBody(announcement: announcement),
  );
  return result == true;
}

class _ServerAnnouncementBody extends StatefulWidget {
  const _ServerAnnouncementBody({required this.announcement});

  final ServerAnnouncement announcement;

  @override
  State<_ServerAnnouncementBody> createState() =>
      _ServerAnnouncementBodyState();
}

class _ServerAnnouncementBodyState extends State<_ServerAnnouncementBody> {
  Timer? _timer;
  late int _remaining;

  bool get _isImportant =>
      widget.announcement.important && widget.announcement.closeDelaySec > 0;

  @override
  void initState() {
    super.initState();
    _remaining = _isImportant
        ? widget.announcement.closeDelaySec.clamp(1, 60)
        : 0;
    if (_remaining > 0) {
      _timer = Timer.periodic(const Duration(seconds: 1), (timer) {
        if (!mounted) {
          timer.cancel();
          return;
        }
        setState(() {
          _remaining = (_remaining - 1).clamp(0, 60);
          if (_remaining == 0) timer.cancel();
        });
      });
    }
  }

  @override
  void dispose() {
    _timer?.cancel();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final theme = MiuixTheme.of(context);
    final colors = theme.colors;
    final isDark = theme.brightness == Brightness.dark;
    final locked = _remaining > 0;

    return PopScope(
      canPop: !locked,
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Center(
            child: Text(
              _isImportant
                  ? context.l10n.importantNotice
                  : context.l10n.announcement,
              style: TextStyle(
                fontFamily: OsmiumTheme.fontFamily,
                fontSize: 12.5,
                fontWeight: FontWeight.w600,
                color: _isImportant
                    ? OsmiumColors.dangerFg(isDark)
                    : colors.primary,
              ),
            ),
          ),
          const SizedBox(height: 10),
          Text(
            widget.announcement.title,
            textAlign: TextAlign.center,
            style: theme.textStyles.title4.copyWith(
              fontWeight: FontWeight.w600,
              color: colors.onBackground,
            ),
          ),
          const SizedBox(height: 12),
          ConstrainedBox(
            constraints: const BoxConstraints(maxHeight: 300),
            child: SingleChildScrollView(
              child: SelectableText(
                widget.announcement.content,
                style: theme.textStyles.body1.copyWith(
                  height: 1.5,
                  color: colors.onSurfaceSecondary,
                ),
              ),
            ),
          ),
          if (_isImportant && locked) ...[
            const SizedBox(height: 10),
            Text(
              context.l10n.pleaseReadThisAnnouncement,
              textAlign: TextAlign.center,
              style: theme.textStyles.footnote1.copyWith(
                color: colors.onSurfaceVariantSummary,
              ),
            ),
          ],
          const SizedBox(height: 18),
          MiuixTextButton(
            locked
                ? context.l10n.closeCountdown(_remaining)
                : context.l10n.gotIt2,
            enabled: !locked,
            onPressed: locked ? null : () => Navigator.of(context).pop(true),
            colors: MiuixButtonDefaults.buttonColorsPrimary(context),
          ),
        ],
      ),
    );
  }
}
