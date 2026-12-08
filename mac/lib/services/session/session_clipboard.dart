import 'dart:async';
import 'dart:developer' as developer;
import 'dart:io';
import 'dart:typed_data';

import '../engine/platform_bridge.dart';
import 'aux_channel.dart';

class SessionClipboard {
  SessionClipboard({
    required this._platform,
    required this._channel,
    required this._canShare,
    required this._canWatch,
  }) {
    _channel.readClipboardRevision = _platform.readClipboardRevision;
    _channel.writeClipboard = _writeIncoming;
    unawaited(_enableNativeClipboardFiles());
    _timer = Timer.periodic(const Duration(milliseconds: 250), (_) => _poll());
  }

  final PlatformBridge _platform;
  final AuxTransferChannel _channel;
  final bool Function() _canShare;
  final bool Function() _canWatch;
  static Future<void> _writes = Future.value();

  static Future<T> _orderedWrite<T>(Future<T> Function() write) {
    final result = _writes.then((_) => write());
    _writes = result.then<void>((_) {}, onError: (Object _) {});
    return result;
  }
  static (int, Object)? _copyRoute;
  final Object _owner = Object();
  static int _localOfferSerial = 0;
  int? _lastFileOfferRevision;
  ({int local, int remote, ClipboardFileManifest manifest})? _incomingOffer;
  final Map<int, ({int remote, ClipboardFileManifest manifest})> _nativeOffers = {};
  StreamSubscription<Map<Object?, Object?>>? _clipboardFileEvents;

  void _retireNativeOffer(int local) {
    Timer(const Duration(seconds: 15), () {
      if (_incomingOffer?.local != local) _nativeOffers.remove(local);
    });
  }

  Future<void> _enableNativeClipboardFiles() async {
    if (!await _platform.clipboardFilePasteAvailable() || _timer == null) return;
    _clipboardFileEvents = _platform.clipboardFileEvents.listen(
      (event) => unawaited(_pasteRequested(event)),
    );
    _channel.enableNativeClipboardFiles(_publishFileOffer);
  }

  Future<bool> _publishFileOffer(int remote, Uint8List? bytes, int? expected) => _orderedWrite(() async {
    if (_timer == null) return false;
    final previous = _incomingOffer;
    final last = _lastFileOfferRevision;
    if (last != null && (remote - last).toSigned(32) <= 0) return true;
    if (bytes == null) {
      _lastFileOfferRevision = remote;
      _incomingOffer = null;
      if (previous != null) {
        _retireNativeOffer(previous.local);
        await _platform.withdrawClipboardFileOffer(previous.local);
      }
      return true;
    }
    if (!_channel.canReceiveFile) return false;
    final manifest = ClipboardFileManifest.parse(bytes);
    if (expected == null || manifest == null) return false;
    final local = ++_localOfferSerial;
    _incomingOffer = (local: local, remote: remote, manifest: manifest);
    _nativeOffers[local] = (remote: remote, manifest: manifest);
    final published = await _platform.publishClipboardFileOffer(local, manifest.nativeEntries, expected);
    if (published == 1) {
      if (previous != null) _retireNativeOffer(previous.local);
    } else {
      if (_incomingOffer?.local == local) _incomingOffer = previous;
      _nativeOffers.remove(local);
    }
    if (published == 1 || published == 2) {
      _lastFileOfferRevision = remote;
      return true;
    }
    return false;
  });

  Future<void> _pasteRequested(Map<Object?, Object?> event) async {
    final request = event['requestID'];
    final root = event['stagingRoot'];
    if (event['type'] != 'clipboardFilePaste' || request is! String || root is! String) return;
    final revision = event['offerRevision'];
    final offer = _nativeOffers[revision];
    if (offer == null) return; // Another session owns this native offer.

    bool ready = false;
    try {
      final download = ClipboardFileDownload(offer.manifest, Directory(root),
          () => _platform.completeClipboardFilePaste(request, true));
      ready = await _channel.requestClipboardFiles(offer.remote, download);
    } finally {
      if (!ready) await _platform.completeClipboardFilePaste(request, false);
    }
  }

  bool _claim(int? revision) {
    if (revision == null) return false;
    final route = _copyRoute;
    if (route == null || revision > route.$1) _copyRoute = (revision, _owner);
    return _copyRoute == (revision, _owner);
  }

  Future<bool?> _writeIncoming(Object value, int? expected, bool Function() isCurrent) {
    if (expected == null) return Future.value(false);
    return _orderedWrite(() async {
      if (!isCurrent()) return null;
      if (!_active || !(value is List<String> ? _channel.canReceiveFile : _channel.canSendClipboard)) return false;
      return _platform.writeSessionClipboard(value, expectedRevision: expected);
    });
  }

  Timer? _timer;
  int? _revision;
  bool _polling = false;
  int _generation = 0;
  int? _readRetryRevision;
  int _readAttempts = 0;
  static const _maxAttempts = 3;

  bool get _active => _timer != null && _canShare();

  Future<void> _poll() async {
    final offer = _incomingOffer;
    if (!_channel.canReceiveFile && offer != null) {
      _incomingOffer = null;
      _retireNativeOffer(offer.local);
      unawaited(_platform.withdrawClipboardFileOffer(offer.local));
    }
    if (!_active ||
        (!_channel.canSendClipboard && !_channel.canAutomaticallySendFile)) {
      _revision = null;
      return;
    }
    if (_polling || !_canWatch()) return;
    _polling = true;
    final readGeneration = _generation;
    try {
      final snapshot = await _platform.readSessionClipboard(
        previousRevision: _revision,
        includeTextAndImage: _channel.canSendClipboard,
        includeFiles: _channel.canAutomaticallySendFile,
      );
      if (!_active || !_canWatch() || readGeneration != _generation || snapshot == null) return;
      final revision = snapshot['revision'] as int?;
      if (revision == _revision) return;
      if (snapshot['retry'] == true) {
        if (revision != _readRetryRevision) {
          _readRetryRevision = revision;
          _readAttempts = 0;
          _generation++;
        }
        if (++_readAttempts >= _maxAttempts) {
          _revision = revision;
          developer.log('Clipboard sync stopped: could not read the selected format',
              name: 'osmium.clipboard');
        }
        return;
      }
      _readRetryRevision = null;
      _revision = revision;
      final generation = ++_generation;
      final paths = (snapshot['paths'] as List?)?.whereType<String>().toList();
      if (paths != null && paths.isNotEmpty && _channel.canSendFile) {
        if (_claim(revision)) unawaited(_sendFiles(paths, generation));
      } else {
        _channel.withdrawClipboardFiles();
        unawaited(_sendContent(snapshot, generation));
      }
    } on Exception {
      // A copied file can disappear before the transfer starts.
    } finally {
      _polling = false;
    }
  }

  Future<bool> push() async {
    if (!_active || !_channel.canSendClipboard) return false;
    final generation = ++_generation;
    for (var attempt = 1; attempt <= _maxAttempts && _active; attempt++) {
      Map<Object?, Object?>? snapshot;
      try {
        snapshot = await _platform.readSessionClipboard(manual: true);
      } on Exception {
        // Native clipboard access can briefly fail during a local copy.
      }
      if (!_active || generation != _generation) return false;
      if (snapshot != null && snapshot['retry'] != true) {
        _revision = snapshot['revision'] as int?;
        return _sendContent(snapshot, generation);
      }
      if (attempt < _maxAttempts) {
        await Future<void>.delayed(Duration(milliseconds: 60 * attempt));
      }
    }
    return false;
  }

  Future<void> _sendFiles(List<String> paths, int generation) async {
    bool isCurrent() => _active && generation == _generation && _channel.canSendFile;
    for (var attempt = 1; attempt <= _maxAttempts && isCurrent(); attempt++) {
      try {
        if (await _channel.offerClipboardFiles(paths, isCurrent)) return;
      } on FileSystemException {
        // The file selection can change before the transfer starts.
      }
      if (attempt < _maxAttempts && isCurrent()) {
        await Future<void>.delayed(Duration(milliseconds: 150 * attempt));
      }
    }
  }

  Future<bool> _sendContent(Map<Object?, Object?> snapshot, int generation) async {
    final text = snapshot['text'];
    final html = snapshot['html'];
    final bmp = snapshot['bmp'];
    bool isCurrent() =>
        _active && _channel.canSendClipboard && generation == _generation;
    if (html is! String && text is! String && bmp is! Uint8List) return false;
    if (!isCurrent() || !_claim(snapshot['revision'] as int?)) return false;

    Future<bool> send() {
      if (html is String && _channel.canSendClipboardHtml) {
        return _channel.sendClipboardHtml(
          text is String ? text : '',
          html,
          isCurrent,
        );
      }
      if (text is String) return _channel.sendClipboardText(text, isCurrent);
      if (bmp is Uint8List) return _channel.sendClipboardBmp(bmp, isCurrent);
      return Future.value(false);
    }

    for (var attempt = 1; attempt <= _maxAttempts && isCurrent(); attempt++) {
      final sent = await send();
      if (sent) return true;
      if (attempt < _maxAttempts && isCurrent()) {
        await Future<void>.delayed(Duration(milliseconds: 150 * attempt));
      }
    }
    if (isCurrent()) {
      developer.log('Clipboard sync stopped: peer did not confirm delivery',
          name: 'osmium.clipboard');
    }
    return false;
  }

  void dispose() {
    _timer?.cancel();
    _timer = null;
    unawaited(_clipboardFileEvents?.cancel());
    final offer = _incomingOffer;
    _incomingOffer = null;
    _nativeOffers.clear();
    if (offer != null) unawaited(_platform.withdrawClipboardFileOffer(offer.local));
  }
}
