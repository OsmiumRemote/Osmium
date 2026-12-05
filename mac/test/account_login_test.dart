import 'package:dio/dio.dart';
import 'package:flutter/cupertino.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:macos_glass/macos_glass.dart';
import 'package:macos_ui/macos_ui.dart';
import 'package:osmium_mac/core/models/account_models.dart';
import 'package:osmium_mac/services/account/account_service.dart';
import 'package:osmium_mac/services/signaling/signaling_client.dart';
import 'package:osmium_mac/services/storage/secure_storage_service.dart';
import 'package:osmium_mac/services/storage/settings_repository.dart';
import 'package:osmium_mac/state/app_controller.dart';
import 'package:osmium_mac/ui/account/account_widgets.dart';
import 'package:osmium_mac/ui/account/auth/account_auth_view.dart';
// ignore: depend_on_referenced_packages
import 'package:webview_flutter_platform_interface/webview_flutter_platform_interface.dart';

class _ReadyApp extends AppController {
  _ReadyApp({required super.accountService, required super.signaling})
    : super(settingsRepo: SettingsRepository());

  @override
  bool get initialized => true;
}

class _MemoryStorage extends SecureStorageService {
  AccountSessionData? savedSession;

  @override
  Future<void> saveAccountSession(AccountSessionData session) async {
    savedSession = session;
  }
}

class _CaptchaView extends WebViewPlatform {
  Uri? loadedUri;

  @override
  PlatformWebViewController createPlatformWebViewController(
    PlatformWebViewControllerCreationParams params,
  ) => _Controller(params, this);

  @override
  PlatformNavigationDelegate createPlatformNavigationDelegate(
    PlatformNavigationDelegateCreationParams params,
  ) => _Navigation(params);

  @override
  PlatformWebViewWidget createPlatformWebViewWidget(
    PlatformWebViewWidgetCreationParams params,
  ) => _View(params);
}

class _Controller extends PlatformWebViewController {
  _Controller(super.params, this.view) : super.implementation();
  final _CaptchaView view;

  @override
  Future<void> loadRequest(LoadRequestParams params) async {
    view.loadedUri = params.uri;
  }

  @override
  Future<void> setJavaScriptMode(JavaScriptMode mode) async {}

  @override
  Future<void> setPlatformNavigationDelegate(
    PlatformNavigationDelegate delegate,
  ) async {}
}

class _Navigation extends PlatformNavigationDelegate {
  _Navigation(super.params) : super.implementation();

  @override
  Future<void> setOnNavigationRequest(
    NavigationRequestCallback callback,
  ) async {}

  @override
  Future<void> setOnPageStarted(PageEventCallback callback) async {}

  @override
  Future<void> setOnPageFinished(PageEventCallback callback) async {}

  @override
  Future<void> setOnWebResourceError(WebResourceErrorCallback callback) async {}
}

class _View extends PlatformWebViewWidget {
  _View(super.params) : super.implementation();

  @override
  Widget build(BuildContext context) => const SizedBox.shrink();
}

Future<void> _pumpAccount(WidgetTester tester, AccountService service) async {
  final signaling = SignalingClient();
  addTearDown(service.dispose);
  addTearDown(signaling.dispose);
  await tester.pumpWidget(
    ProviderScope(
      overrides: [
        accountServiceProvider.overrideWithValue(service),
        appControllerProvider.overrideWith(
          (_) => _ReadyApp(accountService: service, signaling: signaling),
        ),
      ],
      child: MacosApp(
        builder: (_, child) =>
            GlassTheme(data: GlassThemeData.light(), child: child!),
        home: const AccountAuthView(),
      ),
    ),
  );
  await tester.pumpAndSettle();
}

AccountRow _signInRow(WidgetTester tester) => tester.widget<AccountRow>(
  find.ancestor(of: find.text('登录现有账户'), matching: find.byType(AccountRow)),
);

void main() {
  testWidgets(
    'HTTP 426 asks for an update and a fresh check restores sign-in',
    (tester) async {
      var upgradeRequired = true;
      final dio = Dio();
      dio.interceptors.add(
        InterceptorsWrapper(
          onRequest: (request, handler) {
            expect(request.path, '/api/auth/oauth/providers');
            handler.resolve(
              Response(
                requestOptions: request,
                statusCode: upgradeRequired ? 426 : 200,
                data: upgradeRequired
                    ? 'Upgrade Required'
                    : {
                        'ok': true,
                        'code': 0,
                        'data': {'google': true},
                      },
              ),
            );
          },
        ),
      );
      await _pumpAccount(tester, AccountService(_MemoryStorage(), dio: dio));

      expect(find.text('需要更新客户端'), findsOneWidget);
      expect(find.text('当前客户端版本已停用，请更新到最新版本'), findsOneWidget);
      expect(find.text('无法连接账号服务'), findsNothing);
      expect(_signInRow(tester).onTap, isNull);

      upgradeRequired = false;
      await tester.tap(find.text('重试'));
      await tester.pumpAndSettle();
      expect(find.text('需要更新客户端'), findsNothing);
      expect(find.text('Google'), findsOneWidget);
      expect(_signInRow(tester).onTap, isNotNull);
    },
  );

  testWidgets('failed third-party discovery leaves email sign-in available', (
    tester,
  ) async {
    final dio = Dio();
    final storage = _MemoryStorage();
    dio.interceptors.add(
      InterceptorsWrapper(
        onRequest: (request, handler) {
          switch (request.path) {
            case '/api/auth/oauth/providers':
              handler.resolve(
                Response(requestOptions: request, statusCode: 503),
              );
            case '/api/auth/login':
              handler.resolve(
                Response(
                  requestOptions: request,
                  statusCode: 200,
                  data: {
                    'ok': true,
                    'code': 0,
                    'data': {
                      'user_id': 'u1',
                      'stoken': 'session-token',
                      'ltoken': 'login-token',
                    },
                  },
                ),
              );
            default:
              throw StateError('Unexpected request: ${request.path}');
          }
        },
      ),
    );
    await _pumpAccount(tester, AccountService(storage, dio: dio));

    expect(find.text('暂时无法获取第三方登录方式'), findsOneWidget);
    expect(_signInRow(tester).onTap, isNotNull);
    await tester.tap(find.text('登录现有账户'));
    await tester.pumpAndSettle();
    await tester.enterText(
      find.byType(CupertinoTextField),
      'tester@example.test',
    );
    await tester.tap(find.text('下一步'));
    await tester.pumpAndSettle();
    await tester.enterText(find.byType(CupertinoTextField), 'test-password');
    await tester.tap(find.text('立即登录'));
    await tester.pumpAndSettle();
    expect(storage.savedSession?.stoken, 'session-token');
  });

  testWidgets(
    'password login opens captcha and continues to two-factor verification',
    (tester) async {
      final oldWebView = WebViewPlatform.instance;
      final webView = _CaptchaView();
      WebViewPlatform.instance = webView;
      if (oldWebView != null) {
        addTearDown(() => WebViewPlatform.instance = oldWebView);
      }
      final dio = Dio();
      dio.interceptors.add(
        InterceptorsWrapper(
          onRequest: (request, handler) {
            final (status, code, data) = switch (request.path) {
              '/api/auth/oauth/providers' => (200, 0, <String, dynamic>{}),
              '/api/auth/login' => (
                202,
                100,
                {
                  'challenge_id': 'captcha-id',
                  'challenge_secret': 'challenge-secret',
                  'captcha_url': 'https://example.test/captcha/captcha-id',
                  'poll_url': 'https://example.test/api/auth/challenge/status',
                  'expires_in': 300,
                },
              ),
              'https://example.test/api/auth/challenge/status' => (
                202,
                102,
                {'two_fa_token': 'second-step'},
              ),
              '/api/auth/login/2fa/verify' => (
                200,
                0,
                {
                  'user_id': 'u1',
                  'stoken': 'session-token',
                  'ltoken': 'login-token',
                },
              ),
              _ => throw StateError('Unexpected request: ${request.path}'),
            };
            if (code == 102) {
              expect(request.headers['X-Challenge-Secret'], 'challenge-secret');
            }
            if (request.path == '/api/auth/login/2fa/verify') {
              expect(request.data, {
                'two_fa_token': 'second-step',
                'code': '123456',
              });
            }
            handler.resolve(
              Response(
                requestOptions: request,
                statusCode: status,
                data: {'ok': true, 'code': code, 'data': data},
              ),
            );
          },
        ),
      );
      final storage = _MemoryStorage();
      final service = AccountService(storage, dio: dio);
      await _pumpAccount(tester, service);
      await tester.tap(find.text('登录现有账户'));
      await tester.pumpAndSettle();
      await tester.enterText(
        find.byType(CupertinoTextField),
        'tester@example.test',
      );
      await tester.tap(find.text('下一步'));
      await tester.pumpAndSettle();
      await tester.enterText(find.byType(CupertinoTextField), 'test-password');
      await tester.tap(find.text('立即登录'));
      for (var i = 0; i < 20 && webView.loadedUri == null; i++) {
        await tester.pump(const Duration(milliseconds: 30));
      }
      await tester.pump(const Duration(milliseconds: 400));
      expect(tester.takeException(), isNull);
      expect(find.text('安全验证'), findsOneWidget);
      expect(
        webView.loadedUri,
        Uri.parse('https://example.test/captcha/captcha-id'),
      );
      expect(storage.savedSession, isNull);

      await tester.pump(const Duration(milliseconds: 1200));
      await tester.pumpAndSettle();
      expect(find.text('动态验证码'), findsOneWidget);
      expect(storage.savedSession, isNull);
      await tester.enterText(find.byType(CupertinoTextField), '123456');
      await tester.tap(find.text('验证并登录'));
      await tester.pumpAndSettle();
      expect(storage.savedSession?.stoken, 'session-token');
    },
  );
}
