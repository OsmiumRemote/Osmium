#include "session_clipboard.h"

#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/gdkwayland.h>
#endif
#ifdef GDK_WINDOWING_X11
#include <gdk/gdkx.h>
#endif

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
constexpr char kOrigin[] = "application/x-osmium-clipboard-remote";
constexpr char kUris[] = "text/uri-list";
constexpr char kGnomeFiles[] = "x-special/gnome-copied-files";
constexpr char kHtml[] = "text/html";
constexpr size_t kMaxContent = 64 * 1024 * 1024;
constexpr size_t kMaxUris = 4 * 1024 * 1024;
constexpr int kMaxPixels = 16 * 1024 * 1024;

FlValue* Argument(FlMethodCall* call, const char* key) {
  auto* args = fl_method_call_get_args(call);
  return args && fl_value_get_type(args) == FL_VALUE_TYPE_MAP
             ? fl_value_lookup_string(args, key)
             : nullptr;
}

bool BoolArg(FlMethodCall* call, const char* key) {
  auto* value = Argument(call, key);
  return value && fl_value_get_type(value) == FL_VALUE_TYPE_BOOL &&
         fl_value_get_bool(value);
}

const char* ReadString(FlValue* value) {
  if (!value || fl_value_get_type(value) != FL_VALUE_TYPE_STRING) return nullptr;
  const char* text = fl_value_get_string(value);
  return text && strlen(text) <= kMaxContent ? text : nullptr;
}

void RespondStatus(FlMethodCall* call, int status) {
  g_autoptr(FlValue) value = fl_value_new_int(status);
  fl_method_call_respond_success(call, value, nullptr);
}

bool IsWayland(GtkWindow* window) {
#ifdef GDK_WINDOWING_WAYLAND
  return GDK_IS_WAYLAND_DISPLAY(gtk_widget_get_display(GTK_WIDGET(window)));
#else
  (void)window;
  return false;
#endif
}

bool CanReadRevision(GtkWindow* window) {
  // The Wayland compositor only reports clipboard changes to the focused app.
  return !IsWayland(window) || gtk_window_is_active(window);
}

// GtkClipboard reports ownership changes even when the new selection has the
// same bytes. The X11 owner check also catches a pending notification from
// another window before a write can replace its selection.
struct ClipboardState {
  explicit ClipboardState(GtkClipboard* board) : board(board), owner(Owner()) {
    g_signal_connect(board, "owner-change", G_CALLBACK(+[](
        GtkClipboard*, GdkEventOwnerChange*, gpointer data) {
      auto* state = static_cast<ClipboardState*>(data);
      state->owner = state->Owner();
      ++state->revision;
    }), this);
  }

  unsigned long Owner() const {
#ifdef GDK_WINDOWING_X11
    auto* display = gtk_clipboard_get_display(board);
    if (GDK_IS_X11_DISPLAY(display)) {
      return XGetSelectionOwner(gdk_x11_display_get_xdisplay(display),
          gdk_x11_atom_to_xatom_for_display(display, GDK_SELECTION_CLIPBOARD));
    }
#endif
    return 0;
  }

  int64_t Revision() {
    const auto current = Owner();
    if (current != owner) {
      owner = current;
      ++revision;
    }
    return revision;
  }

  GtkClipboard* board;
  unsigned long owner;
  int64_t revision = 1;
};

ClipboardState* StateFor(GtkClipboard* board) {
  constexpr char key[] = "osmium-session-clipboard";
  auto* state = static_cast<ClipboardState*>(g_object_get_data(G_OBJECT(board), key));
  if (!state) {
    state = new ClipboardState(board);
    g_object_set_data_full(G_OBJECT(board), key, state, [](gpointer data) {
      delete static_cast<ClipboardState*>(data);
    });
  }
  return state;
}

GdkAtom Target(const char* name) {
  return gdk_atom_intern_static_string(name);
}

bool HasTarget(GdkAtom* targets, int count, const char* name) {
  return count > 0 && std::find(targets, targets + count, Target(name)) != targets + count;
}

GdkAtom ImageTarget(GdkAtom* targets, int count) {
  for (const auto* name : {"image/png", "image/bmp", "image/x-bmp", "image/jpeg",
                           "image/webp", "image/tiff", "image/gif"}) {
    if (HasTarget(targets, count, name)) return Target(name);
  }
  return GDK_NONE;
}

// The GdkPixbuf BMP encoder drops alpha. Use a BITMAPV5HEADER with BGRA masks
// for sources with an alpha channel so the existing DIB wire format keeps it.
GBytes* EncodeAlphaBitmap(GdkPixbuf* image) {
  constexpr uint32_t fileHeader = 14;
  constexpr uint32_t infoHeader = 124;
  constexpr uint32_t pixelsOffset = fileHeader + infoHeader;
  const int width = gdk_pixbuf_get_width(image);
  const int height = gdk_pixbuf_get_height(image);
  const uint32_t pixelBytes = width * height * 4;
  const uint32_t length = pixelsOffset + pixelBytes;
  if (length > kMaxContent) return nullptr;
  auto* bitmap = static_cast<guchar*>(g_malloc0(length));
  auto write16 = [](guchar* dest, uint16_t value) {
    const auto bytes = GUINT16_TO_LE(value);
    memcpy(dest, &bytes, sizeof(bytes));
  };
  auto write32 = [](guchar* dest, uint32_t value) {
    const auto bytes = GUINT32_TO_LE(value);
    memcpy(dest, &bytes, sizeof(bytes));
  };
  bitmap[0] = 'B';
  bitmap[1] = 'M';
  write32(bitmap + 2, length);
  write32(bitmap + 10, pixelsOffset);
  auto* info = bitmap + fileHeader;
  write32(info, infoHeader);
  write32(info + 4, width);
  write32(info + 8, height);
  write16(info + 12, 1);   // Planes
  write16(info + 14, 32);  // Bits per pixel
  write32(info + 16, 3);   // BI_BITFIELDS
  write32(info + 20, pixelBytes);
  write32(info + 40, 0x00ff0000);
  write32(info + 44, 0x0000ff00);
  write32(info + 48, 0x000000ff);
  write32(info + 52, 0xff000000);
  write32(info + 56, 0x73524742);  // LCS_sRGB
  write32(info + 108, 4);         // LCS_GM_IMAGES
  const auto* pixels = gdk_pixbuf_read_pixels(image);
  const int rowBytes = gdk_pixbuf_get_rowstride(image);
  auto* destination = bitmap + pixelsOffset;
  for (int y = height - 1; y >= 0; --y) {
    const auto* source = pixels + static_cast<size_t>(y) * rowBytes;
    for (int x = 0; x < width; ++x) {
      *destination++ = source[2];
      *destination++ = source[1];
      *destination++ = source[0];
      *destination++ = source[3];
      source += 4;
    }
  }
  return g_bytes_new_take(bitmap, length);
}

void ConvertImage(GBytes* bytes, const char* output, GAsyncReadyCallback callback,
                  gpointer user_data) {
  g_autoptr(GTask) task = g_task_new(nullptr, nullptr, callback, user_data);
  g_task_set_task_data(task, g_bytes_ref(bytes), reinterpret_cast<GDestroyNotify>(g_bytes_unref));
  g_task_set_source_tag(task, const_cast<char*>(output));
  g_task_run_in_thread(task, [](GTask* task, gpointer, gpointer data, GCancellable*) {
    auto* bytes = static_cast<GBytes*>(data);
    auto* output = static_cast<const char*>(g_task_get_source_tag(task));
    g_autoptr(GdkPixbufLoader) loader = gdk_pixbuf_loader_new();
    bool oversized = false;
    g_signal_connect(loader, "size-prepared", G_CALLBACK(+[](
        GdkPixbufLoader* loader, int width, int height, gpointer data) {
      auto* oversized = static_cast<bool*>(data);
      if (width <= 0 || height <= 0 || width > kMaxPixels / height) {
        *oversized = true;
        gdk_pixbuf_loader_set_size(loader, 1, 1);
      }
    }), &oversized);
    gsize size = 0;
    const auto* input = static_cast<const guchar*>(g_bytes_get_data(bytes, &size));
    const bool loaded = gdk_pixbuf_loader_write(loader, input, size, nullptr);
    const bool closed = gdk_pixbuf_loader_close(loader, nullptr);
    auto* image = loaded && closed && !oversized ? gdk_pixbuf_loader_get_pixbuf(loader) : nullptr;
    if (image && gdk_pixbuf_get_has_alpha(image) && strcmp(output, "bmp") == 0) {
      if (auto* bmp = EncodeAlphaBitmap(image)) {
        g_task_return_pointer(task, bmp, reinterpret_cast<GDestroyNotify>(g_bytes_unref));
      } else {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_MESSAGE_TOO_LARGE, "Clipboard image is too large");
      }
      return;
    }
    gchar* buffer = nullptr;
    gsize length = 0;
    const bool saved = image && gdk_pixbuf_save_to_buffer(image, &buffer, &length, output, nullptr, nullptr);
    if (oversized || length > kMaxContent) {
      g_free(buffer);
      g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_MESSAGE_TOO_LARGE, "Clipboard image is too large");
      return;
    }
    if (!saved) {
      g_free(buffer);
      g_task_return_pointer(task, nullptr, nullptr);
      return;
    }
    g_task_return_pointer(task, g_bytes_new_take(buffer, length),
                          reinterpret_cast<GDestroyNotify>(g_bytes_unref));
  });
}

struct ReadRequest {
  ReadRequest(ClipboardState* state, GtkWindow* window, FlMethodCall* call)
      : state(state), window(GTK_WINDOW(g_object_ref(window))),
        board(GTK_CLIPBOARD(g_object_ref(state->board))),
        call(FL_METHOD_CALL(g_object_ref(call))), snapshot(fl_value_new_map()) {}

  ~ReadRequest() {
    fl_value_unref(snapshot);
    g_object_unref(call);
    g_object_unref(board);
    g_object_unref(window);
  }

  void Start() {
    if (!CanReadRevision(window)) {
      Finish();
      return;
    }
    revision = state->Revision();
    fl_value_set_string_take(snapshot, "revision", fl_value_new_int(revision));
    formats = BoolArg(call, "includeTextAndImage");
    files = BoolArg(call, "includeFiles");
    auto* last = Argument(call, "previousRevision");
    const bool changed = last && fl_value_get_type(last) == FL_VALUE_TYPE_INT &&
                         fl_value_get_int(last) != revision;
    if ((!formats && !files) || (!changed && !BoolArg(call, "manual"))) {
      Finish();
      return;
    }
    gtk_clipboard_request_targets(board, +[](GtkClipboard*, GdkAtom* targets,
                                             int count, gpointer data) {
      static_cast<ReadRequest*>(data)->ReadTargets(targets, count);
    }, this);
  }

  void ReadTargets(GdkAtom* targets, int count) {
    if (!CanReadRevision(window) || state->Revision() != revision ||
        HasTarget(targets, count, kOrigin)) {
      Finish();
      return;
    }
    if (!targets) {
      Finish(state->owner != 0);
      return;
    }
    hasText = formats && gtk_targets_include_text(targets, count);
    hasHtml = formats && HasTarget(targets, count, kHtml);
    image = formats ? ImageTarget(targets, count) : GDK_NONE;
    gnomeFiles = HasTarget(targets, count, kGnomeFiles);
    if (gnomeFiles || HasTarget(targets, count, kUris)) {
      if (gnomeFiles && !files) {
        Finish();
        return;
      }
      const auto target = Target(gnomeFiles ? kGnomeFiles : kUris);
      gtk_clipboard_request_contents(board, target, +[](
          GtkClipboard*, GtkSelectionData* selection, gpointer data) {
        static_cast<ReadRequest*>(data)->ReadPaths(selection);
      }, this);
      return;
    }
    ReadFormats();
  }

  void ReadPaths(GtkSelectionData* selection) {
    const int length = gtk_selection_data_get_length(selection);
    if (length <= 0 || static_cast<size_t>(length) > kMaxUris) {
      Finish(files);
      return;
    }
    const auto* bytes = reinterpret_cast<const char*>(gtk_selection_data_get_data(selection));
    std::string list(bytes, length);
    if (gnomeFiles) {
      const auto eol = list.find('\n');
      const auto action = list.substr(0, eol);
      if (eol == std::string::npos ||
          (action != "copy" && action != "cut" && action != "copy\r" && action != "cut\r")) {
        Finish(true);
        return;
      }
      list.erase(0, eol + 1);
    }
    g_auto(GStrv) uris = g_uri_list_extract_uris(list.c_str());
    g_autoptr(FlValue) paths = fl_value_new_list();
    for (auto** uri = uris; uri && *uri; ++uri) {
      g_autofree char* host = nullptr;
      g_autofree char* path = g_filename_from_uri(*uri, &host, nullptr);
      if (!path || (host && g_ascii_strcasecmp(host, "localhost") != 0) ||
          !g_utf8_validate(path, -1, nullptr)) continue;
      fl_value_append_take(paths, fl_value_new_string(path));
    }
    if (fl_value_get_length(paths) > 0) {
      if (files) fl_value_set_string_take(snapshot, "paths", g_steal_pointer(&paths));
      Finish();
      return;
    }
    if (gnomeFiles) {
      Finish(true);
      return;
    }
    // Browsers may expose a web URL and a separate plain-text representation.
    ReadFormats();
  }

  void ReadFormats() {
    if (!hasHtml) {
      ReadText();
      return;
    }
    gtk_clipboard_request_contents(board, Target(kHtml), +[](
        GtkClipboard*, GtkSelectionData* selection, gpointer data) {
      auto* request = static_cast<ReadRequest*>(data);
      auto length = gtk_selection_data_get_length(selection);
      const auto* bytes = reinterpret_cast<const char*>(gtk_selection_data_get_data(selection));
      if (bytes && length > 0 && bytes[length - 1] == '\0') --length;
      if (length > 0 && static_cast<size_t>(length) > kMaxContent) {
        request->TooLarge("html", length);
        return;
      }
      if (!bytes || length < 0 || !g_utf8_validate(bytes, length, nullptr)) {
        request->Finish(true);
        return;
      }
      request->htmlLength = length;
      fl_value_set_string_take(request->snapshot, "html", fl_value_new_string_sized(bytes, length));
      request->ReadText();
    }, this);
  }

  void ReadText() {
    if (!hasText) {
      ReadImage();
      return;
    }
    gtk_clipboard_request_text(board, +[](GtkClipboard*, const char* text, gpointer data) {
      auto* request = static_cast<ReadRequest*>(data);
      if (!text) {
        request->ReadImage();
        return;
      }
      const auto length = strlen(text) + request->htmlLength;
      if (length > kMaxContent) {
        request->TooLarge(request->hasHtml ? "html" : "text", length);
        return;
      }
      fl_value_set_string_take(request->snapshot, "text", fl_value_new_string(text));
      request->Finish();
    }, this);
  }

  void ReadImage() {
    if (fl_value_get_length(snapshot) > 1 || image == GDK_NONE) {
      Finish(fl_value_get_length(snapshot) == 1 && (hasText || hasHtml));
      return;
    }
    gtk_clipboard_request_contents(board, image, +[](
        GtkClipboard*, GtkSelectionData* selection, gpointer data) {
      auto* request = static_cast<ReadRequest*>(data);
      const auto length = gtk_selection_data_get_length(selection);
      if (length > 0 && static_cast<size_t>(length) > kMaxContent) {
        request->TooLarge("image", length);
        return;
      }
      if (length <= 0 ||
          request->state->Revision() != request->revision) {
        request->Finish(true);
        return;
      }
      g_autoptr(GBytes) bytes = g_bytes_new(gtk_selection_data_get_data(selection), length);
      ConvertImage(bytes, "bmp", +[](GObject*, GAsyncResult* result, gpointer data) {
        auto* request = static_cast<ReadRequest*>(data);
        g_autoptr(GError) error = nullptr;
        g_autoptr(GBytes) bmp = static_cast<GBytes*>(g_task_propagate_pointer(G_TASK(result), &error));
        if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_MESSAGE_TOO_LARGE)) {
          request->TooLarge("image", -1);
          return;
        }
        if (bmp) {
          gsize length = 0;
          const auto* bytes = static_cast<const uint8_t*>(g_bytes_get_data(bmp, &length));
          fl_value_set_string_take(request->snapshot, "bmp", fl_value_new_uint8_list(bytes, length));
        }
        request->Finish(!bmp);
      }, request);
    }, this);
  }

  void TooLarge(const char* type, int64_t size) {
    fl_value_unref(snapshot);
    snapshot = fl_value_new_map();
    fl_value_set_string_take(snapshot, "revision", fl_value_new_int(revision));
    fl_value_set_string_take(snapshot, "tooLarge", fl_value_new_bool(true));
    fl_value_set_string_take(snapshot, "type", fl_value_new_string(type));
    fl_value_set_string_take(snapshot, "size", fl_value_new_int(size));
    Finish();
  }

  void Finish(bool retry = false) {
    std::unique_ptr<ReadRequest> done(this);
    if (revision == 0 || !CanReadRevision(window)) {
      g_autoptr(FlValue) unavailable = fl_value_new_map();
      fl_value_set_string_take(unavailable, "unavailable", fl_value_new_bool(true));
      fl_method_call_respond_success(call, unavailable, nullptr);
      return;
    }
    if (state->Revision() != revision) {
      g_autoptr(FlValue) stale = fl_value_new_map();
      fl_value_set_string_take(stale, "revision", fl_value_new_int(revision));
      fl_value_set_string_take(stale, "retry", fl_value_new_bool(true));
      fl_method_call_respond_success(call, stale, nullptr);
      return;
    }
    if (retry) fl_value_set_string_take(snapshot, "retry", fl_value_new_bool(true));
    fl_method_call_respond_success(call, snapshot, nullptr);
  }

  ClipboardState* state;
  GtkWindow* window;
  GtkClipboard* board;
  FlMethodCall* call;
  FlValue* snapshot;
  int64_t revision = 0;
  size_t htmlLength = 0;
  bool formats = false;
  bool files = false;
  bool hasHtml = false;
  bool hasText = false;
  bool gnomeFiles = false;
  GdkAtom image = GDK_NONE;
};

enum Format : guint { kPlainText, kMarkup, kPng, kBmp, kFileUris, kGnome, kRemote };

struct ClipboardContent {
  ~ClipboardContent() {
    g_clear_pointer(&bmp, g_bytes_unref);
    g_clear_pointer(&png, g_bytes_unref);
  }

  std::string text;
  std::string html;
  std::string uris;
  std::string gnome;
  GBytes* bmp = nullptr;
  GBytes* png = nullptr;
};

void ServeClipboard(GtkClipboard*, GtkSelectionData* selection, guint format, gpointer data) {
  const auto& content = *static_cast<ClipboardContent*>(data);
  if (format == kPlainText) {
    gtk_selection_data_set_text(selection, content.text.c_str(), content.text.size());
    return;
  }
  const guchar* bytes = nullptr;
  gsize length = 0;
  if (format == kPng || format == kBmp) {
    bytes = static_cast<const guchar*>(g_bytes_get_data(format == kPng ? content.png : content.bmp, &length));
  } else {
    const std::string* value = format == kMarkup ? &content.html :
                               format == kFileUris ? &content.uris :
                               format == kGnome ? &content.gnome : nullptr;
    bytes = reinterpret_cast<const guchar*>(value ? value->data() : "1");
    length = value ? value->size() : 1;
  }
  gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8, bytes, length);
}

struct WriteRequest {
  WriteRequest(ClipboardState* state, GtkWindow* window, FlMethodCall* call, int64_t expected)
      : state(state), window(GTK_WINDOW(g_object_ref(window))),
        board(GTK_CLIPBOARD(g_object_ref(state->board))),
        call(FL_METHOD_CALL(g_object_ref(call))), expected(expected) {}

  ~WriteRequest() {
    g_object_unref(call);
    g_object_unref(board);
    g_object_unref(window);
  }

  void Start() {
    if (!CanReadRevision(window)) {
      Finish(0);
      return;
    }
    if (state->Revision() != expected) {
      Finish(2);
      return;
    }
    auto* value = Argument(call, "value");
    if (!value) {
      Finish(0);
      return;
    }
    switch (fl_value_get_type(value)) {
      case FL_VALUE_TYPE_STRING: {
        const char* text = ReadString(value);
        if (!text) break;
        content->text = text;
        Publish(true);
        return;
      }
      case FL_VALUE_TYPE_MAP: {
        const char* text = ReadString(fl_value_lookup_string(value, "text"));
        const char* html = ReadString(fl_value_lookup_string(value, "html"));
        if (!text || !html || strlen(text) + strlen(html) > kMaxContent) break;
        content->text = text;
        content->html = html;
        Publish(true);
        return;
      }
      case FL_VALUE_TYPE_LIST:
        if (!SetPaths(value)) break;
        Publish(false);
        return;
      case FL_VALUE_TYPE_UINT8_LIST: {
        const auto length = fl_value_get_length(value);
        const auto* bytes = fl_value_get_uint8_list(value);
        if (length < 54 || length > kMaxContent || bytes[0] != 'B' || bytes[1] != 'M') break;
        content->bmp = g_bytes_new(bytes, length);
        ConvertImage(content->bmp, "png", +[](GObject*, GAsyncResult* result, gpointer data) {
          auto* request = static_cast<WriteRequest*>(data);
          request->content->png = static_cast<GBytes*>(g_task_propagate_pointer(G_TASK(result), nullptr));
          if (request->content->png) request->Publish(false);
          else request->Finish(0);
        }, this);
        return;
      }
      default:
        break;
    }
    Finish(0);
  }

  bool SetPaths(FlValue* value) {
    const auto length = fl_value_get_length(value);
    if (!length) return false;
    content->gnome = "copy";
    for (size_t index = 0; index < length; ++index) {
      const char* path = ReadString(fl_value_get_list_value(value, index));
      if (!path || !g_path_is_absolute(path)) return false;
      g_autofree char* uri = g_filename_to_uri(path, nullptr, nullptr);
      if (!uri) return false;
      content->uris.append(uri).append("\r\n");
      content->gnome.append("\n").append(uri);
      if (content->uris.size() > kMaxUris || content->gnome.size() > kMaxUris) return false;
    }
    return true;
  }

  void Publish(bool text) {
    g_autoptr(GtkTargetList) targets = gtk_target_list_new(nullptr, 0);
    gtk_target_list_add(targets, Target(kOrigin), 0, kRemote);
    if (text) gtk_target_list_add_text_targets(targets, kPlainText);
    if (!content->html.empty()) gtk_target_list_add(targets, Target(kHtml), 0, kMarkup);
    if (content->png) {
      gtk_target_list_add(targets, Target("image/png"), 0, kPng);
      gtk_target_list_add(targets, Target("image/bmp"), 0, kBmp);
    }
    if (!content->uris.empty()) {
      gtk_target_list_add(targets, Target(kUris), 0, kFileUris);
      gtk_target_list_add(targets, Target(kGnomeFiles), 0, kGnome);
    }
    if (!CanReadRevision(window)) {
      Finish(0);
      return;
    }
    if (state->Revision() != expected) {
      Finish(2);
      return;
    }
    gint count = 0;
    auto* table = gtk_target_table_new_from_list(targets, &count);
    const bool written = gtk_clipboard_set_with_data(board, table, count, ServeClipboard,
        +[](GtkClipboard*, gpointer data) { delete static_cast<ClipboardContent*>(data); },
        content.get());
    gtk_target_table_free(table, count);
    if (written) {
      content.release();
      state->owner = state->Owner();
      ++state->revision;
    }
    Finish(written ? 1 : 0);
  }

  void Finish(int result) {
    std::unique_ptr<WriteRequest> done(this);
    RespondStatus(call, result);
  }

  ClipboardState* state;
  GtkWindow* window;
  GtkClipboard* board;
  FlMethodCall* call;
  int64_t expected;
  std::unique_ptr<ClipboardContent> content = std::make_unique<ClipboardContent>();
};
}  // namespace

bool HandleSessionClipboard(GtkWindow* window, FlMethodCall* call) {
  const char* method = fl_method_call_get_name(call);
  const bool read = strcmp(method, "readSessionClipboard") == 0;
  if (!read && strcmp(method, "writeSessionClipboard") != 0) return false;
  auto* board = gtk_widget_get_clipboard(GTK_WIDGET(window), GDK_SELECTION_CLIPBOARD);
  auto* state = StateFor(board);
  constexpr char focusSignal[] = "osmium-clipboard-focus-signal";
  if (IsWayland(window) && !g_object_get_data(G_OBJECT(window), focusSignal)) {
    g_signal_connect_object(window, "notify::is-active", G_CALLBACK(+[](
        GtkWindow*, GParamSpec*, GtkClipboard* board) {
      ++StateFor(board)->revision;
    }), G_OBJECT(board), G_CONNECT_DEFAULT);
    g_object_set_data(G_OBJECT(window), focusSignal, GINT_TO_POINTER(1));
  }
  // Let pending GDK owner-change events run before comparing revisions.
  if (read) {
    g_idle_add(+[](gpointer data) -> gboolean {
      static_cast<ReadRequest*>(data)->Start();
      return G_SOURCE_REMOVE;
    }, new ReadRequest(state, window, call));
  } else {
    auto* revision = Argument(call, "expectedRevision");
    if (!revision || fl_value_get_type(revision) != FL_VALUE_TYPE_INT) {
      RespondStatus(call, 0);
      return true;
    }
    g_idle_add(+[](gpointer data) -> gboolean {
      static_cast<WriteRequest*>(data)->Start();
      return G_SOURCE_REMOVE;
    }, new WriteRequest(state, window, call, fl_value_get_int(revision)));
  }
  return true;
}
