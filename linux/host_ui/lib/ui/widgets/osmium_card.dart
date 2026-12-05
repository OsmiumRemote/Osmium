import 'package:flutter/material.dart';

import '../theme/osmium_linux_theme.dart';

/// Surface container shared by every page — the Windows `SettingsCard` twin:
/// solid WinUI layer fill, 1px stroke, 8px corner radius, no shadow.
class OsmiumCard extends StatelessWidget {
  const OsmiumCard({super.key, required this.child, this.padding});

  final Widget child;
  final EdgeInsetsGeometry? padding;

  @override
  Widget build(BuildContext context) {
    return Container(
      width: double.infinity,
      padding: padding ?? EdgeInsets.zero,
      decoration: BoxDecoration(
        color: OsmiumLinuxTheme.cardFill(context),
        borderRadius: BorderRadius.circular(OsmiumLinuxTheme.cardRadius),
        border: Border.all(color: OsmiumLinuxTheme.cardStroke(context)),
      ),
      child: child,
    );
  }
}

/// Section heading above a group of setting rows. Mirrors the Windows settings
/// group header: 14px semibold title with 20/8 padding rhythm.
class OsmiumSectionHeader extends StatelessWidget {
  const OsmiumSectionHeader({super.key, required this.title, this.caption});

  final String title;
  final String? caption;

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return Padding(
      padding: const EdgeInsets.fromLTRB(2, 20, 2, 8),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(
            title,
            style: TextStyle(
              fontSize: 14,
              fontWeight: FontWeight.w600,
              color: OsmiumLinuxTheme.primaryText(context),
            ),
          ),
          if (caption != null)
            Text(
              caption!,
              style: TextStyle(fontSize: 11, color: secondary, height: 1.4),
            ),
        ],
      ),
    );
  }
}

/// Settings row: label + description on the left, control on the right.
///
/// Windows `SettingsCard` row rhythm — 48px minimum, 14/12 typography and a
/// hairline separator between adjacent rows (suppressed on the group's first
/// row so the card's own border is the only top edge).
class OsmiumSettingsRow extends StatelessWidget {
  const OsmiumSettingsRow({
    super.key,
    required this.title,
    this.subtitle,
    required this.control,
    this.first = false,
  });

  final String title;
  final String? subtitle;
  final Widget control;
  final bool first;

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    final row = Container(
      constraints: const BoxConstraints(minHeight: OsmiumLinuxTheme.rowMinHeight),
      padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 10),
      child: Row(
        children: [
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              mainAxisSize: MainAxisSize.min,
              children: [
                Text(
                  title,
                  style: TextStyle(
                    fontSize: 14,
                    color: OsmiumLinuxTheme.primaryText(context),
                  ),
                ),
                if (subtitle != null && subtitle!.isNotEmpty)
                  Padding(
                    padding: const EdgeInsets.only(top: 2),
                    child: Text(
                      subtitle!,
                      style: TextStyle(fontSize: 12, color: secondary, height: 1.35),
                    ),
                  ),
              ],
            ),
          ),
          const SizedBox(width: 16),
          control,
        ],
      ),
    );
    if (first) return row;
    return Column(
      children: [
        Divider(height: 1, thickness: 1, color: OsmiumLinuxTheme.divider(context)),
        row,
      ],
    );
  }
}