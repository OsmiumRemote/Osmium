import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

abstract final class ClipboardControl {
  static const offer = 5, request = 6, withdraw = 7, unavailable = 8;
  static const headerSize = 9;
}

/// Shared AUX clipboard control header. File-control packets use the same header.
Uint8List clipboardPacket(
  int kind,
  int revision,
  int request, [
  Uint8List? payload,
]) {
  final packet = Uint8List(ClipboardControl.headerSize + (payload?.length ?? 0));
  ByteData.sublistView(packet)
    ..setUint8(0, kind)
    ..setUint32(1, revision, Endian.little)
    ..setUint32(5, request, Endian.little);
  if (payload != null) packet.setAll(ClipboardControl.headerSize, payload);
  return packet;
}

class ClipboardContentOffer {
  const ClipboardContentOffer(this.revision, this.type, this.size);

  final int revision;
  final String type;
  final int size;

  Uint8List encode() => utf8.encode(jsonEncode({'type': type, 'size': size}));

  static ClipboardContentOffer? decode(
    Uint8List packet,
    int revision,
    int maxBytes,
  ) {
    try {
      final value = jsonDecode(utf8.decode(Uint8List.sublistView(packet, ClipboardControl.headerSize)));
      if (value is Map) {
        final type = value['type'];
        final size = value['size'];
        if (type is String &&
            const {'text', 'html', 'image'}.contains(type) &&
            size is int &&
            (size == -1 || size > 0 && size <= maxBytes)) {
          return ClipboardContentOffer(revision, type, size);
        }
      }
    } on FormatException {
      return null;
    }
    return null;
  }
}

/// Offers and automatic content share a transfer sequence. A withdrawal may
/// reference the last advertised revision while a newer body is in flight.
class ClipboardOrder {
  int? latestTransfer;
  int? _offerRevision;

  bool apply(
    int revision,
    int transfer, {
    required bool withdraw,
    int? currentOffer,
  }) {
    final last = _offerRevision;
    if (last != null) {
      final order = (revision - last).toSigned(32);
      if (order < 0 || (order == 0 && (!withdraw || currentOffer != revision)))
        return false;
    }
    final latest = latestTransfer;
    final newer = latest == null || (transfer - latest).toSigned(32) > 0;
    if (!withdraw && !newer) return false;
    if (newer) latestTransfer = transfer;
    _offerRevision = revision;
    return true;
  }
}

/// Owns the right to reload one advertised copy, without retaining its body.
class LocalClipboardOffer<T> {
  LocalClipboardOffer(
    this.revision,
    this.type,
    this.size,
    Duration lifetime,
    this._load, {
    this.sourceCurrent,
  }) : expiresAtMs =
           DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds;

  final int revision;
  final T type;
  final int size;
  final int expiresAtMs;
  final Future<Uint8List?> Function() _load;
  final bool Function()? sourceCurrent;
  int? _lastRequest;
  bool sending = false;

  bool get hasBeenRequested => _lastRequest != null;
  bool get expired => DateTime.now().millisecondsSinceEpoch >= expiresAtMs;

  // One active read per offer. Duplicate control packets must not restart it.
  Future<void> serve(
    int request, {
    required bool Function() current,
    required Future<void> Function(Uint8List bytes) send,
    required void Function() unavailable,
    required void Function() sourceChanged,
  }) async {
    final last = _lastRequest;
    if (last != null && (request - last).toSigned(32) <= 0) return;
    bool valid() => !expired && current() && (sourceCurrent?.call() ?? true);
    if (sending || !valid()) {
      unavailable();
      return;
    }
    _lastRequest = request;
    sending = true;
    try {
      Uint8List? bytes;
      try {
        bytes = await _load();
      } on Exception {
        // The platform can lose access between advertising the copy and reading it.
      }
      if (!valid() || bytes == null || bytes.length != size) {
        if (current()) sourceChanged();
        unavailable();
        return;
      }
      await send(bytes);
    } finally {
      sending = false;
    }
  }
}

class ClipboardContentRequest {
  ClipboardContentRequest(this.id, this.offer, this.expected)
      : startDeadline = DateTime.now().millisecondsSinceEpoch + 12000;
  final int id;
  final ClipboardContentOffer offer;
  final int expected;
  final int startDeadline;
  final result = Completer<bool>();
  late final Future<void> dispatched;
  int? transfer;
}

/// A request retains its own offer if another copy arrives while it is reading.
class ClipboardReceiver {
  ClipboardReceiver(this.status, {this.changed});
  final void Function(String phase, ClipboardContentOffer offer) status;
  final void Function()? changed;
  ClipboardContentOffer? offer;
  ClipboardContentRequest? pending;
  int _expires = 0;
  int _serial = 0;
  bool _checking = false;
  bool get canRequest => offer != null && pending == null && !_checking;

  final order = ClipboardOrder();

  bool handleControl(Uint8List packet, int transfer, int maxBytes, Duration lifetime,
      Future<void> Function(int revision, int request) serve, {bool richContent = true}) {
    if (packet.length < ClipboardControl.headerSize || packet.length > ClipboardControl.headerSize + 256) {
      return false;
    }
    final header = ByteData.sublistView(packet);
    final kind = packet[0];
    final revision = header.getUint32(1, Endian.little);
    final request = header.getUint32(5, Endian.little);
    if (revision == 0 || kind != ClipboardControl.offer && packet.length != ClipboardControl.headerSize) {
      return false;
    }
    switch (kind) {
      case ClipboardControl.offer:
        if (request != 0) return false;
        final next = ClipboardContentOffer.decode(packet, revision, maxBytes);
        if (next == null || !richContent && next.type != 'text') return false;
        if (order.apply(revision, transfer, withdraw: false)) set(next, lifetime);
        return true;
      case ClipboardControl.withdraw:
        if (request != 0) return false;
        final previous = offer;
        if (order.apply(revision, transfer, withdraw: true, currentOffer: previous?.revision)) {
          set(null, lifetime);
          if (previous != null && pending == null) status('cancelled', previous);
        }
        return true;
      case ClipboardControl.request:
        if (request == 0) return false;
        unawaited(serve(revision, request));
        return true;
      case ClipboardControl.unavailable:
        if (request == 0) return false;
        final active = pending;
        if (active != null && active.id == request && active.offer.revision == revision && active.transfer == null) {
          finish(active, 'failed', discard: true);
        }
        return true;
      default:
        return false;
    }
  }

  void set(ClipboardContentOffer? next, Duration lifetime) {
    if (identical(next, offer)) return;
    offer = next;
    if (next != null) {
      _expires = DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds;
      if (pending == null) {
        status('offered', next);
        return;
      }
    }
    changed?.call();
  }

  Future<ClipboardContentRequest?> start(ClipboardContentOffer selected,
      bool Function() allowed, Future<int?> Function() revision,
      Future<bool> Function(int revision, int id) send) async {
    if (!canRequest || !identical(selected, offer) || !allowed()) return null;
    _checking = true;
    int? expected;
    try {
      expected = await revision();
    } finally {
      _checking = false;
    }
    if (!allowed() || !identical(selected, offer) || pending != null) return null;
    if (expected == null) {
      status('failed', selected);
      return null;
    }
    _serial = _serial % 0xffffffff + 1;
    final request = ClipboardContentRequest(_serial, selected, expected);
    pending = request;
    status('transferring', selected);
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
      status('offered', newest);
    } else {
      status(phase, request.offer);
    }
  }

  void expire(int now) {
    final current = offer;
    if (current != null && now >= _expires) {
      offer = null;
      if (pending == null) status('expired', current);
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
