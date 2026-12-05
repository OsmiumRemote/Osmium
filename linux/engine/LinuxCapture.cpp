// LinuxCapture.cpp — Osmium Linux host screen capture implementation (MVP).
//
// D-Bus flow on the real session bus ("self-authorized" unattended capture that
// bypasses the xdg-desktop-portal consent dialog). It mirrors the reference
// implementation that already runs on this machine:
//   the fake-portal backend (Mutter direct-capture helper) acquire_mutter_node()/release_mutter_node()
//
//   org.gnome.Mutter.ScreenCast.CreateSession({})
//   -> Session.RecordMonitor(connector, {"cursor-mode": u=2 /* metadata */})
//   -> subscribe Stream.PipeWireStreamAdded      (signal carries the PipeWire node id)
//   -> Session.Start()
//   -> Stream.Start()        (only the session creator may call this; this Mutter
//                             auto-starts the stream inside Session.Start(), so
//                             the "already started" error is SUCCESS, not failure)
//   -> registry lookup -> object.serial, pw_stream consumer on that node
//     -> CPU BGRA frames
//
// The Mutter ScreenCast node is announced with object.register=false, so a raw
// node-id pw_stream_connect can race the registry and fail with
// "no target node available". Following the CrossDesk-validated pattern
// (crossdesk-src/.../screen_capturer_wayland_pipewire.cpp, PipeWireTargetLookupState),
// the node is resolved through the PipeWire registry to its stable
// object.serial and the stream targets that; a pw_core_sync done barrier proves
// the registry has settled before the decision (raw node id is the fallback).
//
// Semantics verified on the target machine:
//   * Session exposes Stop() only (no Close): Stop() is the cleanup call.
//   * Node states: idle = not started, suspended = waiting for a consumer,
//     running = producing frames.
//   * Mutter produces the monitor's real output mode; the Start(w,h,fps) request
//     is only a negotiation hint, so width()/height() are updated from the
//     negotiated format once frames arrive.
//   * Production is damage-driven: real frames are pushed when screen CONTENT
//     changes (attach, repaints, clock tick, window moves). Cursor motion under
//     cursor-mode=2 only delivers placeholder buffers (chunk->size=0, no pixel
//     content, SPA_CHUNK_FLAG_CORRUPTED set) which are skipped — chunk->size is
//     the content gate. On a fully idle desktop expect (almost) no frames; the
//     caller gets them whenever the screen actually updates.
//
// Threading model — single-threaded call convention:
//   All LinuxCapture methods (Init/Start/CaptureNextFrame/Stop/Shutdown) must be
//   called from one and the same thread. Every pw_stream callback runs inside the
//   pw_loop_iterate() pump performed by CaptureNextFrame() on that same thread,
//   so this file contains no locks. CapturedFrame.data points into an internal
//   buffer that stays valid only until the next CaptureNextFrame() call: hand the
//   frame to the encoder before requesting the next one.
//
// Known limitations (MVP):
//   * CPU copy path only — see the TODO(stage-2) at the DmaBuf handling below.
//   * Mode changes simply update width()/height() and reallocate the buffer.

#include "LinuxCapture.h"

// Build note: D-Bus headers come from the pkg-config package named "dbus-1"
// (Ubuntu ships dbus-1.pc, there is no "libdbus-1" module):
//   g++ -fsyntax-only -std=c++20 $(pkg-config --cflags libpipewire-0.3 dbus-1) LinuxCapture.cpp
#include <dbus/dbus.h>
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/video/raw.h>
#include <spa/pod/builder.h>

#include <sys/mman.h>
#include <time.h>

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace osmium {
namespace linux_host {

namespace {

// ---- logging / time -------------------------------------------------------

constexpr const char* kLogPrefix = "[LinuxCapture] ";

#ifdef __GNUC__
__attribute__((format(printf, 1, 2)))
#endif
void Log(const char* fmt, ...) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm_buf;
    localtime_r(&ts.tv_sec, &tm_buf);
    fprintf(stderr, "%02d:%02d:%02d.%03d %s", tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec,
            static_cast<int>(ts.tv_nsec / 1000000), kLogPrefix);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

// Monotonic clock in microseconds (CapturedFrame.pts_us domain).
int64_t MonotonicUs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000 + static_cast<int64_t>(ts.tv_nsec / 1000);
}

void SleepMs(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = static_cast<long>(ms % 1000) * 1000000L;
    nanosleep(&ts, nullptr);
}

bool ContainsNoCase(const char* haystack, const char* needle) {
    if (haystack == nullptr || needle == nullptr) return false;
    const size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower(static_cast<unsigned char>(p[i])) ==
                   tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

// ---- Mutter D-Bus identities ----------------------------------------------

constexpr const char* kScService = "org.gnome.Mutter.ScreenCast";
constexpr const char* kScRoot = "/org/gnome/Mutter/ScreenCast";
constexpr const char* kScIface = "org.gnome.Mutter.ScreenCast";
constexpr const char* kScSessionIface = "org.gnome.Mutter.ScreenCast.Session";
constexpr const char* kScStreamIface = "org.gnome.Mutter.ScreenCast.Stream";

constexpr const char* kDisplayCfgService = "org.gnome.Mutter.DisplayConfig";
constexpr const char* kDisplayCfgPath = "/org/gnome/Mutter/DisplayConfig";
constexpr const char* kDisplayCfgIface = "org.gnome.Mutter.DisplayConfig";

// Mutter ScreenCast cursor modes: 0=hidden 1=embedded 2=metadata.
// metadata = the cursor is delivered as separate metadata and is NEVER painted
// into the frames (CapturedFrame.cursor_embedded stays false).
constexpr dbus_uint32_t kCursorModeMetadata = 2;

constexpr int kDbusCallTimeoutMs = 5000;
constexpr int kDbusStopTimeoutMs = 3000;
constexpr int kNodeWaitTimeoutMs = 10000;
constexpr int kSerialLookupTimeoutMs = 3000;

// ---- libdbus helpers ------------------------------------------------------

// Blocking D-Bus call with logging. Takes ownership of `msg`.
DBusMessage* DbusCall(DBusConnection* bus, DBusMessage* msg, const char* what, int timeout_ms) {
    if (msg == nullptr) return nullptr;
    DBusError err;
    dbus_error_init(&err);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, msg, timeout_ms, &err);
    dbus_message_unref(msg);
    if (reply == nullptr) {
        Log("D-Bus %s failed: %s: %s", what,
            err.name != nullptr ? err.name : "?",
            err.message != nullptr ? err.message : "?");
        dbus_error_free(&err);
    }
    return reply;
}

bool ReplyObjectPath(DBusMessage* reply, const char* what, std::string* out) {
    const char* path = nullptr;
    DBusError err;
    dbus_error_init(&err);
    if (dbus_message_get_args(reply, &err, DBUS_TYPE_OBJECT_PATH, &path,
                              DBUS_TYPE_INVALID) == FALSE ||
        path == nullptr) {
        Log("D-Bus %s: reply carries no object path: %s", what,
            err.message != nullptr ? err.message : "?");
        dbus_error_free(&err);
        return false;
    }
    *out = path;
    return true;
}

// Stream.PipeWireStreamAdded(u node_id) for our stream object?
bool ParseStreamAdded(DBusMessage* msg, const std::string& stream_path, uint32_t* node_out) {
    if (dbus_message_is_signal(msg, kScStreamIface, "PipeWireStreamAdded") == FALSE) return false;
    const char* path = dbus_message_get_path(msg);
    if (path == nullptr || stream_path != path) return false;
    dbus_uint32_t node = 0;
    DBusError err;
    dbus_error_init(&err);
    if (dbus_message_get_args(msg, &err, DBUS_TYPE_UINT32, &node, DBUS_TYPE_INVALID) == FALSE) {
        dbus_error_free(&err);
        return false;
    }
    *node_out = node;
    return true;
}

// Pump the private connection until the node announcement arrives. Blocking
// calls may already have queued it; pop_message drains that queue too. Other
// traffic is dropped (this connection belongs to this module alone).
bool WaitForNode(DBusConnection* bus, const std::string& stream_path,
                 uint32_t* node_out, int timeout_ms) {
    const int64_t deadline = MonotonicUs() + static_cast<int64_t>(timeout_ms) * 1000;
    for (;;) {
        while (DBusMessage* msg = dbus_connection_pop_message(bus)) {
            const bool hit = ParseStreamAdded(msg, stream_path, node_out);
            dbus_message_unref(msg);
            if (hit) return true;
        }
        const int64_t remain_us = deadline - MonotonicUs();
        if (remain_us <= 0) return false;
        const int wait_ms = static_cast<int>(std::min<int64_t>((remain_us + 999) / 1000, 100));
        if (dbus_connection_read_write(bus, wait_ms) == FALSE) {
            Log("session bus disconnected while waiting for the PipeWire node");
            return false;
        }
    }
}

// Pick the connector of the primary monitor through
// org.gnome.Mutter.DisplayConfig.GetCurrentState. Reply signature:
//   (u serial,
//    a((ssss)a(siiddada{sv})a{sv}) monitors,        id(connector,vendor,product,serial), modes, props
//    a(iiduba(ssss)a{sv}) logical_monitors,         x, y, scale, transform, primary, monitors, props
//    a{sv} properties)
bool ResolvePrimaryConnector(DBusConnection* bus, int displayIndex, std::string* out) {
    // displayIndex mirrors Windows HostDisplayIndex: 0 = primary monitor,
    // N>0 = the Nth logical monitor as ordered by Mutter (falls back to primary).
    DBusMessage* msg = dbus_message_new_method_call(kDisplayCfgService, kDisplayCfgPath,
                                                    kDisplayCfgIface, "GetCurrentState");
    DBusMessage* reply = DbusCall(bus, msg, "DisplayConfig.GetCurrentState", kDbusCallTimeoutMs);
    if (reply == nullptr) return false;

    std::string primary_conn;
    std::string first_conn;  // fallback when no logical monitor has primary=true
    std::vector<std::string> ordered;  // logical monitors in Mutter order

    // arg0 = serial, arg1 = monitors, arg2 = logical_monitors.
    DBusMessageIter root, lm_arr;
    dbus_message_iter_init(reply, &root);
    for (int i = 0; i < 2 && dbus_message_iter_get_arg_type(&root) != DBUS_TYPE_INVALID; ++i) {
        dbus_message_iter_next(&root);
    }
    if (dbus_message_iter_get_arg_type(&root) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&root, &lm_arr);
        while (dbus_message_iter_get_arg_type(&lm_arr) == DBUS_TYPE_STRUCT) {
            DBusMessageIter lm, mons, ident;
            dbus_message_iter_recurse(&lm_arr, &lm);
            for (int f = 0; f < 4; ++f) {  // x(i) y(i) scale(d) transform(u)
                if (dbus_message_iter_get_arg_type(&lm) == DBUS_TYPE_INVALID) break;
                dbus_message_iter_next(&lm);
            }
            dbus_bool_t primary = FALSE;
            if (dbus_message_iter_get_arg_type(&lm) == DBUS_TYPE_BOOLEAN) {
                dbus_message_iter_get_basic(&lm, &primary);
            }
            if (dbus_message_iter_get_arg_type(&lm) != DBUS_TYPE_INVALID) {
                dbus_message_iter_next(&lm);  // -> monitors a(ssss)
            }
            std::string connector;
            if (dbus_message_iter_get_arg_type(&lm) == DBUS_TYPE_ARRAY) {
                dbus_message_iter_recurse(&lm, &mons);
                if (dbus_message_iter_get_arg_type(&mons) == DBUS_TYPE_STRUCT) {
                    dbus_message_iter_recurse(&mons, &ident);
                    const char* s = nullptr;
                    if (dbus_message_iter_get_arg_type(&ident) == DBUS_TYPE_STRING) {
                        dbus_message_iter_get_basic(&ident, &s);
                        if (s != nullptr) connector = s;
                    }
                }
            }
            if (!connector.empty()) {
                ordered.push_back(connector);
                if (first_conn.empty()) first_conn = connector;
                if (primary != FALSE) {
                    primary_conn = connector;
                    if (displayIndex <= 0) break;  // legacy: stop at primary
                }
            }
            dbus_message_iter_next(&lm_arr);
        }
    }

    // Last resort: first entry of the monitors array (arg1).
    if (primary_conn.empty() && first_conn.empty()) {
        dbus_message_iter_init(reply, &root);
        if (dbus_message_iter_get_arg_type(&root) != DBUS_TYPE_INVALID) {
            dbus_message_iter_next(&root);
        }
        if (dbus_message_iter_get_arg_type(&root) == DBUS_TYPE_ARRAY) {
            DBusMessageIter mons, ident, id0;
            dbus_message_iter_recurse(&root, &mons);
            if (dbus_message_iter_get_arg_type(&mons) == DBUS_TYPE_STRUCT) {
                dbus_message_iter_recurse(&mons, &ident);  // identification (ssss)
                if (dbus_message_iter_get_arg_type(&ident) == DBUS_TYPE_STRUCT) {
                    dbus_message_iter_recurse(&ident, &id0);
                    const char* s = nullptr;
                    if (dbus_message_iter_get_arg_type(&id0) == DBUS_TYPE_STRING) {
                        dbus_message_iter_get_basic(&id0, &s);
                        if (s != nullptr) first_conn = s;
                    }
                }
            }
        }
    }

    dbus_message_unref(reply);
    // Explicit index wins when it names a known logical monitor; otherwise fall
    // back to primary, then to the first monitor.
    if (displayIndex > 0 && static_cast<size_t>(displayIndex) < ordered.size()) {
        *out = ordered[displayIndex];
        return true;
    }
    if (!primary_conn.empty()) {
        *out = primary_conn;
        return true;
    }
    if (!first_conn.empty()) {
        *out = first_conn;
        return true;
    }
    return false;
}

// Full Mutter ScreenCast direct-capture setup (the acquire_mutter_node() truth
// flow). On success fills the session/stream object paths and the PipeWire node.
bool AcquireMutterNode(DBusConnection* bus, const std::string& connector,
                       std::string* session_path, std::string* stream_path,
                       uint32_t* node_id) {
    // 1. CreateSession({}) -> session object path.
    DBusMessage* msg = dbus_message_new_method_call(kScService, kScRoot, kScIface, "CreateSession");
    if (msg == nullptr) return false;
    DBusMessageIter it, dict;
    dbus_message_iter_init_append(msg, &it);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);  // empty a{sv} options
    dbus_message_iter_close_container(&it, &dict);
    DBusMessage* reply = DbusCall(bus, msg, "ScreenCast.CreateSession", kDbusCallTimeoutMs);
    if (reply == nullptr) return false;
    const bool got_session = ReplyObjectPath(reply, "ScreenCast.CreateSession", session_path);
    dbus_message_unref(reply);
    if (!got_session) return false;

    // 2. RecordMonitor(connector, {"cursor-mode": u=2}) -> stream object path.
    msg = dbus_message_new_method_call(kScService, session_path->c_str(),
                                       kScSessionIface, "RecordMonitor");
    if (msg == nullptr) return false;
    dbus_message_iter_init_append(msg, &it);
    const char* connector_c = connector.c_str();
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &connector_c);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
    {
        DBusMessageIter entry, variant;
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        const char* key = "cursor-mode";
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "u", &variant);
        dbus_uint32_t cursor_mode = kCursorModeMetadata;
        dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT32, &cursor_mode);
        dbus_message_iter_close_container(&entry, &variant);
        dbus_message_iter_close_container(&dict, &entry);
    }
    dbus_message_iter_close_container(&it, &dict);
    reply = DbusCall(bus, msg, "Session.RecordMonitor", kDbusCallTimeoutMs);
    if (reply == nullptr) return false;
    const bool got_stream = ReplyObjectPath(reply, "Session.RecordMonitor", stream_path);
    dbus_message_unref(reply);
    if (!got_stream) return false;

    // 3. Subscribe the node-id signal BEFORE Start() so nothing can be missed.
    char match_rule[512];
    snprintf(match_rule, sizeof(match_rule),
             "type='signal',sender='%s',interface='%s',member='PipeWireStreamAdded',path='%s'",
             kScService, kScStreamIface, stream_path->c_str());
    DBusError err;
    dbus_error_init(&err);
    dbus_bus_add_match(bus, match_rule, &err);
    if (dbus_error_is_set(&err) != FALSE) {
        Log("PipeWireStreamAdded match failed: %s",
            err.message != nullptr ? err.message : "?");
        dbus_error_free(&err);
        return false;
    }

    // 4. Session.Start(). Errors are logged but non-fatal (the reference swallows
    //    them; Stream.Start() below is what really gates the flow).
    msg = dbus_message_new_method_call(kScService, session_path->c_str(),
                                       kScSessionIface, "Start");
    reply = DbusCall(bus, msg, "Session.Start", kDbusCallTimeoutMs);
    if (reply != nullptr) dbus_message_unref(reply);

    // 5. Stream.Start() — only the session creator (this process) has the right
    //    to call it; an external gdbus would get Access denied. Without it the
    //    node stays idle and produces no frames. This Mutter auto-starts the
    //    stream inside Session.Start(), so the expected outcome here is the
    //    "already started" error == SUCCESS; other errors get one retry.
    bool stream_ok = false;
    for (int attempt = 1; attempt <= 2 && !stream_ok; ++attempt) {
        DBusError call_err;
        dbus_error_init(&call_err);
        msg = dbus_message_new_method_call(kScService, stream_path->c_str(),
                                           kScStreamIface, "Start");
        reply = nullptr;
        if (msg != nullptr) {
            reply = dbus_connection_send_with_reply_and_block(bus, msg,
                                                              kDbusCallTimeoutMs, &call_err);
            dbus_message_unref(msg);
        }
        if (reply != nullptr) {
            dbus_message_unref(reply);
            stream_ok = true;
        } else if (ContainsNoCase(call_err.message, "already started") ||
                   ContainsNoCase(call_err.name, "alreadystarted")) {
            stream_ok = true;  // stream already producing frames
        } else {
            Log("Stream.Start attempt %d failed: %s: %s", attempt,
                call_err.name != nullptr ? call_err.name : "?",
                call_err.message != nullptr ? call_err.message : "?");
            if (attempt == 1) SleepMs(500);
        }
        dbus_error_free(&call_err);
    }
    if (!stream_ok) {
        dbus_bus_remove_match(bus, match_rule, nullptr);
        return false;
    }

    // 6. Wait for the PipeWire node announcement (one node per monitor stream).
    const bool got_node = WaitForNode(bus, *stream_path, node_id, kNodeWaitTimeoutMs);
    dbus_bus_remove_match(bus, match_rule, nullptr);
    if (!got_node) {
        Log("no PipeWireStreamAdded node within %d ms", kNodeWaitTimeoutMs);
        return false;
    }
    Log("Mutter direct capture ready: connector=%s node=%u session=%s stream=%s",
        connector.c_str(), *node_id, session_path->c_str(), stream_path->c_str());
    return true;
}

// Cleanup: Session.Stop() releases the stream resources. Mutter exposes no
// Close() on the session — Stop() is the cleanup method.
void ReleaseMutterNode(DBusConnection* bus, const std::string& session_path) {
    if (bus == nullptr || session_path.empty()) return;
    DBusMessage* msg = dbus_message_new_method_call(kScService, session_path.c_str(),
                                                    kScSessionIface, "Stop");
    DBusMessage* reply = DbusCall(bus, msg, "Session.Stop", kDbusStopTimeoutMs);
    if (reply != nullptr) dbus_message_unref(reply);
}

// ---- PipeWire target lookup (registry -> object.serial) -------------------

struct TargetLookupState {
    uint32_t target_node_id = 0;
    int sync_seq = -1;
    bool done = false;
    bool found = false;
    bool removed = false;
    std::string object_serial;
};

// Resolve the announced node to its stable object.serial via the PipeWire
// registry (CrossDesk LookupPipeWireTargetObjectSerial pattern, adapted to the
// single-threaded pw_loop pump). The Mutter ScreenCast node is registered with
// object.register=false: connecting by raw node id races the registry and can
// fail with "no target node available", while object.serial addresses the node
// regardless of id recycling. The pw_core_sync() done barrier guarantees the
// registry dump is complete before we decide. Returns "" when not resolvable.
std::string LookupTargetObjectSerial(pw_core* core, pw_loop* loop, uint32_t node_id,
                                     int timeout_ms) {
    if (core == nullptr || loop == nullptr || node_id == 0) return "";

    TargetLookupState state;
    state.target_node_id = node_id;

    pw_registry* registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
    if (registry == nullptr) return "";

    spa_hook registry_listener{};
    spa_hook core_listener{};

    pw_registry_events registry_events{};
    registry_events.version = PW_VERSION_REGISTRY_EVENTS;
    registry_events.global = [](void* userdata, uint32_t id, uint32_t permissions,
                                const char* type, uint32_t version,
                                const struct spa_dict* props) {
        (void)permissions;
        (void)version;
        auto* s = static_cast<TargetLookupState*>(userdata);
        if (s == nullptr || props == nullptr || id != s->target_node_id || type == nullptr) {
            return;
        }
        if (strcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;
        // PW_KEY_OBJECT_SERIAL first, then the lowercase literal spelling
        // (both key spellings occur; CrossDesk checks both).
        const char* serial = spa_dict_lookup(props, PW_KEY_OBJECT_SERIAL);
        if (serial == nullptr || serial[0] == '\0') {
            serial = spa_dict_lookup(props, "object.serial");
        }
        if (serial == nullptr || serial[0] == '\0') return;
        s->object_serial = serial;
        s->found = true;
    };
    registry_events.global_remove = [](void* userdata, uint32_t id) {
        auto* s = static_cast<TargetLookupState*>(userdata);
        if (s != nullptr && id == s->target_node_id) s->removed = true;
    };

    pw_core_events core_events{};
    core_events.version = PW_VERSION_CORE_EVENTS;
    core_events.done = [](void* userdata, uint32_t id, int seq) {
        auto* s = static_cast<TargetLookupState*>(userdata);
        if (s == nullptr || id != PW_ID_CORE || seq != s->sync_seq) return;
        s->done = true;
    };
    core_events.error = [](void* userdata, uint32_t id, int seq, int res,
                           const char* message) {
        (void)id;
        (void)seq;
        (void)res;
        auto* s = static_cast<TargetLookupState*>(userdata);
        if (s == nullptr) return;
        Log("registry lookup core error: %s", message != nullptr ? message : "unknown");
        s->done = true;
    };

    pw_registry_add_listener(registry, &registry_listener, &registry_events, &state);
    pw_core_add_listener(core, &core_listener, &core_events, &state);
    state.sync_seq = pw_core_sync(core, PW_ID_CORE, 0);

    // Pump until the sync barrier (core done for our sync round) proves the
    // registry dump completed, or until the deadline.
    const int64_t deadline = MonotonicUs() + static_cast<int64_t>(timeout_ms) * 1000;
    while (!state.done) {
        const int64_t remain_us = deadline - MonotonicUs();
        if (remain_us <= 0) {
            Log("registry lookup timed out after %d ms", timeout_ms);
            break;
        }
        const int wait_ms = static_cast<int>(std::min<int64_t>((remain_us + 999) / 1000, 100));
        const int n = pw_loop_iterate(loop, wait_ms);
        if (n < 0) {
            Log("pw_loop_iterate failed during registry lookup: %d", n);
            break;
        }
    }

    spa_hook_remove(&registry_listener);
    spa_hook_remove(&core_listener);
    pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
    if (!state.found && state.removed) {
        Log("target node %u left the registry during lookup", node_id);
    }
    return state.found ? state.object_serial : "";
}

}  // namespace

// Implementation detail (pimpl) plus the pw_stream callbacks. The callbacks are
// static members so they may name this private nested type; their bodies run on
// the CaptureNextFrame() thread (single-threaded convention, see file header).
struct LinuxCapture::Impl {
    // --- Mutter ScreenCast session (D-Bus) ---
    DBusConnection* bus = nullptr;  // private session-bus connection
    std::string connector;          // resolved monitor connector, e.g. "HDMI-4"
    std::string session_path;       // org.gnome.Mutter.ScreenCast.Session
    std::string stream_path;        // org.gnome.Mutter.ScreenCast.Stream
    uint32_t node_id = 0;           // PipeWire node from Stream.PipeWireStreamAdded

    // --- PipeWire consumer ---
    pw_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    pw_stream* stream = nullptr;
    spa_hook stream_hook{};
    bool stream_error = false;

    // Negotiated output: Mutter's real monitor mode (see OnParamChanged).
    int neg_w = 0;
    int neg_h = 0;

    // Latest frame storage: linear BGRA8 rows, tightly packed (stride = neg_w*4).
    std::vector<uint8_t> frame;
    int frame_stride = 0;
    int64_t frame_pts_us = 0;
    bool frame_ready = false;

    // Diagnostics: buffer accounting for capture-timeout triage.
    uint64_t buffers_seen = 0;
    uint64_t frames_seen = 0;
    uint64_t drop_logs = 0;  // throttles per-frame drop logging
    static const struct pw_stream_events* Events() {
        static const struct pw_stream_events kEvents = {
            .version = PW_VERSION_STREAM_EVENTS,
            .state_changed = &Impl::OnStateChanged,
            .param_changed = &Impl::OnParamChanged,
            .process = &Impl::OnProcess,
        };
        return &kEvents;
    }

    // SPA_PARAM_Format arrived: the format Mutter will actually deliver.
    static void OnParamChanged(void* data, uint32_t id, const struct spa_pod* param) {
        auto* self = static_cast<Impl*>(data);
        if (param == nullptr || id != SPA_PARAM_Format) return;
        struct spa_video_info_raw raw;
        memset(&raw, 0, sizeof(raw));
        if (spa_format_video_raw_parse(param, &raw) < 0) return;
        if (raw.format != SPA_VIDEO_FORMAT_BGRA && raw.format != SPA_VIDEO_FORMAT_BGRx) {
            Log("negotiated unsupported pixel format %u (want BGRA/BGRx)",
                static_cast<unsigned>(raw.format));
            return;
        }
        // The real monitor mode wins over the Start() request.
        self->neg_w = static_cast<int>(raw.size.width);
        self->neg_h = static_cast<int>(raw.size.height);
        self->frame.clear();
        self->frame_ready = false;
        Log("negotiated %dx%d @%u/%u %s", self->neg_w, self->neg_h,
            raw.framerate.num, raw.framerate.denom,
            raw.format == SPA_VIDEO_FORMAT_BGRA ? "BGRA" : "BGRx");
    }

    static void OnStateChanged(void* data, enum pw_stream_state old_state,
                               enum pw_stream_state state, const char* error) {
        auto* self = static_cast<Impl*>(data);
        if (state == PW_STREAM_STATE_ERROR) {
            self->stream_error = true;
            Log("pw_stream error: %s", error != nullptr ? error : "(no detail)");
            return;
        }
        Log("pw_stream %s -> %s", pw_stream_state_as_string(old_state),
            pw_stream_state_as_string(state));
    }

    // A capture buffer arrived. Mutter's compositor is damage-driven: real
    // frames are pushed when screen CONTENT changes (attach, repaints), while
    // cursor motion in metadata mode delivers placeholder buffers (no pixels).
    // Copy real frames out and recycle buffers immediately.
    static void OnProcess(void* data) {
        auto* self = static_cast<Impl*>(data);
        struct pw_buffer* b = pw_stream_dequeue_buffer(self->stream);
        if (b == nullptr) return;
        struct spa_buffer* buf = b->buffer;
        ++self->buffers_seen;
        if (buf == nullptr || buf->n_datas == 0) {
            DropLog(self, "buffer carries no data plane");
        } else if (self->neg_w <= 0 || self->neg_h <= 0) {
            DropLog(self, "buffer before format negotiation");
        } else {
            CopyFrame(self, &buf->datas[0]);
        }
        pw_stream_queue_buffer(self->stream, b);
    }

    // First few drops are always logged, then one per 120 to stay useful at
    // frame rates without flooding stderr.
    static void DropLog(Impl* self, const char* why) {
        const uint64_t n = ++self->drop_logs;
        if (n <= 8 || (n % 120) == 0) {
            Log("frame dropped (%s) drop_count=%llu", why,
                static_cast<unsigned long long>(n));
        }
    }

    // CPU copy of one dequeued spa buffer into the linear BGRA storage. Row
    // strides larger than width*4 (alignment padding) are handled row by row.
    // SPA_DATA_MemPtr / SPA_DATA_MemFd arrive pre-mapped (PW_STREAM_FLAG_MAP_BUFFERS);
    // SPA_DATA_DmaBuf usually does not, so mmap it here as a fallback.
    // TODO(stage-2): dmabuf -> CUDA zero-copy (hand the fd to the encoder and
    // skip this copy entirely).
    static void CopyFrame(Impl* self, const struct spa_data* d) {
        if (d == nullptr || d->chunk == nullptr) {
            DropLog(self, "spa_data/chunk missing");
            return;
        }
        const struct spa_chunk* chunk = d->chunk;
        // Mutter's cursor-mode=2 stream interleaves real frames with
        // cursor-metadata placeholder buffers: those carry chunk->size=0 and
        // SPA_CHUNK_FLAG_CORRUPTED and no frame content (pixels read back as
        // zeros). Real frames always have chunk->size == full frame, so size is
        // the content gate (CrossDesk uses exactly this check); the flags are
        // redundant and deliberately not consulted.
        if (chunk->size == 0) {
            DropLog(self, "placeholder buffer (no frame content)");
            return;
        }

        const int w = self->neg_w;
        const int h = self->neg_h;
        const size_t row_bytes = static_cast<size_t>(w) * 4;  // BGRA8 (BGRx fits the same layout)
        const size_t src_stride =
            (chunk->stride > 0 && static_cast<size_t>(chunk->stride) >= row_bytes)
                ? static_cast<size_t>(chunk->stride)
                : row_bytes;

        // Locate the pixels: producer mapping first, own mmap for fd-backed
        // memory PipeWire left unmapped (DmaBuf).
        const uint8_t* src = static_cast<const uint8_t*>(d->data);
        uint8_t* own_map = nullptr;
        size_t map_size = 0;
        if (src == nullptr && (d->type == SPA_DATA_MemFd || d->type == SPA_DATA_DmaBuf) &&
            d->fd >= 0) {
            map_size = d->maxsize;
            void* p = mmap(nullptr, map_size, PROT_READ, MAP_SHARED, d->fd, d->mapoffset);
            if (p == MAP_FAILED) {
                DropLog(self, d->type == SPA_DATA_DmaBuf ? "dmabuf mmap failed"
                                                        : "memfd mmap failed");
                return;
            }
            own_map = static_cast<uint8_t*>(p);
            src = own_map;
        }
        if (src == nullptr) {
            DropLog(self, "buffer memory not mapped");
            return;
        }

        // chunk->offset is relative to the mapping start (modulo maxsize).
        const size_t avail = d->maxsize;
        const size_t offset = (avail > 0) ? (static_cast<size_t>(chunk->offset) % avail)
                                          : static_cast<size_t>(chunk->offset);
        const size_t need = src_stride * static_cast<size_t>(h - 1) + row_bytes;
        if (avail > 0 && (offset + need) > avail) {
            DropLog(self, "frame exceeds buffer size");
            if (own_map != nullptr) munmap(own_map, map_size);
            return;
        }
        src += offset;

        const size_t dst_stride = row_bytes;
        const size_t total = dst_stride * static_cast<size_t>(h);
        if (self->frame.size() != total) self->frame.resize(total);
        self->frame_stride = static_cast<int>(dst_stride);
        uint8_t* dst = self->frame.data();
        if (src_stride == dst_stride) {
            memcpy(dst, src, total);
        } else {
            for (int y = 0; y < h; ++y) {
                memcpy(dst + static_cast<size_t>(y) * dst_stride,
                       src + static_cast<size_t>(y) * src_stride, row_bytes);
            }
        }
        if (own_map != nullptr) munmap(own_map, map_size);

        self->frame_pts_us = MonotonicUs();
        self->frame_ready = true;  // consumed by CaptureNextFrame()
        ++self->frames_seen;
    }
};

bool LinuxCapture::Init(const char* connector, int displayIndex) {
    if (impl_ != nullptr) {
        Log("Init() called twice; Shutdown() first");
        return false;
    }

    DBusError err;
    dbus_error_init(&err);
    // Private connection: WaitForNode() pops messages by hand and must not steal
    // them from other libdbus users of a shared connection in this process.
    DBusConnection* bus = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (bus == nullptr) {
        Log("cannot reach the session bus: %s: %s",
            err.name != nullptr ? err.name : "?",
            err.message != nullptr ? err.message : "?");
        dbus_error_free(&err);
        return false;
    }
    dbus_error_free(&err);
    dbus_connection_set_exit_on_disconnect(bus, FALSE);

    std::string conn = connector != nullptr ? connector : "";
    if (conn.empty() && !ResolvePrimaryConnector(bus, displayIndex, &conn)) {
        Log("no connector given and DisplayConfig primary lookup failed");
        dbus_connection_close(bus);
        dbus_connection_unref(bus);
        return false;
    }

    auto* impl = new Impl();
    impl->bus = bus;
    impl->connector = conn;

    if (!AcquireMutterNode(bus, impl->connector, &impl->session_path, &impl->stream_path,
                           &impl->node_id)) {
        ReleaseMutterNode(bus, impl->session_path);
        dbus_connection_close(bus);
        dbus_connection_unref(bus);
        delete impl;
        return false;
    }

    impl_ = impl;
    Log("Init ok: connector=%s node=%u", impl->connector.c_str(), impl->node_id);
    return true;
}

bool LinuxCapture::Start(int width, int height, int fps) {
    if (impl_ == nullptr || impl_->node_id == 0) {
        Log("Start() before a successful Init()");
        return false;
    }
    if (impl_->stream != nullptr) {
        Log("Start() called twice");
        return false;
    }
    Impl* impl = impl_;

    pw_init(nullptr, nullptr);  // idempotent; required on older pipewire 0.3

    impl->loop = pw_loop_new(nullptr);
    if (impl->loop == nullptr) {
        Log("pw_loop_new failed");
        return false;
    }
    impl->context = pw_context_new(impl->loop, nullptr, 0);
    if (impl->context == nullptr) {
        Log("pw_context_new failed");
        Stop();
        return false;
    }
    impl->core = pw_context_connect(impl->context, nullptr, 0);
    if (impl->core == nullptr) {
        Log("cannot connect to the PipeWire daemon");
        Stop();
        return false;
    }

    // Consumer side. The Mutter ScreenCast node carries object.register=false,
    // so a raw node-id connect races the registry and fails with "no target node
    // available": resolve the node to its stable object.serial first and target
    // that (CrossDesk kTargetObject mode). Fallback = direct node id.
    const std::string target_serial = LookupTargetObjectSerial(
        impl->core, impl->loop, impl->node_id, kSerialLookupTimeoutMs);

    struct pw_properties* props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Video",
        PW_KEY_MEDIA_CATEGORY, "Capture",
        PW_KEY_MEDIA_ROLE, "Screen",
        nullptr);
    if (props == nullptr) {
        Log("pw_properties_new failed");
        Stop();
        return false;
    }
    uint32_t target_id = PW_ID_ANY;
    if (!target_serial.empty()) {
        pw_properties_set(props, PW_KEY_TARGET_OBJECT, target_serial.c_str());
        Log("node %u resolved to object.serial %s", impl->node_id, target_serial.c_str());
    } else {
        Log("object.serial lookup failed for node %u, "
            "falling back to direct node-id connect", impl->node_id);
        target_id = impl->node_id;
    }
    impl->stream = pw_stream_new(impl->core, "osmium-capture", props);  // owns props
    if (impl->stream == nullptr) {
        Log("pw_stream_new failed");
        Stop();
        return false;
    }
    pw_stream_add_listener(impl->stream, &impl->stream_hook, Impl::Events(), impl);

    // Format negotiation: BGRA preferred / BGRx accepted (both are 32bpp BGRA
    // byte layout for downstream). Size and rate must be
    // CHOICE_RANGE (continuous, CrossDesk add_format_param pattern) — a
    // CHOICE_ENUM offers exactly three discrete values and the monitor's real
    // mode would fall outside the intersection ("no more input formats").
    // Mutter produces the monitor's real mode; width()/height() are corrected
    // once the format lands.
    const uint32_t want_w = static_cast<uint32_t>(width > 0 ? width : 1920);
    const uint32_t want_h = static_cast<uint32_t>(height > 0 ? height : 1080);
    const uint32_t want_fps = static_cast<uint32_t>(fps > 0 ? fps : 30);
    const struct spa_rectangle size_def = {want_w, want_h};
    const struct spa_rectangle size_min = {1, 1};
    const struct spa_rectangle size_max = {16384, 16384};
    const struct spa_fraction rate_def = {want_fps, 1};
    const struct spa_fraction rate_min = {0, 1};
    const struct spa_fraction rate_max = {0x7fffffff, 1};

    uint8_t pod_buf[1024];
    struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(pod_buf, sizeof(pod_buf));
    const struct spa_pod* params[1];
    params[0] = reinterpret_cast<const struct spa_pod*>(spa_pod_builder_add_object(
        &builder,
        SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
        SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format,
        SPA_POD_CHOICE_ENUM_Id(3, SPA_VIDEO_FORMAT_BGRA,
                               SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_BGRx),
        SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&size_def, &size_min, &size_max),
        SPA_FORMAT_VIDEO_maxFramerate, SPA_POD_CHOICE_RANGE_Fraction(&rate_def, &rate_min, &rate_max)));

    const enum pw_stream_flags flags = static_cast<enum pw_stream_flags>(
        PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS);
    if (pw_stream_connect(impl->stream, PW_DIRECTION_INPUT, target_id, flags, params, 1) < 0) {
        Log("pw_stream_connect failed");
        Stop();
        return false;
    }

    width_ = static_cast<int>(want_w);
    height_ = static_cast<int>(want_h);
    Log("pw_stream connecting: node=%u target_id=%u serial=%s (requested %dx%d @%d fps)",
        impl->node_id, target_id,
        target_serial.empty() ? "none" : target_serial.c_str(), width, height, fps);
    return true;
}

bool LinuxCapture::CaptureNextFrame(CapturedFrame* out, int timeout_ms) {
    if (out == nullptr || impl_ == nullptr || impl_->stream == nullptr) return false;
    Impl* impl = impl_;

    const int64_t deadline = MonotonicUs() + static_cast<int64_t>(std::max(timeout_ms, 0)) * 1000;
    while (!impl->frame_ready) {
        if (impl->stream_error) return false;
        const int64_t remain_us = deadline - MonotonicUs();
        if (remain_us <= 0) {
            // Timeout is normal (not fatal) but the counters make starvation
            // visible: buffers_seen flat = producer idle; frames_seen flat with
            // drop_count up = consumer-side drops.
            Log("CaptureNextFrame timeout (buffers_seen=%llu frames_seen=%llu drop_count=%llu)",
                static_cast<unsigned long long>(impl->buffers_seen),
                static_cast<unsigned long long>(impl->frames_seen),
                static_cast<unsigned long long>(impl->drop_logs));
            return false;
        }
        const int wait_ms = static_cast<int>(std::min<int64_t>((remain_us + 999) / 1000, 100));
        // Pump PipeWire events (state changes, format negotiation, frame copies)
        // on this thread; blocks at most wait_ms per round.
        const int n = pw_loop_iterate(impl->loop, wait_ms);
        if (n < 0) {
            Log("pw_loop_iterate failed: %d", n);
            return false;
        }
    }
    impl->frame_ready = false;

    // The real monitor mode wins over the Start() request.
    if (impl->neg_w > 0) width_ = impl->neg_w;
    if (impl->neg_h > 0) height_ = impl->neg_h;

    out->data = impl->frame.data();  // valid until the next CaptureNextFrame()
    out->width = width_;
    out->height = height_;
    out->stride = impl->frame_stride;
    out->pts_us = impl->frame_pts_us;
    out->cursor_embedded = false;  // cursor-mode=2 (metadata): never inside the frame
    return true;
}

void LinuxCapture::Stop() {
    if (impl_ == nullptr) return;
    Impl* impl = impl_;
    impl->frame_ready = false;
    // Consumer teardown only; the Mutter session/node stay up until Shutdown().
    if (impl->stream != nullptr) {
        pw_stream_destroy(impl->stream);
        impl->stream = nullptr;
    }
    memset(&impl->stream_hook, 0, sizeof(impl->stream_hook));
    if (impl->core != nullptr) {
        pw_core_disconnect(impl->core);
        impl->core = nullptr;
    }
    if (impl->context != nullptr) {
        pw_context_destroy(impl->context);
        impl->context = nullptr;
    }
    if (impl->loop != nullptr) {
        pw_loop_destroy(impl->loop);
        impl->loop = nullptr;
    }
    impl->stream_error = false;
    impl->neg_w = 0;
    impl->neg_h = 0;
    impl->frame.clear();
    impl->frame_stride = 0;
}

void LinuxCapture::Shutdown() {
    if (impl_ == nullptr) return;
    Stop();  // consumer side (idempotent)
    Impl* impl = impl_;
    impl_ = nullptr;
    ReleaseMutterNode(impl->bus, impl->session_path);
    if (impl->bus != nullptr) {
        dbus_connection_close(impl->bus);
        dbus_connection_unref(impl->bus);
        impl->bus = nullptr;
    }
    delete impl;
    width_ = 0;
    height_ = 0;
}

}  // namespace linux_host
}  // namespace osmium
