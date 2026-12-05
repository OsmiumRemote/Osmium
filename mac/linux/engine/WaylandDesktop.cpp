#include "WaylandCapture.h"

#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <libei.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string_view>
#include <utility>

namespace osmium::linux_desktop {
namespace {
constexpr char kPortal[] = "org.freedesktop.portal.Desktop";
constexpr char kPortalPath[] = "/org/freedesktop/portal/desktop";
constexpr char kRemoteDesktop[] = "org.freedesktop.portal.RemoteDesktop";
constexpr char kScreenCast[] = "org.freedesktop.portal.ScreenCast";
constexpr char kPortalSession[] = "org.freedesktop.portal.Session";
constexpr guint32 kPointerAndKeyboard = 3;
constexpr std::array<uint32_t, 5> kButtons{BTN_LEFT, BTN_MIDDLE, BTN_RIGHT, BTN_SIDE, BTN_EXTRA};

uint32_t EvdevKey(uint16_t vk, uint16_t scan, bool extended) {
    if (vk == 0x13) return KEY_PAUSE;
    if (vk == 0x2c) return KEY_SYSRQ;
    if (extended || (scan & 0xff00) == 0xe000) {
        switch (scan & 0xff) {
        case 0x1c: return KEY_KPENTER;
        case 0x1d: return KEY_RIGHTCTRL;
        case 0x35: return KEY_KPSLASH;
        case 0x38: return KEY_RIGHTALT;
        case 0x47: return KEY_HOME;
        case 0x48: return KEY_UP;
        case 0x49: return KEY_PAGEUP;
        case 0x4b: return KEY_LEFT;
        case 0x4d: return KEY_RIGHT;
        case 0x4f: return KEY_END;
        case 0x50: return KEY_DOWN;
        case 0x51: return KEY_PAGEDOWN;
        case 0x52: return KEY_INSERT;
        case 0x53: return KEY_DELETE;
        case 0x5b: return KEY_LEFTMETA;
        case 0x5c: return KEY_RIGHTMETA;
        case 0x5d: return KEY_COMPOSE;
        default: break;
        }
    } else if (scan > 0 && scan <= KEY_F12) {
        // Linux evdev keycodes follow the PC set 1 scancodes for these keys.
        return scan;
    }
    constexpr std::array<uint32_t, 26> letters{KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F,
        KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q,
        KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
    if (vk >= 'A' && vk <= 'Z') return letters[vk - 'A'];
    if (vk >= '1' && vk <= '9') return KEY_1 + vk - '1';
    if (vk >= 0x70 && vk <= 0x79) return KEY_F1 + vk - 0x70;
    if (vk >= 0x7a && vk <= 0x7b) return KEY_F11 + vk - 0x7a;
    if (vk >= 0x7c && vk <= 0x87) return KEY_F13 + vk - 0x7c;
    switch (vk) {
    case '0': return KEY_0;
    case 0x08: return KEY_BACKSPACE;
    case 0x09: return KEY_TAB;
    case 0x0d: return extended ? KEY_KPENTER : KEY_ENTER;
    case 0x10: case 0xa0: return KEY_LEFTSHIFT;
    case 0xa1: return KEY_RIGHTSHIFT;
    case 0x11: return extended ? KEY_RIGHTCTRL : KEY_LEFTCTRL;
    case 0xa2: return KEY_LEFTCTRL;
    case 0xa3: return KEY_RIGHTCTRL;
    case 0x12: return extended ? KEY_RIGHTALT : KEY_LEFTALT;
    case 0xa4: return KEY_LEFTALT;
    case 0xa5: return KEY_RIGHTALT;
    case 0x14: return KEY_CAPSLOCK;
    case 0x1b: return KEY_ESC;
    case 0x20: return KEY_SPACE;
    case 0x21: return KEY_PAGEUP;
    case 0x22: return KEY_PAGEDOWN;
    case 0x23: return KEY_END;
    case 0x24: return KEY_HOME;
    case 0x25: return KEY_LEFT;
    case 0x26: return KEY_UP;
    case 0x27: return KEY_RIGHT;
    case 0x28: return KEY_DOWN;
    case 0x2d: return KEY_INSERT;
    case 0x2e: return KEY_DELETE;
    case 0x5b: return KEY_LEFTMETA;
    case 0x5c: return KEY_RIGHTMETA;
    case 0x5d: return KEY_COMPOSE;
    case 0x90: return KEY_NUMLOCK;
    case 0x91: return KEY_SCROLLLOCK;
    case 0xba: return KEY_SEMICOLON;
    case 0xbb: return KEY_EQUAL;
    case 0xbc: return KEY_COMMA;
    case 0xbd: return KEY_MINUS;
    case 0xbe: return KEY_DOT;
    case 0xbf: return KEY_SLASH;
    case 0xc0: return KEY_GRAVE;
    case 0xdb: return KEY_LEFTBRACE;
    case 0xdc: return KEY_BACKSLASH;
    case 0xdd: return KEY_RIGHTBRACE;
    case 0xde: return KEY_APOSTROPHE;
    case 0xe2: return KEY_102ND;
    default: return 0;
    }
}

class EisInput {
public:
    ~EisInput() {
        for (auto* device : devices_) ei_device_unref(device);
        if (context_) ei_unref(context_);
    }

    bool Open(int fd) {
        if (fd < 0) return false;
        context_ = ei_new_sender(nullptr);
        if (!context_) {
            close(fd);
            return false;
        }
        ei_configure_name(context_, "Osmium");
        return ei_setup_backend_fd(context_, fd) == 0;
    }

    bool WaitForDevices() {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        std::lock_guard lock(mutex_);
        do {
            Dispatch();
            if (Device(EI_DEVICE_CAP_KEYBOARD) && Device(EI_DEVICE_CAP_POINTER_ABSOLUTE) &&
                Device(EI_DEVICE_CAP_BUTTON)) return true;
            if (disconnected_) break;
            pollfd fd{ei_get_fd(context_), POLLIN, 0};
            poll(&fd, 1, 20);
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    }

    bool Connected() const { return !disconnected_.load(); }

    void Move(const PortalMonitor& monitor, bool absolute, double x, double y, bool singleMonitor) {
        std::lock_guard lock(mutex_);
        Dispatch();
        if (!absolute) {
            if (auto* device = Device(EI_DEVICE_CAP_POINTER)) {
                ei_device_pointer_motion(device, x, y);
                Frame(device);
            }
            return;
        }
        ei_device* matchedDevice = nullptr;
        ei_region* matchedRegion = nullptr;
        for (auto* device : devices_) {
            if (!ei_device_has_capability(device, EI_DEVICE_CAP_POINTER_ABSOLUTE)) continue;
            for (size_t i = 0; auto* region = ei_device_get_region(device, i); ++i) {
                const char* mappingId = ei_region_get_mapping_id(region);
                if (mappingId && !monitor.mappingId.empty() && monitor.mappingId == mappingId) {
                    AbsoluteMove(device, region, x, y);
                    return;
                }
                const auto& logical = monitor.logical;
                if (logical.width > 0 && logical.height > 0 && (!mappingId || monitor.mappingId.empty()) &&
                    ei_device_get_region_at(device, logical.x + logical.width / 2.0,
                        logical.y + logical.height / 2.0) == region) {
                    matchedDevice = device;
                    matchedRegion = region;
                }
            }
        }
        if (matchedRegion) {
            AbsoluteMove(matchedDevice, matchedRegion, x, y);
        } else if (singleMonitor) {
            auto* device = Device(EI_DEVICE_CAP_POINTER_ABSOLUTE);
            if (device && !ei_device_get_region(device, 1)) {
                if (auto* region = ei_device_get_region(device, 0)) AbsoluteMove(device, region, x, y);
            }
        }
    }

    void Key(uint16_t vk, uint16_t scan, bool down, bool extended) {
        if (vk >= keys_.size()) return;
        std::lock_guard lock(mutex_);
        Dispatch();
        if (down == (keys_[vk] != 0)) return;
        auto* device = Device(EI_DEVICE_CAP_KEYBOARD);
        if (!device) return;
        const auto code = down ? EvdevKey(vk, scan, extended) : keys_[vk];
        if (!code) return;
        ei_device_keyboard_key(device, code, down);
        Frame(device);
        keys_[vk] = down ? code : 0;
    }

    void Button(unsigned index, bool down) {
        if (index >= buttons_.size()) return;
        std::lock_guard lock(mutex_);
        Dispatch();
        if (buttons_[index] == down) return;
        if (auto* device = Device(EI_DEVICE_CAP_BUTTON)) {
            ei_device_button_button(device, kButtons[index], down);
            Frame(device);
            buttons_[index] = down;
        }
    }

    void Scroll(int x, int y) {
        std::lock_guard lock(mutex_);
        Dispatch();
        if (auto* device = Device(EI_DEVICE_CAP_SCROLL)) {
            ei_device_scroll_discrete(device, std::clamp(x, -1200, 1200), -std::clamp(y, -1200, 1200));
            Frame(device);
        }
    }

    void SyncInput(const uint8_t (&keys)[32], uint8_t buttons) {
        std::lock_guard lock(mutex_);
        Dispatch();
        auto* keyboard = Device(EI_DEVICE_CAP_KEYBOARD);
        auto* pointer = Device(EI_DEVICE_CAP_BUTTON);
        bool releasedKey = false;
        bool releasedButton = false;
        for (size_t i = 0; i < keys_.size(); ++i) {
            if (!keys_[i] || (keys[i / 8] & (1u << (i % 8)))) continue;
            if (keyboard) ei_device_keyboard_key(keyboard, keys_[i], false);
            keys_[i] = 0;
            releasedKey = true;
        }
        for (size_t i = 0; i < buttons_.size(); ++i) {
            if (!buttons_[i] || (buttons & (1u << i))) continue;
            if (pointer) ei_device_button_button(pointer, kButtons[i], false);
            buttons_[i] = false;
            releasedButton = true;
        }
        if (releasedKey && keyboard) Frame(keyboard);
        if (releasedButton && pointer && (!releasedKey || pointer != keyboard)) Frame(pointer);
    }

private:
    void Dispatch() {
        ei_dispatch(context_);
        while (auto* event = ei_get_event(context_)) {
            const auto type = ei_event_get_type(event);
            if (type == EI_EVENT_SEAT_ADDED) {
                ei_seat_bind_capabilities(ei_event_get_seat(event), EI_DEVICE_CAP_POINTER,
                    EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_BUTTON, EI_DEVICE_CAP_SCROLL,
                    EI_DEVICE_CAP_KEYBOARD, nullptr);
            } else if (type == EI_EVENT_DEVICE_RESUMED) {
                auto* device = ei_event_get_device(event);
                devices_.push_back(ei_device_ref(device));
                ei_device_start_emulating(device, ++emulationSequence_);
            } else if (type == EI_EVENT_DEVICE_PAUSED || type == EI_EVENT_DEVICE_REMOVED) {
                auto* device = ei_event_get_device(event);
                if (std::erase(devices_, device)) {
                    if (ei_device_has_capability(device, EI_DEVICE_CAP_KEYBOARD)) keys_.fill(0);
                    if (ei_device_has_capability(device, EI_DEVICE_CAP_BUTTON)) buttons_.fill(false);
                    ei_device_unref(device);
                }
            } else if (type == EI_EVENT_DISCONNECT) {
                disconnected_.store(true);
            }
            ei_event_unref(event);
        }
    }

    ei_device* Device(ei_device_capability capability) const {
        if (disconnected_) return nullptr;
        const auto found = std::find_if(devices_.begin(), devices_.end(), [capability](auto* device) {
            return ei_device_has_capability(device, capability);
        });
        return found == devices_.end() ? nullptr : *found;
    }

    void AbsoluteMove(ei_device* device, ei_region* region, double x, double y) {
        const auto width = ei_region_get_width(region);
        const auto height = ei_region_get_height(region);
        if (!width || !height) return;
        ei_device_pointer_motion_absolute(device,
            ei_region_get_x(region) + std::clamp(x, 0.0, 1.0) * (width - 1),
            ei_region_get_y(region) + std::clamp(y, 0.0, 1.0) * (height - 1));
        Frame(device);
    }

    void Frame(ei_device* device) { ei_device_frame(device, ei_now(context_)); }

    ei* context_ = nullptr;
    std::mutex mutex_;
    std::atomic<bool> disconnected_{false};
    std::vector<ei_device*> devices_;
    std::array<uint32_t, 256> keys_{};
    std::array<bool, kButtons.size()> buttons_{};
    uint32_t emulationSequence_ = 0;
};

void ClosePortalObject(GDBusConnection* bus, const char* interface, const char* path) {
    g_dbus_connection_call(bus, kPortal, path, interface, "Close", nullptr, nullptr,
        G_DBUS_CALL_FLAGS_NONE, 4000, nullptr, nullptr, nullptr);
}

struct PortalGrant {
    PortalGrant(GDBusConnection* connection, const char* path)
        : bus(G_DBUS_CONNECTION(g_object_ref(connection))), session(path) {}
    ~PortalGrant() {
        if (closedSignal) g_dbus_connection_signal_unsubscribe(bus, closedSignal);
        Close();
        g_object_unref(bus);
    }
    void Close() {
        if (active.exchange(false)) ClosePortalObject(bus, kPortalSession, session.c_str());
    }
    int OpenFd(const char* interface, const char* method, GCancellable* cancellable = nullptr) const {
        if (!active.load()) return -1;
        g_autoptr(GError) error = nullptr;
        g_autoptr(GUnixFDList) fds = nullptr;
        g_autoptr(GVariant) response = g_dbus_connection_call_with_unix_fd_list_sync(bus, kPortal,
            kPortalPath, interface, method, g_variant_new("(o@a{sv})", session.c_str(),
                g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
            G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &fds, cancellable, &error);
        if (!response || !fds) {
            if (error) g_warning("Osmium Wayland %s: %s", method, error->message);
            return -1;
        }
        int index;
        g_variant_get(response, "(h)", &index);
        return g_unix_fd_list_get(fds, index, nullptr);
    }
    GDBusConnection* const bus;
    const std::string session;
    guint closedSignal = 0;
    std::vector<PortalMonitor> monitors;
    std::unique_ptr<EisInput> input;
    std::atomic<bool> active{true};
    std::atomic<bool> inUse{false};
};

std::mutex grantMutex;
std::shared_ptr<PortalGrant> grant;
// Request creation, cancellation, and callbacks take place on the GTK main context.
GCancellable* pendingRequest = nullptr;

std::shared_ptr<PortalGrant> GetGrant() {
    std::lock_guard lock(grantMutex);
    return grant;
}

void PortalClosed(GDBusConnection*, const gchar*, const gchar* path,
                  const gchar*, const gchar*, GVariant*, gpointer) {
    const auto current = GetGrant();
    if (current && current->session == path) current->active.store(false);
}

std::vector<PortalMonitor> ReadMonitors(GVariant* response) {
    std::vector<PortalMonitor> result;
    g_autoptr(GVariant) streams = g_variant_lookup_value(response, "streams", G_VARIANT_TYPE("a(ua{sv})"));
    if (!streams) return result;
    GVariantIter iter;
    g_variant_iter_init(&iter, streams);
    guint32 id;
    GVariant* entry;
    while (g_variant_iter_next(&iter, "(u@a{sv})", &id, &entry)) {
        g_autoptr(GVariant) properties = entry;
        PortalMonitor monitor{};
        auto& display = monitor.logical;
        display.name = "Display " + std::to_string(result.size() + 1);
        display.primary = result.empty();
        display.node = id;
        g_variant_lookup(properties, "position", "(ii)", &display.x, &display.y);
        if (!g_variant_lookup(properties, "logical_size", "(ii)", &display.width, &display.height))
            g_variant_lookup(properties, "size", "(ii)", &display.width, &display.height);
        const char* mapping;
        if (g_variant_lookup(properties, "mapping_id", "&s", &mapping)) monitor.mappingId = mapping;
        result.push_back(std::move(monitor));
    }
    return result;
}

struct RequestResult {
    guint32 code = 2;
    GVariant* values = nullptr;
    ~RequestResult() { if (values) g_variant_unref(values); }
    const char* Error() const { return code == 1 ? "wayland_cancelled" : "wayland_error"; }
};

bool PortalRequest(GDBusConnection* bus, const char* interface, const char* method,
                   const char* session, GVariantBuilder& options, GCancellable* cancellable,
                   RequestResult& result) {
    g_autofree char* token = g_uuid_string_random();
    g_strdelimit(token, "-", '_');
    g_autofree char* sender = g_strdup(g_dbus_connection_get_unique_name(bus) + 1);
    g_strdelimit(sender, ".", '_');
    const std::string request = std::string(kPortalPath) + "/request/" + sender + "/" + token;
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token));
    GVariant* arguments = nullptr;
    if (!session) arguments = g_variant_new("(a{sv})", &options);
    else if (std::string_view(method) == "Start") arguments = g_variant_new("(osa{sv})", session, "", &options);
    else arguments = g_variant_new("(oa{sv})", session, &options);
    auto* context = g_main_context_get_thread_default();
    const guint signal = g_dbus_connection_signal_subscribe(bus, kPortal, "org.freedesktop.portal.Request",
        "Response", request.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
           GVariant* values, gpointer data) {
            auto& result = *static_cast<RequestResult*>(data);
            if (!result.values) g_variant_get(values, "(u@a{sv})", &result.code, &result.values);
        }, &result, nullptr);
    g_autoptr(GError) error = nullptr;
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(bus, kPortal, kPortalPath, interface,
        method, arguments, G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, 5000, cancellable, &error);
    if (reply) {
        const char* handle;
        g_variant_get(reply, "(&o)", &handle);
        if (request == handle) {
            GSource* source = g_cancellable_source_new(cancellable);
            g_source_set_callback(source, G_SOURCE_FUNC(+[](GCancellable*, gpointer) -> gboolean {
                return G_SOURCE_REMOVE;
            }), nullptr, nullptr);
            g_source_attach(source, context);
            while (!result.values && !g_cancellable_is_cancelled(cancellable))
                g_main_context_iteration(context, true);
            g_source_destroy(source);
            g_source_unref(source);
        }
    } else if (!g_cancellable_is_cancelled(cancellable)) {
        g_warning("Osmium Wayland %s: %s", method, error->message);
    }
    g_dbus_connection_signal_unsubscribe(bus, signal);
    if (g_cancellable_is_cancelled(cancellable)) {
        ClosePortalObject(bus, "org.freedesktop.portal.Request", request.c_str());
        result.code = 1;
    }
    return result.values && result.code == 0;
}

struct PermissionRequest {
    bool input;
    std::function<void(const char*)> reply;
    const char* result = "wayland_error";
    std::shared_ptr<PortalGrant> granted;
};

void Authorize(PermissionRequest& request, GCancellable* cancellable) {
    g_autoptr(GError) error = nullptr;
    g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, cancellable, &error);
    if (!bus) return;
    const char* interface = request.input ? kRemoteDesktop : kScreenCast;
    g_autofree char* sessionToken = g_uuid_string_random();
    g_strdelimit(sessionToken, "-", '_');
    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "session_handle_token", g_variant_new_string(sessionToken));
    RequestResult created;
    if (!PortalRequest(bus, interface, "CreateSession", nullptr, options, cancellable, created)) {
        request.result = created.Error();
        return;
    }
    const char* session;
    if (!g_variant_lookup(created.values, "session_handle", "&s", &session) &&
        !g_variant_lookup(created.values, "session_handle", "&o", &session)) return;
    auto current = std::make_shared<PortalGrant>(bus, session);
    g_autofree char* path = g_build_filename(g_get_user_config_dir(), "com.osmium.desktop",
        request.input ? "wayland-control-token" : "wayland-view-token", nullptr);
    g_autofree char* token = nullptr;
    g_file_get_contents(path, &token, nullptr, nullptr);
    const auto addPersistence = [&] {
        g_variant_builder_add(&options, "{sv}", "persist_mode", g_variant_new_uint32(2));
        if (token && *token) g_variant_builder_add(&options, "{sv}", "restore_token", g_variant_new_string(token));
    };
    if (request.input) {
        g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&options, "{sv}", "types", g_variant_new_uint32(kPointerAndKeyboard));
        addPersistence();
        RequestResult selected;
        if (!PortalRequest(bus, interface, "SelectDevices", session, options, cancellable, selected)) {
            request.result = selected.Error();
            return;
        }
    }
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "types", g_variant_new_uint32(1));
    g_variant_builder_add(&options, "{sv}", "multiple", g_variant_new_boolean(true));
    g_variant_builder_add(&options, "{sv}", "cursor_mode", g_variant_new_uint32(4));
    // Combined sessions negotiate persistence on SelectDevices only.
    if (!request.input) addPersistence();
    RequestResult selected;
    if (!PortalRequest(bus, kScreenCast, "SelectSources", session, options, cancellable, selected)) {
        request.result = selected.Error();
        return;
    }
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    RequestResult started;
    if (!PortalRequest(bus, interface, "Start", session, options, cancellable, started)) {
        request.result = started.Error();
        return;
    }
    current->monitors = ReadMonitors(started.values);
    if (current->monitors.empty()) {
        request.result = "wayland_screen";
        return;
    }
    if (request.input) {
        guint32 devices = 0;
        g_variant_lookup(started.values, "devices", "u", &devices);
        current->input = std::make_unique<EisInput>();
        if ((devices & kPointerAndKeyboard) != kPointerAndKeyboard ||
            !current->input->Open(current->OpenFd(kRemoteDesktop, "ConnectToEIS", cancellable))) {
            request.result = "wayland_input";
            return;
        }
    }
    const char* restore;
    if (g_variant_lookup(started.values, "restore_token", "&s", &restore) && *restore) {
        g_autofree char* directory = g_path_get_dirname(path);
        if (g_mkdir_with_parents(directory, 0700) == 0)
            g_file_set_contents_full(path, restore, -1, G_FILE_SET_CONTENTS_CONSISTENT, 0600, nullptr);
    }
    request.result = "ready";
    request.granted = std::move(current);
}

void AuthorizeThread(GTask* task, gpointer, gpointer data, GCancellable* cancellable) {
    auto& request = *static_cast<PermissionRequest*>(data);
    GMainContext* context = g_main_context_new();
    g_main_context_push_thread_default(context);
    Authorize(request, cancellable);
    g_main_context_pop_thread_default(context);
    g_main_context_unref(context);
    g_task_return_boolean(task, TRUE);
}

void Authorized(GObject*, GAsyncResult* result, gpointer) {
    auto* task = G_TASK(result);
    auto& request = *static_cast<PermissionRequest*>(g_task_get_task_data(task));
    const bool current = pendingRequest == g_task_get_cancellable(task);
    if (current) pendingRequest = nullptr;
    if (!g_task_propagate_boolean(task, nullptr) || !current) {
        request.reply("wayland_cancelled");
    } else {
        if (request.granted) {
            request.granted->closedSignal = g_dbus_connection_signal_subscribe(request.granted->bus,
                kPortal, kPortalSession, "Closed", request.granted->session.c_str(), nullptr,
                G_DBUS_SIGNAL_FLAGS_NONE, PortalClosed, nullptr, nullptr);
            std::lock_guard lock(grantMutex);
            grant = std::move(request.granted);
        }
        request.reply(request.result);
    }
}

class WaylandHostDesktop final : public HostDesktop {
public:
    WaylandHostDesktop(std::shared_ptr<PortalGrant> grant, bool input)
        : grant_(std::move(grant)), input_(input ? grant_->input.get() : nullptr) {}
    ~WaylandHostDesktop() override {
        ReleaseInput();
        grant_->inUse.store(false);
    }
    bool Open() {
        return (!input_ || input_->WaitForDevices()) &&
               Available() && capture_.Open(grant_->OpenFd(kScreenCast, "OpenPipeWireRemote"), grant_->monitors) &&
               Available();
    }
    bool Available() const override { return grant_->active.load() && (!input_ || input_->Connected()); }
    std::vector<DisplayInfo> Displays() override { return capture_.Displays(); }
    bool Capture(const DisplayInfo& display, bool cursor, DesktopFrame& frame) override {
        return Available() && capture_.Capture(display, cursor, frame);
    }
    void Move(const DisplayInfo& display, bool absolute, double x, double y) override {
        if (!input_ || !Available()) return;
        const auto it = std::find_if(grant_->monitors.begin(), grant_->monitors.end(), [&](const auto& monitor) {
            return monitor.logical.node == display.node;
        });
        if (it != grant_->monitors.end()) input_->Move(*it, absolute, x, y, grant_->monitors.size() == 1);
    }
    void Key(uint16_t vk, uint16_t scan, bool down, bool extended) override {
        if (input_ && Available()) input_->Key(vk, scan, down, extended);
    }
    void Button(unsigned index, bool down) override {
        if (input_ && Available()) input_->Button(index, down);
    }
    void Scroll(int x, int y) override {
        if (input_ && Available()) input_->Scroll(x, y);
    }
    void SyncInput(const uint8_t (&keys)[32], uint8_t buttons) override {
        if (input_ && Available()) input_->SyncInput(keys, buttons);
    }
    void ReleaseInput() override {
        const uint8_t keys[32]{};
        if (input_) input_->SyncInput(keys, 0);
    }

private:
    std::shared_ptr<PortalGrant> grant_;
    EisInput* const input_;
    WaylandCapture capture_;
};
} // namespace

int WaylandPermissions() {
    const auto current = GetGrant();
    if (!current || !current->active.load()) return 0;
    return 1 | (current->input && current->input->Connected() ? 2 : 0);
}

std::vector<DisplayInfo> WaylandDisplays() {
    const auto current = GetGrant();
    std::vector<DisplayInfo> displays;
    if (current && current->active.load()) {
        for (const auto& monitor : current->monitors) displays.push_back(monitor.logical);
    }
    return displays;
}

void ReleaseWaylandPermissions() {
    if (auto* pending = std::exchange(pendingRequest, nullptr)) g_cancellable_cancel(pending);
    std::shared_ptr<PortalGrant> previous;
    {
        std::lock_guard lock(grantMutex);
        previous = std::move(grant);
    }
    if (previous) previous->Close();
}

void RequestWaylandPermissions(bool input, std::function<void(const char*)> reply) {
    const auto permissions = WaylandPermissions();
    if ((permissions & 1) && (!input || (permissions & 2))) {
        reply("ready");
        return;
    }
    ReleaseWaylandPermissions();
    g_autoptr(GCancellable) cancellable = g_cancellable_new();
    pendingRequest = cancellable;
    g_autoptr(GTask) task = g_task_new(nullptr, cancellable, Authorized, nullptr);
    g_task_set_task_data(task, new PermissionRequest{input, std::move(reply)},
        [](gpointer data) { delete static_cast<PermissionRequest*>(data); });
    g_task_run_in_thread(task, AuthorizeThread);
}

std::unique_ptr<HostDesktop> OpenWaylandHostDesktop(bool input) {
    auto current = GetGrant();
    if (!current || !current->active.load() || (input && !current->input) || current->inUse.exchange(true))
        return nullptr;
    auto desktop = std::make_unique<WaylandHostDesktop>(std::move(current), input);
    if (!desktop->Open()) return nullptr;
    return desktop;
}

} // namespace osmium::linux_desktop
