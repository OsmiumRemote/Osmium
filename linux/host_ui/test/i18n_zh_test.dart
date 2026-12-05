import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_linux_host/app.dart';
import 'package:osmium_linux_host/state/host_controller.dart';

void main() {
  testWidgets('shell and settings render Chinese', (tester) async {
    final controller = HostController();
    await tester.pumpWidget(OsmiumLinuxApp(controller: controller));
    await tester.pumpAndSettle(const Duration(milliseconds: 800));
    expect(find.text('本机设备'), findsWidgets);
    expect(find.text('我的设备'), findsWidgets);
    expect(find.text('远程协助'), findsWidgets);
    expect(find.text('设置'), findsWidgets);
    await tester.tap(find.text('设置').last);
    await tester.pumpAndSettle(const Duration(milliseconds: 500));
    expect(find.text('访问与安全'), findsOneWidget);
    expect(find.text('采集与编码'), findsOneWidget);
    expect(find.text('界面语言'), findsOneWidget);
  });
}
