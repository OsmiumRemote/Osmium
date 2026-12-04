import 'package:flutter/material.dart';

import '../theme/osmium_linux_theme.dart';

/// Surface container shared by every page — the Material twin of the mac
/// `OsmiumCard`: translucent fill, hairline stroke, 10px radius.
class OsmiumCard extends StatelessWidget {
  const OsmiumCard({super.key, required this.child, this.padding});

  final Widget child;
  final EdgeInsetsGeometry? padding;

  @override
  Widget build(BuildContext context) {
    return Container(
      width: double.infinity,
      padding:
          padding ?? const EdgeInsets.symmetric(horizontal: 22, vertical: 18),
      decoration: BoxDecoration(
        color: OsmiumLinuxTheme.cardFill(context),
        borderRadius: BorderRadius.circular(OsmiumLinuxTheme.cardRadius),
        border: Border.all(color: OsmiumLinuxTheme.cardStroke(context)),
      ),
      child: child,
    );
  }
}

/// Section heading above a group of setting rows, matching the mac settings
/// typography (12px secondary caption + bold title).
class OsmiumSectionHeader extends StatelessWidget {
  const OsmiumSectionHeader({super.key, required this.title, this.caption});

  final String title;
  final String? caption;

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return Padding(
      padding: const EdgeInsets.fromLTRB(4, 18, 4, 8),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(
            title,
            style: const TextStyle(fontSize: 13, fontWeight: FontWeight.w600),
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

/// Settings row: label on the left, control on the right, 52px tall — the
/// same row rhythm as the mac settings page.
class OsmiumSettingsRow extends StatelessWidget {
  const OsmiumSettingsRow({
    super.key,
    required this.title,
    this.subtitle,
    required this.control,
  });

  final String title;
  final String? subtitle;
  final Widget control;

  @override
  Widget build(BuildContext context) {
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return Container(
      constraints: const BoxConstraints(
        minHeight: OsmiumLinuxTheme.rowMinHeight,
      ),
      padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 8),
      child: Row(
        children: [
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(title, style: const TextStyle(fontSize: 13)),
                if (subtitle != null)
                  Text(
                    subtitle!,
                    style: TextStyle(fontSize: 11, color: secondary),
                  ),
              ],
            ),
          ),
          const SizedBox(width: 16),
          control,
        ],
      ),
    );
  }
}
