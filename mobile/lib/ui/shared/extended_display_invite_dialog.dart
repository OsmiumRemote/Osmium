import 'dart:io' show Platform;

import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';

import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/models/remote_session_profile.dart';
import 'package:osmium_mobile/core/theme/osmium_theme.dart';
import 'package:osmium_mobile/services/engine/platform_bridge.dart';
import 'package:osmium_mobile/services/session/remote_session_controller.dart';
import 'package:osmium_mobile/services/signaling/signaling_client.dart';
import 'package:osmium_mobile/state/app_controller.dart';
import 'package:osmium_mobile/ui/shared/miuix_dialogs.dart';

Future<SessionConnectRequest?> chooseExtendedDisplaySession(
  BuildContext context, {
  required AppController app,
  required PlatformBridge platformBridge,
  required String deviceId,
  required String deviceName,
  ExtendedDisplayInviteEvent? invite,
  bool reconnect = false,
}) async {
  final metrics = await platformBridge.getDisplayMetrics();
  final native = await RemoteSessionController.resolveNativeExtendedDisplaySpec(
    platformBridge,
  );
  if (!context.mounted) return null;

  final nativeSize = (width: native.width, height: native.height);
  var selection = nativeSize;
  if (Platform.isAndroid) {
    final profile = app.sessionProfileFor(deviceId);
    final choice =
        await showMiuixModalDialog<({ExtendedDisplayResolution? custom})>(
          context: context,
          title: context.l10n.extendedDisplayResolution,
          summary: invite == null
              ? deviceName
              : context.l10n.extendedDisplayConfigureInvite(deviceName),
          barrierDismissible: invite == null,
          canPop: invite == null,
          contentBuilder: (_) => _ExtendedDisplayResolutionForm(
            native: nativeSize,
            custom: profile.extendedDisplaySize,
            confirmLabel: reconnect
                ? context.l10n.extendedDisplayApplyAndReconnect
                : context.l10n.useAsExtendedDisplay,
            cancelLabel: invite == null
                ? context.l10n.actionCancel
                : context.l10n.decline,
          ),
        );
    if (!context.mounted || choice == null) return null;
    if (profile.extendedDisplaySize != choice.custom) {
      profile.extendedDisplaySize = choice.custom;
      await app.saveSessionProfile(deviceId, profile);
    }
    selection = choice.custom ?? selection;
  } else if (invite != null &&
      !await _showExtendedDisplayInviteDialog(
        context,
        invite,
        width: native.width,
        height: native.height,
        refreshRate: native.refreshRate,
      )) {
    return null;
  }

  var physW = metrics?.physicalWidthMm.round() ?? 0;
  var physH = metrics?.physicalHeightMm.round() ?? 0;
  if (metrics != null &&
      metrics.isPortrait != (selection.height > selection.width) &&
      physW > 0 &&
      physH > 0) {
    final swap = physW;
    physW = physH;
    physH = swap;
  }

  return SessionConnectRequest(
    targetDeviceId: deviceId,
    targetDeviceName: deviceName,
    sameAccount: true,
    extendedDisplay: true,
    extendedDisplayWidth: selection.width,
    extendedDisplayHeight: selection.height,
    extendedDisplayRefreshRate: native.refreshRate,
    extendedDisplayPhysicalWidthMm: physW.clamp(0, 1500),
    extendedDisplayPhysicalHeightMm: physH.clamp(0, 1000),
    extendedDisplayInviteId: invite?.inviteId ?? '',
  );
}

class _ExtendedDisplayResolutionForm extends StatefulWidget {
  const _ExtendedDisplayResolutionForm({
    required this.native,
    required this.custom,
    required this.confirmLabel,
    required this.cancelLabel,
  });

  final ExtendedDisplayResolution native;
  final ExtendedDisplayResolution? custom;
  final String confirmLabel;
  final String cancelLabel;

  @override
  State<_ExtendedDisplayResolutionForm> createState() =>
      _ExtendedDisplayResolutionFormState();
}

class _ExtendedDisplayResolutionFormState
    extends State<_ExtendedDisplayResolutionForm> {
  late bool _custom = widget.custom != null;
  late final _width = TextEditingController(
    text: '${widget.custom?.width ?? widget.native.width}',
  );
  late final _height = TextEditingController(
    text: '${widget.custom?.height ?? widget.native.height}',
  );
  bool _invalid = false;

  @override
  void dispose() {
    _width.dispose();
    _height.dispose();
    super.dispose();
  }

  void _confirm() {
    final size = _custom
        ? extendedDisplayResolution(
            int.tryParse(_width.text.trim(), radix: 10),
            int.tryParse(_height.text.trim(), radix: 10),
          )
        : null;
    if (_custom && size == null) {
      setState(() => _invalid = true);
      return;
    }
    Navigator.of(context).pop((custom: size));
  }

  @override
  Widget build(BuildContext context) {
    final l10n = context.l10n;
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        Row(
          children: [
            Expanded(child: Text(l10n.extendedDisplayCustomResolution)),
            MiuixSwitch(
              value: _custom,
              onChanged: (value) {
                FocusScope.of(context).unfocus();
                setState(() {
                  _custom = value;
                  _invalid = false;
                });
              },
            ),
          ],
        ),
        const SizedBox(height: 12),
        if (_custom)
          Row(
            children: [
              Expanded(
                child: MiuixTextField(
                  controller: _width,
                  label: l10n.extendedDisplayWidth,
                  singleLine: true,
                  keyboardType: TextInputType.number,
                  textInputAction: TextInputAction.next,
                ),
              ),
              const SizedBox(width: 8),
              Expanded(
                child: MiuixTextField(
                  controller: _height,
                  label: l10n.extendedDisplayHeight,
                  singleLine: true,
                  keyboardType: TextInputType.number,
                  textInputAction: TextInputAction.done,
                ),
              ),
            ],
          )
        else
          Text(
            l10n.extendedDisplayNativeResolution(
              widget.native.width,
              widget.native.height,
            ),
          ),
        if (_invalid) ...[
          const SizedBox(height: 8),
          Text(
            l10n.extendedDisplayInvalidResolution,
            style: TextStyle(color: Theme.of(context).colorScheme.error),
          ),
        ],
        const SizedBox(height: 16),
        Row(
          children: [
            Expanded(
              child: MiuixTextButton(
                widget.cancelLabel,
                onPressed: () => Navigator.of(context).pop(),
              ),
            ),
            const SizedBox(width: 12),
            Expanded(
              child: MiuixTextButton(
                widget.confirmLabel,
                onPressed: _confirm,
                colors: MiuixButtonDefaults.buttonColorsPrimary(context),
              ),
            ),
          ],
        ),
      ],
    );
  }
}

Future<bool> _showExtendedDisplayInviteDialog(
  BuildContext context,
  ExtendedDisplayInviteEvent invite, {
  required int width,
  required int height,
  required int refreshRate,
}) async {
  final result = await showMiuixModalDialog<bool>(
    context: context,
    barrierDismissible: false,
    canPop: false,
    headerBadge: Builder(
      builder: (ctx) {
        final colors = MiuixTheme.of(ctx).colors;
        return Text(
          ctx.l10n.wirelessExtendedDisplay,
          style: TextStyle(
            fontFamily: OsmiumTheme.fontFamily,
            fontSize: 12.5,
            fontWeight: FontWeight.w600,
            color: colors.primary,
          ),
        );
      },
    ),
    title: invite.hostDeviceName,
    summary: context.l10n.extendedDisplayInviteBody(
      invite.hostDeviceName,
      width,
      height,
      refreshRate,
    ),
    contentBuilder: (dialogContext) => Row(
      children: [
        Expanded(
          child: MiuixTextButton(
            dialogContext.l10n.decline,
            onPressed: () => Navigator.of(dialogContext).pop(false),
          ),
        ),
        const SizedBox(width: 12),
        Expanded(
          child: MiuixTextButton(
            dialogContext.l10n.useAsExtendedDisplay,
            onPressed: () => Navigator.of(dialogContext).pop(true),
            colors: MiuixButtonDefaults.buttonColorsPrimary(dialogContext),
          ),
        ),
      ],
    ),
  );
  return result == true;
}
