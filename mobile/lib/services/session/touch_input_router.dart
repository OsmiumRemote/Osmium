import 'package:osmium_mobile/core/constants/osmium_constants.dart';

class TouchInputRouter {
  TouchInputRouter({
    required void Function(WinKeySpec, bool) sendKey,
    required void Function(int, bool) sendMouseButton,
  }) : _keys = _InputReferences(sendKey),
       _mouse = _InputReferences(sendMouseButton);

  final _InputReferences<WinKeySpec> _keys;
  final _InputReferences<int> _mouse;
  final Map<Object, Set<WinKeySpec>> _keysByOwner = {};
  final Map<Object, int> _mouseByOwner = {};

  void setKeys(Object owner, Iterable<WinKeySpec> keys) {
    final next = keys.toSet();
    final previous = _keysByOwner.remove(owner) ?? const <WinKeySpec>{};
    for (final key in previous.toList().reversed) {
      if (!next.contains(key)) _keys.release(key);
    }
    for (final key in next) {
      if (!previous.contains(key)) _keys.acquire(key);
    }
    if (next.isNotEmpty) _keysByOwner[owner] = next;
  }

  bool isMouseButtonHeld(int button) => _mouseByOwner.containsValue(button);

  void setMouseButton(Object owner, int button) {
    if (_mouseByOwner[owner] == button) return;
    final previous = _mouseByOwner.remove(owner);
    if (previous != null) _mouse.release(previous);
    _mouse.acquire(button);
    _mouseByOwner[owner] = button;
  }

  void release(Object owner) {
    setKeys(owner, const []);
    final button = _mouseByOwner.remove(owner);
    if (button != null) _mouse.release(button);
  }

  void releaseAll() {
    for (final owner in {..._keysByOwner.keys, ..._mouseByOwner.keys}) {
      release(owner);
    }
  }
}

class _InputReferences<T> {
  _InputReferences(this._send);

  final void Function(T, bool) _send;
  final Map<T, int> _counts = {};

  void acquire(T input) {
    final count = _counts[input] ?? 0;
    if (count == 0) _send(input, true);
    _counts[input] = count + 1;
  }

  void release(T input) {
    final count = _counts[input] ?? 0;
    if (count == 0) return;
    if (count > 1) {
      _counts[input] = count - 1;
      return;
    }
    _counts.remove(input);
    _send(input, false);
  }
}
