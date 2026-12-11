import 'package:flutter/widgets.dart';
import 'package:macos_ui/macos_ui.dart';

import '../../core/models/account_models.dart';
import '../../state/app_controller.dart';
import '../theme/osmium_mac_theme.dart';
import '../theme/osmium_typography.dart';
import '../widgets/osmium_dialogs.dart';

const _noteLimit = 160;
const _colors = <String?, (String, int, int)>{
  null: ('默认颜色', 0, 0),
  'blue': ('蓝色', 0xFF0059A8, 0xFF82BFFF),
  'green': ('绿色', 0xFF17663C, 0xFF7CDAA0),
  'orange': ('橙色', 0xFF974509, 0xFFFFC183),
  'red': ('红色', 0xFFA92932, 0xFFFF9DA4),
  'purple': ('紫色', 0xFF6943A5, 0xFFC6ADFF),
};

Color? deviceAnnotationTint(String? key, bool dark) {
  final color = _colors[key];
  return key == null || color == null
      ? null
      : Color(dark ? color.$3 : color.$2);
}

Future<void> editDeviceAnnotations(
  BuildContext context,
  AppController app,
  AccountDeviceDto device,
) async {
  final userId = app.account?.userId;
  await showMacosSheet<void>(
    context: context,
    barrierDismissible: false,
    builder: (_) => _AnnotationSheet(
      device: device,
      save: (note, tag) async =>
          app.account?.userId == userId &&
          await app.updateDeviceAnnotations(device.deviceId, note, tag),
    ),
  );
}

class _AnnotationSheet extends StatefulWidget {
  const _AnnotationSheet({required this.device, required this.save});

  final AccountDeviceDto device;
  final Future<bool> Function(String, String?) save;

  @override
  State<_AnnotationSheet> createState() => _AnnotationSheetState();
}

class _AnnotationSheetState extends State<_AnnotationSheet> {
  late final _note = TextEditingController(text: widget.device.note ?? '');
  late String? _tag = _colors.containsKey(widget.device.tagColor)
      ? widget.device.tagColor
      : null;
  bool _saving = false;
  String? _error;

  @override
  void dispose() {
    _note.dispose();
    super.dispose();
  }

  Future<void> _submit() async {
    final text = _note.text.trim();
    if (text.runes.length > _noteLimit) {
      setState(() => _error = '备注最多$_noteLimit个字符');
      return;
    }
    setState(() {
      _saving = true;
      _error = null;
    });
    bool saved = false;
    try {
      saved = await widget.save(text, _tag);
    } catch (_) {}
    if (!mounted) return;
    if (saved) {
      Navigator.of(context).pop();
    } else {
      setState(() {
        _saving = false;
        _error = '保存失败，请稍后重试';
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    final dark = OsmiumMacTheme.isDark(context);
    return OsmiumSheet(
      title: '备注和颜色标签',
      width: 420,
      actions: [
        PushButton(
          controlSize: ControlSize.large,
          secondary: true,
          onPressed: _saving ? null : () => Navigator.of(context).pop(),
          child: const OsmiumText('取消'),
        ),
        PushButton(
          controlSize: ControlSize.large,
          onPressed: _saving ? null : _submit,
          child: const OsmiumText('保存'),
        ),
      ],
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        spacing: 8,
        children: [
          const OsmiumText('设备备注'),
          MacosTextField(
            controller: _note,
            placeholder: '最多$_noteLimit个字符',
            maxLength: _noteLimit,
            minLines: 2,
            maxLines: 4,
          ),
          const OsmiumText('标签颜色'),
          Wrap(
            spacing: 8,
            children: [
              for (final entry in _colors.entries)
                Semantics(
                  button: true,
                  label: entry.value.$1,
                  selected: _tag == entry.key,
                  child: GestureDetector(
                    onTap: _saving
                        ? null
                        : () => setState(() => _tag = entry.key),
                    child: Container(
                      width: 29,
                      height: 29,
                      padding: const EdgeInsets.all(4),
                      decoration: BoxDecoration(
                        shape: BoxShape.circle,
                        border: Border.all(
                          color: OsmiumMacTheme.secondaryText(context),
                          width: _tag == entry.key ? 2 : 1,
                        ),
                      ),
                      child: DecoratedBox(
                        decoration: BoxDecoration(
                          shape: BoxShape.circle,
                          color: deviceAnnotationTint(entry.key, dark),
                        ),
                      ),
                    ),
                  ),
                ),
            ],
          ),
          if (_error != null)
            OsmiumText(
              _error!,
              style: const TextStyle(color: OsmiumMacTheme.danger),
            ),
        ],
      ),
    );
  }
}
