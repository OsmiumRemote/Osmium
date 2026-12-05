import 'package:flutter/material.dart';

import '../../core/i18n/osmium_strings.dart';
import '../../state/host_controller.dart';
import '../theme/osmium_linux_theme.dart';
import '../widgets/osmium_card.dart';

/// "我的设备" — Windows `Nav_SectionMyDevices` parity.
///
/// Lists the peers this account has seen. The Linux client keeps the same list
/// shape as the Windows app; entries arrive from the signaling account or from
/// a direct device-ID connect and are stored in the host store later.
class MyDevicesPage extends StatelessWidget {
  const MyDevicesPage({super.key, required this.controller});

  final HostController controller;

  @override
  Widget build(BuildContext context) {
    final strings = OsmiumStrings.of(context);
    final secondary = OsmiumLinuxTheme.secondaryText(context);
    return ListenableBuilder(
      listenable: controller,
      builder: (context, _) {
        return SingleChildScrollView(
          padding: OsmiumLinuxTheme.pagePadding,
          child: Align(
            alignment: Alignment.topCenter,
            child: ConstrainedBox(
              constraints: const BoxConstraints(maxWidth: OsmiumLinuxTheme.pageMaxWidth),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  Text(
                    strings.myDevicesTitle,
                    style: const TextStyle(fontSize: 20, fontWeight: FontWeight.w700),
                  ),
                  const SizedBox(height: 4),
                  Text(
                    strings.myDevicesEmptyDesc,
                    style: TextStyle(fontSize: 12, color: secondary, height: 1.45),
                  ),
                  const SizedBox(height: 16),
                  OsmiumCard(
                    padding: const EdgeInsets.symmetric(horizontal: 18, vertical: 22),
                    child: Column(
                      children: [
                        Icon(
                          Icons.devices_other_rounded,
                          size: 34,
                          color: OsmiumLinuxTheme.brand(context),
                        ),
                        const SizedBox(height: 10),
                        Text(
                          strings.myDevicesEmpty,
                          style: const TextStyle(fontSize: 14, fontWeight: FontWeight.w600),
                        ),
                        const SizedBox(height: 6),
                        Text(
                          strings.myDevicesEmptyDesc,
                          textAlign: TextAlign.center,
                          style: TextStyle(fontSize: 12, color: secondary, height: 1.5),
                        ),
                      ],
                    ),
                  ),
                ],
              ),
            ),
          ),
        );
      },
    );
  }
}