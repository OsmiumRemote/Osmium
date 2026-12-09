import 'dart:async';
import 'dart:typed_data';

import 'clipboard_codec.dart';

abstract final class ClipboardControl {
  static const withdraw = 7;
  static const unavailable = 8;
  static const rawOffer = 12;
  static const rawRequest = 13;
  static const headerSize = 9;
  static const maxRawControlBytes = 32 * 1024;

  static bool isContent(int kind) =>
      kind == withdraw ||
      kind == unavailable ||
      kind == rawOffer ||
      kind == rawRequest;
}

/// Shared AUX clipboard control header. File-control packets use the same header.
Uint8List clipboardPacket(
  int kind,
  int revision,
  int request, [
  Uint8List? payload,
]) {
  final packet = Uint8List(
    ClipboardControl.headerSize + (payload?.length ?? 0),
  );
  ByteData.sublistView(packet)
    ..setUint8(0, kind)
    ..setUint32(1, revision, Endian.little)
    ..setUint32(5, request, Endian.little);
  if (payload != null) packet.setAll(ClipboardControl.headerSize, payload);
  return packet;
}

class ClipboardContentOffer {
  const ClipboardContentOffer(this.revision, this._selection);

  final int revision;
  final ClipboardRawSelection _selection;
  ClipboardFormat get format => ClipboardFormat.raw;
  String get type => format.name;
  int get size => _selection.size;

  Map<String, Uint8List>? decodeRawBody(Uint8List bytes) =>
      _selection.decodeBody(bytes);
}

/// The advertised copy owns a way to read its source, never the original payload.
class _LocalCopy {
  _LocalCopy(
    this.revision,
    this.manifest,
    this.expires,
    this.read,
    this.current,
  );

  final int revision;
  final ClipboardRawManifest manifest;
  final int expires;
  final Future<Object?> Function(List<String>) read;
  final bool Function() current;
  int? lastRequest;
  bool serving = false;
}

enum ClipboardReceipt { synced, cancelled, failed }

/// Per-peer clipboard protocol. AUX delivers bytes; this object owns both the
/// local copy and the matching remote offer, request, expiry and receipts.
class ClipboardExchange {
  ClipboardExchange({
    required this.enabled,
    required this.control,
    required this.body,
    required this.status,
    void Function()? changed,
    this.supportedFormats,
    this.readRevision,
    this.inlineLimit,
  }) : received = ClipboardReceiver(
         (phase, type, size) => status(false, phase, type, size),
         changed: changed,
       );

  final ClipboardReceiver received;
  static const maxBytes = 64 * 1024 * 1024;
  final bool Function() enabled;
  final Future<bool> Function(
    int kind,
    int revision,
    int request, [
    Uint8List? data,
  ])
  control;
  final Future<ClipboardReceipt> Function(
    ClipboardFormat format,
    Uint8List bytes,
    int request,
    bool Function() allowed,
  )
  body;
  final void Function(bool outgoing, String phase, String type, int size)
  status;
  final Future<List<String>> Function(List<String>)? supportedFormats;
  final Future<int?> Function()? readRevision;
  final int Function()? inlineLimit;
  _LocalCopy? _offer;
  ({ClipboardContentOffer offer, Future<int?> expected})? _automaticRequest;
  int _revision = 0;
  bool _disposed = false;

  bool _enabled() => !_disposed && enabled();

  void clear({String phase = 'cancelled'}) {
    _revision = _revision % 0xffffffff + 1;
    final old = _offer;
    _offer = null;
    if (old == null) return;
    unawaited(control(ClipboardControl.withdraw, old.revision, 0));
    if (old.lastRequest == null) status(true, phase, 'raw', -1);
  }

  Future<bool> copy(
    ClipboardCodec codec,
    Map<Object?, Object?> snapshot, {
    required bool richText,
    required int inlineLimit,
    required bool Function() current,
    Future<bool> Function()? ownsClipboard,
  }) async {
    if (!_enabled() || !current()) return false;
    clear();
    final revision = _revision;
    bool stillCurrent() => revision == _revision && _enabled() && current();
    final format = codec.select(snapshot, richText: richText);
    if (format == null) {
      status(true, 'failed', 'text', 0);
      return false;
    }
    final bytes = codec.encode(format, snapshot);
    if (bytes == null ||
        bytes.isEmpty ||
        bytes.length > inlineLimit ||
        bytes.length > maxBytes ||
        (ownsClipboard != null && !await ownsClipboard())) {
      if (stillCurrent())
        status(true, 'failed', format.name, bytes?.length ?? 0);
      return false;
    }
    return stillCurrent() &&
        await _deliver(format, revision, bytes, 0, stillCurrent);
  }

  Future<bool> copyRaw(
    Map<Object?, Object?> snapshot, {
    required Duration lifetime,
    required bool Function() current,
    required Future<Map<Object?, Object?>?> Function(List<String>) readSource,
    Future<bool> Function()? ownsClipboard,
  }) async {
    if (!_enabled() || !current()) return false;
    clear();
    final revision = _revision;
    final manifest = ClipboardRawManifest.fromSnapshot(snapshot);
    final metadata = manifest?.encode();
    if (manifest == null ||
        metadata == null ||
        metadata.length + ClipboardControl.headerSize >
            ClipboardControl.maxRawControlBytes) {
      status(true, 'failed', 'raw', -1);
      return false;
    }
    if (ownsClipboard != null && !await ownsClipboard()) return false;
    if (revision != _revision || !_enabled() || !current()) return false;
    final expires =
        DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds;
    final copy = _LocalCopy(
      revision,
      manifest,
      expires,
      _rawSource(readSource, ownsClipboard),
      current,
    );
    _offer = copy;
    status(true, 'offered', 'raw', -1);
    final sent = await control(
      ClipboardControl.rawOffer,
      revision,
      0,
      metadata,
    );
    if (!sent && identical(copy, _offer) && copy.lastRequest == null)
      clear(phase: 'failed');
    return sent || copy.lastRequest != null;
  }

  Future<Object?> Function(List<String>) _rawSource(
    Future<Map<Object?, Object?>?> Function(List<String>) read,
    Future<bool> Function()? ownsClipboard,
  ) => (formats) async {
    final snapshot = await read(formats);
    if (ownsClipboard != null && !await ownsClipboard()) return null;
    return snapshot?['formats'];
  };

  Future<bool> _deliver(
    ClipboardFormat format,
    int revision,
    Uint8List bytes,
    int request,
    bool Function() allowed,
  ) async {
    status(true, 'transferring', format.name, bytes.length);
    ClipboardReceipt receipt;
    try {
      receipt = await body(format, bytes, request, allowed);
    } on Exception {
      receipt = ClipboardReceipt.failed;
    }
    if (_revision == revision && allowed())
      status(true, receipt.name, format.name, bytes.length);
    return receipt != ClipboardReceipt.failed;
  }

  Future<void> _serve(int revision, int request, Uint8List selection) async {
    final copy = _offer;
    void unavailable() =>
        unawaited(control(ClipboardControl.unavailable, revision, request));
    if (copy == null || copy.revision != revision || !_enabled()) {
      unavailable();
      return;
    }
    final last = copy.lastRequest;
    if (last != null && (request - last).toSigned(32) <= 0) return;
    bool current() =>
        identical(copy, _offer) &&
        _enabled() &&
        copy.current() &&
        DateTime.now().millisecondsSinceEpoch < copy.expires;
    final selected = copy.manifest.decodeRequest(selection, maxBytes);
    if (selected == null || copy.serving || !current()) {
      unavailable();
      return;
    }
    copy.lastRequest = request;
    copy.serving = true;
    try {
      Uint8List? bytes;
      try {
        bytes = selected.encodeBody(await copy.read(selected.formatIds));
      } on Exception {
        // Native access can end while reading the advertised revision.
      }
      if (!current() || bytes == null) {
        if (identical(copy, _offer)) {
          clear();
          status(true, 'failed', 'raw', selected.size);
        }
        unavailable();
        return;
      }
      // Once accepted, the paste owns its bytes independently of later copies.
      if (!await _deliver(
        ClipboardFormat.raw,
        revision,
        bytes,
        request,
        _enabled,
      ))
        unavailable();
    } finally {
      copy.serving = false;
    }
  }

  bool handleControl(
    Uint8List packet,
    int transfer,
    Duration lifetime, {
    Future<int?>? initialRevision,
  }) {
    if (!_enabled() ||
        packet.length < ClipboardControl.headerSize ||
        packet.length > ClipboardControl.maxRawControlBytes)
      return false;
    final header = ByteData.sublistView(packet);
    final kind = packet[0];
    final revision = header.getUint32(1, Endian.little);
    final request = header.getUint32(5, Endian.little);
    final hasPayload = packet.length > ClipboardControl.headerSize;
    if (revision == 0) return false;
    switch (kind) {
      case ClipboardControl.rawOffer:
        if (request != 0 || !hasPayload) return false;
        final manifest = ClipboardRawManifest.decode(
          Uint8List.sublistView(packet, ClipboardControl.headerSize),
        );
        if (manifest == null) return false;
        if (received._acceptOffer(revision, transfer, withdraw: false)) {
          final expected = _readAutomaticRevision(initialRevision);
          received.set(null, lifetime);
          unawaited(
            _selectRawFormats(manifest, revision, transfer, lifetime, expected),
          );
        }
        return true;
      case ClipboardControl.rawRequest:
        if (request == 0 || !hasPayload) return false;
        unawaited(
          _serve(
            revision,
            request,
            Uint8List.sublistView(packet, ClipboardControl.headerSize),
          ),
        );
        return true;
      case ClipboardControl.withdraw:
        if (request != 0 || hasPayload) return false;
        final previous = received.offer;
        if (received._acceptOffer(revision, transfer, withdraw: true)) {
          received.set(null, lifetime);
          if (previous != null && received.pending == null) {
            status(false, 'cancelled', previous.type, previous.size);
          }
        }
        return true;
      case ClipboardControl.unavailable:
        if (request == 0 || hasPayload) return false;
        final active = received.pending;
        if (active != null &&
            active.id == request &&
            active.offer.revision == revision &&
            active.transfer == null) {
          received.finish(active, 'failed', discard: true);
        }
        return true;
      default:
        return false;
    }
  }

  Future<void> _selectRawFormats(
    ClipboardRawManifest manifest,
    int revision,
    int transfer,
    Duration lifetime,
    Future<int?> expected,
  ) async {
    final expires =
        DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds;
    ClipboardRawSelection? selected;
    try {
      final supported = await supportedFormats?.call(manifest.formatIds);
      if (supported != null)
        selected = manifest.selectSupported(supported, maxBytes);
    } on Exception {
      // Availability can change if the native clipboard loses focus.
    }
    if (!_enabled() || !received._isCurrentOffer(revision, transfer)) return;
    final remaining = expires - DateTime.now().millisecondsSinceEpoch;
    if (remaining <= 0) return;
    if (selected == null) {
      if (received.pending == null) status(false, 'failed', 'raw', -1);
      return;
    }
    final offer = ClipboardContentOffer(revision, selected);
    received.set(offer, Duration(milliseconds: remaining));
    if (offer.size <= (inlineLimit?.call() ?? 0) && readRevision != null) {
      _automaticRequest = (offer: offer, expected: expected);
      _startAutomaticRequest();
    }
  }

  Future<int?> _readAutomaticRevision(Future<int?>? initialRevision) async {
    try {
      return await (initialRevision ?? readRevision?.call());
    } on Exception {
      return null;
    }
  }

  void _startAutomaticRequest() {
    final automatic = _automaticRequest;
    if (automatic == null) return;
    if (!identical(automatic.offer, received.offer)) {
      _automaticRequest = null;
    } else if (received.canRequest && _enabled()) {
      _automaticRequest = null;
      unawaited(
        _request(automatic.offer, () => automatic.expected, automatic: true),
      );
    }
  }

  Future<ClipboardContentRequest?> request(
    ClipboardContentOffer offer,
    Future<int?> Function() readRevision,
  ) => _request(offer, readRevision, automatic: false);

  Future<ClipboardContentRequest?> _request(
    ClipboardContentOffer offer,
    Future<int?> Function() readRevision, {
    required bool automatic,
  }) => received.start(
    offer,
    _enabled,
    readRevision,
    (revision, id) => control(
      ClipboardControl.rawRequest,
      revision,
      id,
      offer._selection.encodeRequest(),
    ),
    automatic: automatic,
  );

  void dispose() {
    _disposed = true;
    _offer = null;
    _automaticRequest = null;
    received.clear();
  }

  void expire(int now) {
    received.expire(now);
    _startAutomaticRequest();
    final copy = _offer;
    if (copy != null && !copy.serving && now >= copy.expires)
      clear(phase: 'expired');
  }
}

class ClipboardContentRequest {
  ClipboardContentRequest(this.id, this.offer, this.expected, {required this.automatic})
      : startDeadline = DateTime.now().millisecondsSinceEpoch + 12000;
  final int id;
  final ClipboardContentOffer offer;
  final int expected;
  final bool automatic;
  final int startDeadline;
  final result = Completer<bool>();
  late final Future<void> dispatched;
  int? transfer;
}

/// A request retains its own offer if another copy arrives while it is reading.
class ClipboardReceiver {
  ClipboardReceiver(this._emit, {this.changed});
  final void Function(String phase, String type, int size) _emit;
  void _offerStatus(String phase, ClipboardContentOffer offer) => _emit(phase, offer.type, offer.size);
  final void Function()? changed;
  ClipboardContentOffer? offer;
  ClipboardContentRequest? pending;
  int _expires = 0;
  int _serial = 0;
  bool _checking = false;
  bool get canRequest => offer != null && pending == null && !_checking;

  int? _latestTransfer;
  int? _offerRevision;
  bool _offerWithdrawn = false;
  int? get latestTransfer => _latestTransfer;
  bool _newer(int transfer) => _latestTransfer == null || (transfer - _latestTransfer!).toSigned(32) > 0;

  // Content and offers share the transfer sequence. A withdrawal can refer to
  // the currently advertised revision after a newer transfer has started.
  bool _acceptOffer(int revision, int transfer, {required bool withdraw}) {
    final last = _offerRevision;
    if (last != null) {
      final difference = (revision - last).toSigned(32);
      if (difference < 0 || difference == 0 && (!withdraw || _offerWithdrawn)) return false;
    }
    if (_newer(transfer)) {
      _latestTransfer = transfer;
    } else if (!withdraw) {
      return false;
    }
    _offerRevision = revision;
    _offerWithdrawn = withdraw;
    return true;
  }

  bool _isCurrentOffer(int revision, int transfer) =>
      _offerRevision == revision && _latestTransfer == transfer && !_offerWithdrawn;

  ClipboardContentRequest? matchResponse(ByteData header, int offset, ClipboardFormat format, int size) {
    final request = pending;
    if (header.lengthInBytes != offset + 4 || request == null || request.transfer != null ||
        header.getUint32(offset, Endian.little) != request.id || request.offer.format != format ||
        request.offer.size != size) return null;
    return request;
  }

  bool beginTransfer(int id, ClipboardContentRequest? request, ClipboardFormat format, int size, Duration lifetime) {
    if (request != null) {
      request.transfer = id;
      return true;
    }
    if (!_newer(id)) return false;
    _latestTransfer = id;
    set(null, lifetime);
    if (pending == null) _emit('transferring', format.name, size);
    return true;
  }

  void endTransfer(int id, ClipboardContentRequest? request, ClipboardFormat format, int size, String phase) {
    if (request != null) {
      finish(request, phase, discard: phase == 'cancelled');
    } else if (id == _latestTransfer && pending == null && offer == null) {
      _emit(phase, format.name, size);
    }
  }

  Future<ClipboardReceipt> deliver(int transfer, ClipboardContentRequest? request, Future<int?>? revision,
      bool Function() active, Future<bool?> Function(int revision, bool Function() current) write) async {
    bool current() => active() && (request == null
        ? transfer == _latestTransfer
        : identical(request, pending) &&
            (!request.automatic || (_offerRevision == request.offer.revision && !_offerWithdrawn)));
    try {
      final expected = request?.expected ?? await revision;
      if (!active() || expected == null) return ClipboardReceipt.failed;
      if (!current()) return ClipboardReceipt.cancelled;
      return switch (await write(expected, current)) {
        true => ClipboardReceipt.synced,
        false => ClipboardReceipt.failed,
        null => ClipboardReceipt.cancelled,
      };
    } on Exception {
      return ClipboardReceipt.failed;
    }
  }

  void set(ClipboardContentOffer? next, Duration lifetime) {
    if (identical(next, offer)) return;
    offer = next;
    if (next != null) {
      _expires = DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds;
      if (pending == null) {
        _offerStatus('offered', next);
        return;
      }
    }
    changed?.call();
  }

  Future<ClipboardContentRequest?> start(ClipboardContentOffer selected,
      bool Function() allowed, Future<int?> Function() revision,
      Future<bool> Function(int revision, int id) send, {required bool automatic}) async {
    if (!canRequest || !identical(selected, offer) || !allowed()) return null;
    _checking = true;
    int? expected;
    try {
      expected = await revision();
    } on Exception {
      // A native platform can lose access while resolving the revision.
    } finally {
      _checking = false;
    }
    if (!allowed() || !identical(selected, offer) || pending != null) return null;
    if (expected == null) {
      _offerStatus('failed', selected);
      return null;
    }
    _serial = _serial % 0xffffffff + 1;
    final request = ClipboardContentRequest(_serial, selected, expected, automatic: automatic);
    pending = request;
    _offerStatus('transferring', selected);
    request.dispatched = send(selected.revision, request.id).then((sent) {
      if (!sent && request.transfer == null) finish(request, 'failed');
    });
    return request;
  }

  void finish(ClipboardContentRequest request, String phase, {bool discard = false}) {
    if (!identical(request, pending)) return;
    pending = null;
    final ok = phase == 'synced';
    request.result.complete(ok);
    if ((ok || discard) && identical(request.offer, offer)) offer = null;
    final newest = offer;
    if (newest != null && !identical(newest, request.offer)) {
      _offerStatus('offered', newest);
    } else {
      _offerStatus(phase, request.offer);
    }
  }

  void expire(int now) {
    final current = offer;
    if (current != null && now >= _expires) {
      offer = null;
      if (pending == null) _offerStatus('expired', current);
      changed?.call();
    }
    final request = pending;
    if (request != null && request.transfer == null && now >= request.startDeadline) {
      finish(request, 'failed');
    }
  }

  void clear() {
    offer = null;
    final request = pending;
    if (request != null) finish(request, 'cancelled');
  }
}
