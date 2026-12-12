import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_mac/services/network/mac_update_service.dart';

void main() {
  MacUpdate? update(
    String version, {
    Object? build,
    String installed = '1.3.1+9',
    bool linux = false,
  }) => MacUpdate.fromManifest(
    {
      'ok': true,
      'data': {
        'version': version,
        'versionCode': ?build,
        'downloads': {'dmg': 'https://example.org/app.dmg'},
      },
    },
    installed,
    linux: linux,
  );

  test('new builds of the same short version get distinct notices', () {
    expect(update('1.3.1.0', build: 10)?.version, '1.3.1+10');
    expect(update('1.3.1', build: 11)?.version, '1.3.1+11');
    expect(update('1.3.1', build: 9), isNull);
    expect(update('1.3.1', build: 8), isNull);
  });

  test('the short version takes precedence over a Mac build number', () {
    expect(update('1.3.2', build: 1)?.version, '1.3.2+1');
    expect(update('1.3.0', build: 100), isNull);
    expect(() => update('1.3.1', build: '10'), throwsFormatException);
  });

  test('legacy versions do not imply a new build', () {
    expect(update('1.3.1.0'), isNull);
    expect(update('1.3.1', build: 10, installed: '1.3.1'), isNull);
    expect(update('1.3.2')?.version, '1.3.2');
    expect(
      update('1.3.1.2', installed: '1.3.1.1', linux: true)?.version,
      '1.3.1.2',
    );
  });
}
