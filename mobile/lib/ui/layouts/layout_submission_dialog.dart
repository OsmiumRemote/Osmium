import 'dart:convert';
import 'dart:math' as math;
import 'dart:typed_data';
import 'dart:ui' as ui;

import 'package:file_picker/file_picker.dart';
import 'package:flutter/material.dart';
import 'package:flutter_miuix/miuix.dart';

import 'package:osmium_mobile/core/constants/osmium_constants.dart';
import 'package:osmium_mobile/core/i18n/osmium_l10n.dart';
import 'package:osmium_mobile/core/models/account_models.dart';
import 'package:osmium_mobile/core/models/touch_key_layout.dart';
import 'package:osmium_mobile/services/account/account_service.dart';

class LayoutSubmissionDialog extends StatefulWidget {
  const LayoutSubmissionDialog({
    super.key,
    required this.account,
    required this.scope,
    required this.preset,
    required this.market,
    this.source,
  });

  final AccountService account;
  final AccountRequestScope scope;
  final TouchLayoutPreset preset;
  final bool market;
  final String? source;

  @override
  State<LayoutSubmissionDialog> createState() => _LayoutSubmissionDialogState();
}

class _LayoutSubmissionDialogState extends State<LayoutSubmissionDialog> {
  static const _sourceLimit = 8 * 1024 * 1024;
  static const _iconLimit = 96 * 1024;
  static const _iconSide = 128;
  final _text = TextEditingController();
  final _game = TextEditingController();
  final _requestId = TouchLayoutPreset.newId();
  Uint8List? _icon;
  String? _error;
  bool _busy = false;

  @override
  void dispose() {
    _text.dispose();
    _game.dispose();
    super.dispose();
  }

  Future<Uint8List> _loadIcon(PlatformFile file) async {
    if (file.size <= 0 || file.size > _sourceLimit) {
      throw const FormatException();
    }
    final bytes = BytesBuilder(copy: false);
    await for (final part in file.xFile.openRead(0, file.size)) {
      if (bytes.length + part.length > _sourceLimit) {
        throw const FormatException();
      }
      bytes.add(part);
    }
    final buffer = await ui.ImmutableBuffer.fromUint8List(bytes.takeBytes());
    ui.ImageDescriptor? descriptor;
    ui.Codec? codec;
    ui.Image? image;
    try {
      descriptor = await ui.ImageDescriptor.encoded(buffer);
      if (descriptor.width <= 0 ||
          descriptor.height <= 0 ||
          descriptor.width * descriptor.height > 16000000) {
        throw const FormatException();
      }
      final scale = math.min(
        1.0,
        _iconSide / math.max(descriptor.width, descriptor.height),
      );
      codec = await descriptor.instantiateCodec(
        targetWidth: math.max(1, (descriptor.width * scale).round()),
        targetHeight: math.max(1, (descriptor.height * scale).round()),
      );
      image = (await codec.getNextFrame()).image;
      final png = await image.toByteData(format: ui.ImageByteFormat.png);
      if (png == null || png.lengthInBytes > _iconLimit) {
        throw const FormatException();
      }
      return png.buffer.asUint8List(png.offsetInBytes, png.lengthInBytes);
    } finally {
      image?.dispose();
      codec?.dispose();
      descriptor?.dispose();
      buffer.dispose();
    }
  }

  Future<void> _pickIcon() async {
    setState(() {
      _busy = true;
      _error = null;
    });
    try {
      final files = await FilePicker.platform.pickFiles(
        type: FileType.custom,
        allowedExtensions: const ['png', 'jpg', 'jpeg'],
        withData: false,
      );
      if (files == null) return;
      final icon = await _loadIcon(files.files.single);
      if (mounted) setState(() => _icon = icon);
    } catch (_) {
      if (mounted) {
        setState(() => _error = context.l10n.layoutExchangeIconInvalid);
      }
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  Future<void> _submit() async {
    final l10n = context.l10n;
    final layout = widget.preset.copyWith(
      id: 'market-00000000-0000-0000-0000-000000000000',
      builtIn: false,
    );
    final value = _text.text.trim();
    final game = _game.text.trim();
    final json = layout.toJson();
    if (utf8.encode(jsonEncode(json)).length > TouchLayoutPreset.maxBytes ||
        layout.buttons.length > TouchLayoutPreset.maxButtons) {
      setState(() => _error = l10n.touchLayoutTooLarge);
      return;
    }
    if (widget.market
        ? value.runes.length > 300
        : value.isEmpty || !value.contains('@')) {
      setState(
        () => _error = widget.market
            ? l10n.layoutExchangeDescriptionLimit
            : l10n.layoutExchangeEmailInvalid,
      );
      return;
    }
    if (widget.market && (game.isEmpty || game.runes.length > 80)) {
      setState(() => _error = l10n.layoutExchangeGameRequired);
      return;
    }
    setState(() {
      _busy = true;
      _error = null;
    });
    try {
      final response = await widget.account.submitExchangedLayout(
        widget.scope,
        {
          'kind': widget.market ? 'market' : 'share',
          'requestId': _requestId,
          'layout': json,
          if (widget.market) ...{
            'game': game,
            'description': value,
            'icon': _icon == null ? null : base64Encode(_icon!),
          } else ...{
            'email': value,
            'source': widget.source,
          },
        },
      );
      if (!mounted) return;
      final result = response.data;
      if (result != null) {
        Navigator.pop(
          context,
          widget.market
              ? result['status'] == 'published'
                    ? l10n.layoutExchangePublished
                    : l10n.layoutExchangeRejected
              : l10n.layoutExchangeShareSubmitted,
        );
      } else {
        setState(() => _error = layoutExchangeError(context, response));
      }
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final l10n = context.l10n;
    final label = widget.market
        ? l10n.layoutExchangePublish
        : l10n.layoutExchangeShare;
    final icon = _icon;
    return PopScope(
      canPop: !_busy,
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        spacing: 10,
        children: [
          Text(
            widget.preset.name,
            style: MiuixTheme.of(context).textStyles.body1.copyWith(
              fontWeight: FontWeight.w600,
            ),
          ),
          if (widget.market)
            MiuixTextField(
              controller: _game,
              enabled: !_busy,
              singleLine: true,
              label: l10n.layoutExchangeGame,
              useLabelAsPlaceholder: true,
            ),
          MiuixTextField(
            controller: _text,
            enabled: !_busy,
            keyboardType: widget.market
                ? TextInputType.multiline
                : TextInputType.emailAddress,
            singleLine: !widget.market,
            maxLines: widget.market ? 3 : 1,
            label: widget.market
                ? l10n.layoutExchangeDescription
                : l10n.layoutExchangeRecipient,
            useLabelAsPlaceholder: true,
          ),
          if (widget.market)
            Wrap(
              crossAxisAlignment: WrapCrossAlignment.center,
              spacing: 8,
              children: [
                if (icon != null) Image.memory(icon, width: 42, height: 42),
                MiuixButton(
                  enabled: !_busy,
                  onPressed: _busy ? null : _pickIcon,
                  minHeight: 38,
                  cornerRadius: 12,
                  insideMargin: const EdgeInsets.symmetric(
                    horizontal: 12,
                    vertical: 8,
                  ),
                  child: Row(
                    mainAxisSize: MainAxisSize.min,
                    children: [
                      const Icon(Icons.image_outlined, size: 17),
                      const SizedBox(width: 6),
                      Text(l10n.layoutExchangeIcon),
                    ],
                  ),
                ),
                if (icon != null)
                  MiuixIconButton(
                    onPressed: _busy ? null : () => setState(() => _icon = null),
                    minWidth: 34,
                    minHeight: 34,
                    child: const Icon(Icons.close_rounded, size: 18),
                  ),
              ],
            ),
          if (_error case final error?)
            Text(
              error,
              style: TextStyle(color: Theme.of(context).colorScheme.error),
            ),
          if (_busy) const MiuixLinearProgressIndicator(height: 3),
          const SizedBox(height: 8),
          Row(
            children: [
              Expanded(
                child: MiuixTextButton(
                  l10n.actionCancel,
                  enabled: !_busy,
                  onPressed: _busy ? null : () => Navigator.pop(context),
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: MiuixTextButton(
                  label,
                  enabled: !_busy,
                  onPressed: _busy ? null : _submit,
                  colors: MiuixButtonDefaults.buttonColorsPrimary(context),
                ),
              ),
            ],
          ),
        ],
      ),
    );
  }
}

String layoutExchangeError(
  BuildContext context,
  AccountApiResult<Object?> result,
) {
  final l10n = context.l10n;
  if (result.needsCaptcha) return l10n.securityCheckCancelled;
  return switch (result.code) {
    OsmiumErrorCode.layoutShareDailyLimit => l10n.layoutExchangeShareLimit,
    OsmiumErrorCode.layoutMarketDailyLimit => l10n.layoutExchangeMarketLimit,
    OsmiumErrorCode.invalidEmail => l10n.layoutExchangeEmailInvalid,
    OsmiumErrorCode.payloadTooLarge => l10n.touchLayoutTooLarge,
    OsmiumErrorCode.touchLayoutLimitExceeded => l10n.touchLayoutLimit(
      TouchLayoutPreset.maxAccountSaved,
    ),
    _ => l10n.requestFailedWithStatus(
      result.code > 0 ? result.code : result.httpStatusCode,
    ),
  };
}
