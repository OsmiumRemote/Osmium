// Fake-client handshake probe for the Linux host UI (Stage 2 verification).
//
// Pure Dart + dart:ffi — no Flutter imports — so it runs with `dart run` and
// drives a REAL session handshake against a running `osmium_linux_host` over
// the real signaling server, using the project's own `OsmiumEngine` wrapper
// (the same .so crypto the production clients use):
//
//   register → connect_request → connect_challenge (host ECDH + nonce)
//   → OsmiumMobile_DeriveSessionMaterial (client role) → connect_auth
//   → connect_auth_verified + bridge_candidates  (proves the Dart host flow:
//   material derivation, constant-time tag verify, transport + STUN probe)
//
// Usage:
//   dart run tool/fake_client.dart --host 394108981 [--code ABC123]
//        [--slow] [--wrong-code]
//
// --slow inserts pauses so the host UI can be screenshotted mid-handshake.
// --wrong-code authenticates with a bogus tag and expects connect_reject.
import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:math';
import 'dart:typed_data';

import 'package:osmium_linux_host/services/engine/osmium_engine.dart';

Future<void> main(List<String> args) async {
  var hostId = '394108981';
  String? code;
  String ltoken = '';
  var slow = false;
  var wrongCode = false;
  for (var i = 0; i < args.length; i++) {
    switch (args[i]) {
      case '--host':
        hostId = args[++i];
      case '--code':
        code = args[++i];
      case '--ltoken':
        // REQUIRED for a live handshake while the server keeps
        // guestControllerEnabled=false ("only logged-in accounts ... can initiate remote control"):
        // without a real account token the server drops connect_request.
        ltoken = args[++i];
      case '--slow':
        slow = true;
      case '--wrong-code':
        wrongCode = true;
    }
  }
  code ??= _latestAccessCode();
  if (code == null) {
    stderr.writeln('no --code and none found in host_ui.log');
    exit(2);
  }
  log('using access code $code (wrong=$wrongCode)');

  final engine = OsmiumEngine();
  if (!engine.isAvailable) {
    stderr.writeln('engine .so not loadable');
    exit(2);
  }

  // --- register a fresh client device -------------------------------
  final rng = Random.secure();
  final clientId =
      '1${List.generate(8, (_) => rng.nextInt(10)).join()}';
  final sessionId = List.generate(
    32,
    (_) => '0123456789ABCDEF'[rng.nextInt(16)],
  ).join();
  log('client=$clientId session=$sessionId');

  final ws = await WebSocket.connect('wss://api.osmiumremote.org');
  final server = StreamController<Map<String, dynamic>>.broadcast();
  ws.listen((raw) {
    if (raw is! String) return;
    try {
      final m = jsonDecode(raw) as Map<String, dynamic>;
      log('recv: ${jsonEncode(m).substring(0, 200)}');
      server.add(m);
    } catch (_) {}
  });

  Future<Map<String, dynamic>> expect(
    bool Function(Map<String, dynamic>) match,
    String what, {
    Duration timeout = const Duration(seconds: 20),
  }) async {
    return server.stream.firstWhere(match).timeout(
      timeout,
      onTimeout: () {
        throw TimeoutException('no $what within $timeout');
      },
    );
  }

  ws.add(jsonEncode({
    'type': 'register',
    'deviceId': clientId,
    'deviceSecret': 'fakeclientsecret0123456789',
    'fallbackDeviceSecret': 'fakfallbacksecret012345678',
    'instanceId': 'fakeclientinstance012345',
    'supportsDeviceIdReassign': true,
    'deviceName': 'Stage2 Fake Client',
    'allowRemote': false,
    'allowQuickLaunch': false,
    'powerProfile': {
      'allowRemotePower': false,
      'wolReady': false,
      'wolMacs': <String>[],
      'wolBroadcasts': <String>[],
    },
    'clientVersion': '1.3.0.0',
    'osVersion': 'Linux fake-client',
    'ltoken': 'garbagetoken',
  }));
  await expect((m) => m['type'] == 'registered', 'registered');
  log('registered as $clientId');

  // --- connect_request: ECDH keypair + session id we chose ----------
  final key = engine.generateKeyPair()!;
  final token16 = Uint8List.fromList(
    List.generate(16, (i) => int.parse(sessionId.substring(i * 2, i * 2 + 2), radix: 16)),
  );
  ws.add(jsonEncode({
    'type': 'connect_request',
    'sessionId': sessionId,
    'targetDeviceId': hostId,
    'clientName': 'Stage2 Fake Client',
    'clientPublicKey': key.publicKeyBase64,
    'enableEncryption': true,
    'ltoken': ltoken,
    'sameAccountConnect': false,
    'viewOnly': false,
    'candidates': <dynamic>[],
  }));
  log('connect_request sent');

  // --- connect_challenge: host ECDH + nonce -------------------------
  final challenge = await expect(
    (m) => m['type'] == 'connect_challenge' && m['sessionId'] == sessionId,
    'connect_challenge',
  );
  final hostPub = base64Decode(challenge['hostPublicKey'] as String);
  final nonce = base64Decode(challenge['hostChallengeNonce'] as String);
  log('connect_challenge OK: hostPublicKey=${hostPub.length}B nonce=${nonce.length}B');

  if (slow) {
    log('--- slow: waiting 8s (host UI should show the session connecting) ---');
    await Future<void>.delayed(const Duration(seconds: 8));
  }

  // --- derive the proof with the SAME .so crypto as real clients ----
  final material = engine.deriveSessionMaterial(
    keyHandle: key.handle,
    peerPubSpkiDer: hostPub,
    sessionToken16: token16,
    challengeNonce: nonce,
    accessCode: wrongCode ? 'ZZZZZZ' : code,
  )!;
  engine.destroyKeyPair(key.handle);
  final authTag = material.authTagBase64;
  log('auth tag derived: ${authTag.substring(0, 8)}…');

  ws.add(jsonEncode({
    'type': 'connect_auth',
    'sessionId': sessionId,
    'targetDeviceId': hostId,
    'authTag': authTag,
    'candidates': <dynamic>[],
    'audioCandidates': <dynamic>[],
    'transportCaps': ['kcp-v1', 'community-relay-v2'],
  }));
  log('connect_auth sent');

  if (wrongCode) {
    final reject = await expect(
      (m) =>
          m['type'] == 'connect_reject' && m['sessionId'] == sessionId,
      'connect_reject',
    );
    log('PASS wrong-code rejected: ${reject['code']} (${reject['reason']})');
    await ws.close();
    exit(0);
  }

  // --- connect_auth_verified: the host accepted our proof ----------
  final verified = await expect(
    (m) =>
        m['type'] == 'connect_auth_verified' && m['sessionId'] == sessionId,
    'connect_auth_verified',
  );
  log('PASS connect_auth_verified: ${jsonEncode(verified).substring(0, 160)}');

  // --- bridge: publish empty candidates, observe the host's ----------
  ws.add(jsonEncode({
    'type': 'bridge_candidates',
    'sessionId': sessionId,
    'candidates': <dynamic>[],
    'audioCandidates': <dynamic>[],
    'transportCaps': ['kcp-v1', 'community-relay-v2'],
  }));
  final hostCandidates = await expect(
    (m) =>
        m['type'] == 'bridge_candidates' && m['sessionId'] == sessionId,
    'host bridge_candidates',
  );
  log('PASS host bridge_candidates: ${jsonEncode(hostCandidates).substring(0, 160)}');

  // bridge_ready (if the server pairs a bridge for empty candidates) is
  // informational — the scripted client speaks no media transport.
  final ready = await expect(
    (m) =>
        m['type'] == 'bridge_ready' ||
        m['type'] == 'connect_reject' ||
        m['type'] == 'session_end',
    'bridge_ready / teardown',
    timeout: const Duration(seconds: 12),
  ).catchError((Object _) => <String, dynamic>{'type': '<timeout>'});
  log('observed: ${ready['type']}');

  if (slow) {
    log('--- slow: holding 6s before close ---');
    await Future<void>.delayed(const Duration(seconds: 6));
  }
  ws.add(jsonEncode({
    'type': 'session_end',
    'sessionId': sessionId,
    'targetDeviceId': hostId,
    'reason': 'fake client done',
    'role': 'client',
    'failed': false,
  }));
  await ws.close();
  log('done');
  exit(0);
}

String? _latestAccessCode() {
  final file = File(
    '${Platform.environment['HOME']}/.config/osmium-linux-host/host_ui.log',
  );
  if (!file.existsSync()) return null;
  final matches = RegExp(
    r'temporary access code: (\S+)',
  ).allMatches(file.readAsStringSync());
  return matches.isEmpty ? null : matches.last.group(1);
}

void log(String message) {
  stdout.writeln('[fake-client] $message');
}
