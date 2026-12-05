import 'dart:ffi';

/// Applies the host window mode (windowed / maximized / fullscreen) through the
/// GTK toolkit the Flutter embedder already runs on. Mirrors the Windows
/// `Set_UiMode` / `Set_WinFullscreen` window-state switches. Values are applied
/// live and never touch the capture/encode path.
///
/// GTK calls must run on the platform (GTK main) thread — which is the Flutter
/// UI thread — so calling from a widget callback is safe.
final class _GList extends Struct {
  external Pointer<Void> data;
  external Pointer<_GList> next;
  external Pointer<_GList> prev;
}

class WindowModeService {
  WindowModeService._();

  /// `mode` is one of: windowed, maximized, fullscreen, borderless.
  static void apply(String mode) {
    try {
      final lib = DynamicLibrary.open('libgtk-3.so.0');
      final listToplevels =
          lib.lookupFunction<Pointer<_GList> Function(), Pointer<_GList> Function()>(
              'gtk_window_list_toplevels');
      final maximize =
          lib.lookupFunction<Void Function(Pointer<Void>), void Function(Pointer<Void>)>(
              'gtk_window_maximize');
      final unmaximize =
          lib.lookupFunction<Void Function(Pointer<Void>), void Function(Pointer<Void>)>(
              'gtk_window_unmaximize');
      final fullscreen =
          lib.lookupFunction<Void Function(Pointer<Void>), void Function(Pointer<Void>)>(
              'gtk_window_fullscreen');
      final unfullscreen =
          lib.lookupFunction<Void Function(Pointer<Void>), void Function(Pointer<Void>)>(
              'gtk_window_unfullscreen');

      final list = listToplevels();
      if (list == nullptr) return;
      final window = list.ref.data;
      if (window == nullptr) return;

      switch (mode) {
        case 'fullscreen':
          unmaximize(window);
          fullscreen(window);
          break;
        case 'maximized':
          unfullscreen(window);
          maximize(window);
          break;
        case 'windowed':
        case 'borderless':
          unfullscreen(window);
          unmaximize(window);
          break;
      }
    } catch (_) {
      // GTK not present (headless / test) — the preference is still persisted.
    }
  }
}