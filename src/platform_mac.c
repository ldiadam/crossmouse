#ifdef __APPLE__

#include "platform.h"
#include "app.h"
#include "keymap.h"

#include <ApplicationServices/ApplicationServices.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern bool cm_mac_get_clipboard_file(char *out_path, size_t out_len);
extern void cm_mac_set_clipboard_file(const char *path_utf8);

typedef struct {
    cm_key_t cm;
    CGKeyCode vk;
} mac_key_entry_t;

static const mac_key_entry_t g_mac_keymap[] = {
    { CM_KEY_A, 0x00 }, { CM_KEY_S, 0x01 }, { CM_KEY_D, 0x02 }, { CM_KEY_F, 0x03 },
    { CM_KEY_H, 0x04 }, { CM_KEY_G, 0x05 }, { CM_KEY_Z, 0x06 }, { CM_KEY_X, 0x07 },
    { CM_KEY_C, 0x08 }, { CM_KEY_V, 0x09 }, { CM_KEY_B, 0x0B }, { CM_KEY_Q, 0x0C },
    { CM_KEY_W, 0x0D }, { CM_KEY_E, 0x0E }, { CM_KEY_R, 0x0F }, { CM_KEY_Y, 0x10 },
    { CM_KEY_T, 0x11 },

    { CM_KEY_1, 0x12 }, { CM_KEY_2, 0x13 }, { CM_KEY_3, 0x14 }, { CM_KEY_4, 0x15 },
    { CM_KEY_6, 0x16 }, { CM_KEY_5, 0x17 }, { CM_KEY_EQUAL, 0x18 }, { CM_KEY_9, 0x19 },
    { CM_KEY_7, 0x1A }, { CM_KEY_MINUS, 0x1B }, { CM_KEY_8, 0x1C }, { CM_KEY_0, 0x1D },

    { CM_KEY_RBRACKET,   0x1E }, { CM_KEY_O, 0x1F }, { CM_KEY_U, 0x20 },
    { CM_KEY_LBRACKET,   0x21 }, { CM_KEY_I, 0x22 }, { CM_KEY_P, 0x23 },
    { CM_KEY_ENTER,      0x24 }, { CM_KEY_L, 0x25 }, { CM_KEY_J, 0x26 },
    { CM_KEY_APOSTROPHE, 0x27 }, { CM_KEY_K, 0x28 }, { CM_KEY_SEMICOLON, 0x29 },
    { CM_KEY_BACKSLASH,  0x2A }, { CM_KEY_COMMA, 0x2B }, { CM_KEY_SLASH, 0x2C },
    { CM_KEY_N,          0x2D }, { CM_KEY_M, 0x2E }, { CM_KEY_DOT, 0x2F },
    { CM_KEY_TAB,        0x30 }, { CM_KEY_SPACE, 0x31 }, { CM_KEY_GRAVE, 0x32 },
    { CM_KEY_BACKSPACE,  0x33 }, { CM_KEY_ESC, 0x35 },

    { CM_KEY_RSUPER,   0x36 }, { CM_KEY_LSUPER,   0x37 },
    { CM_KEY_LSHIFT,   0x38 }, { CM_KEY_CAPSLOCK, 0x39 },
    { CM_KEY_LALT,     0x3A }, { CM_KEY_LCTRL,    0x3B },
    { CM_KEY_RSHIFT,   0x3C }, { CM_KEY_RALT,     0x3D },
    { CM_KEY_RCTRL,    0x3E },

    { CM_KEY_F1,  0x7A }, { CM_KEY_F2,  0x78 }, { CM_KEY_F3,  0x63 }, { CM_KEY_F4,  0x76 },
    { CM_KEY_F5,  0x60 }, { CM_KEY_F6,  0x61 }, { CM_KEY_F7,  0x62 }, { CM_KEY_F8,  0x64 },
    { CM_KEY_F9,  0x65 }, { CM_KEY_F10, 0x6D }, { CM_KEY_F11, 0x67 }, { CM_KEY_F12, 0x6F },

    { CM_KEY_HOME,     0x73 }, { CM_KEY_PAGEUP,   0x74 }, { CM_KEY_DELETE, 0x75 },
    { CM_KEY_END,      0x77 }, { CM_KEY_PAGEDOWN, 0x79 },
    { CM_KEY_LEFT,     0x7B }, { CM_KEY_RIGHT,    0x7C },
    { CM_KEY_DOWN,     0x7D }, { CM_KEY_UP,       0x7E }
};

static bool find_mac_vk(uint16_t cm, CGKeyCode *out_vk) {
    size_t count = sizeof(g_mac_keymap) / sizeof(g_mac_keymap[0]);
    for (size_t i = 0; i < count; i++) {
        if ((uint16_t)g_mac_keymap[i].cm == cm) {
            *out_vk = g_mac_keymap[i].vk;
            return true;
        }
    }
    return false;
}

static cm_key_t mac_vk_to_cm(CGKeyCode vk) {
    size_t count = sizeof(g_mac_keymap) / sizeof(g_mac_keymap[0]);
    for (size_t i = 0; i < count; i++) {
        if (g_mac_keymap[i].vk == vk) {
            return g_mac_keymap[i].cm;
        }
    }
    return CM_KEY_NONE;
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int32_t norm_to_px(int32_t norm, int size) {
    if (size <= 1) return 0;
    int32_t px = (int32_t)(((int64_t)clamp_i32(norm, 0, 65535) * (size - 1)) / 65535);
    return clamp_i32(px, 0, size - 1);
}

static int32_t px_to_norm(int32_t px, int size) {
    if (size <= 1) return 0;
    return clamp_i32((int32_t)(((int64_t)clamp_i32(px, 0, size - 1) * 65535) / (size - 1)), 0, 65535);
}

/* ---------------- Client State ---------------- */

static struct {
    int screen_w;
    int screen_h;
    int32_t cur_x;
    int32_t cur_y;
    cm_edge_t return_edge;
    bool swap_cmd_ctrl;
    bool btn_left;
    bool btn_right;
    bool btn_middle;
    CGEventFlags mod_flags;
    double enter_time;
    bool cursor_hidden;
    uint8_t held_mods;
} g_client;

static const uint16_t g_mac_mod_keys[8] = {
    CM_KEY_LSHIFT, CM_KEY_RSHIFT, CM_KEY_LCTRL, CM_KEY_RCTRL,
    CM_KEY_LALT, CM_KEY_RALT, CM_KEY_LSUPER, CM_KEY_RSUPER
};

static int mac_mod_bit_index(uint16_t code) {
    for (int i = 0; i < 8; i++) {
        if (g_mac_mod_keys[i] == code) return i;
    }
    return -1;
}

static bool mac_get_clipboard_utf8(char **out_text, size_t *out_len) {
    *out_text = NULL;
    *out_len = 0;
    FILE *fp = popen("LANG=en_US.UTF-8 pbpaste", "r");
    if (!fp) return false;

    size_t cap = 4096;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        pclose(fp);
        return false;
    }

    size_t n;
    while ((n = fread(buf + len, 1, cap - len - 1, fp)) > 0) {
        len += n;
        if (len >= CM_CLIPBOARD_MAX) {
            len = CM_CLIPBOARD_MAX;
            break;
        }
        if (cap - len - 1 == 0) {
            size_t next_cap = cap * 2;
            if (next_cap > CM_CLIPBOARD_MAX + 1) next_cap = CM_CLIPBOARD_MAX + 1;
            char *nb = (char *)realloc(buf, next_cap);
            if (!nb) break;
            buf = nb;
            cap = next_cap;
        }
    }
    pclose(fp);

    if (len == 0) {
        free(buf);
        return false;
    }
    buf[len] = '\0';
    *out_text = buf;
    *out_len = len;
    return true;
}

static void mac_set_clipboard_utf8(const char *text) {
    if (!text) return;
    FILE *fp = popen("LANG=en_US.UTF-8 pbcopy", "w");
    if (!fp) return;
    size_t len = strlen(text);
    if (len > 0) {
        fwrite(text, 1, len, fp);
    }
    pclose(fp);
}

static char g_mac_last_file[1024] = { 0 };
static uint64_t g_mac_last_fsize = 0;
static int64_t g_mac_last_fmtime = 0;

static void mac_get_file_cache_dir(char *out, size_t out_len) {
    snprintf(out, out_len, "/tmp/crossmouse_files");
    mkdir(out, 0755);
}

static bool mac_try_send_clipboard_file(cm_socket_t sock) {
    int max_mb = cm_app_get_max_file_mb();
    if (max_mb <= 0) return false;

    char path[1024] = { 0 };
    if (!cm_mac_get_clipboard_file(path, sizeof(path))) return false;

    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;

    uint64_t fsize = (uint64_t)st.st_size;
    int64_t fmtime = (int64_t)st.st_mtime;
    uint64_t max_bytes = (uint64_t)max_mb * 1024ULL * 1024ULL;
    if (fsize == 0 || fsize > max_bytes) {
        if (fsize > max_bytes) {
            printf("[file] Skipped file (%.1f MB > %d MB limit)\n",
                   (double)fsize / (1024.0 * 1024.0), max_mb);
            fflush(stdout);
        }
        return false;
    }

    if (strcmp(path, g_mac_last_file) == 0 &&
        fsize == g_mac_last_fsize &&
        fmtime == g_mac_last_fmtime) {
        return true; /* Already synced this exact file */
    }

    const char *base = strrchr(path, '/');
    base = base ? (base + 1) : path;

    snprintf(g_mac_last_file, sizeof(g_mac_last_file), "%s", path);
    g_mac_last_fsize = fsize;
    g_mac_last_fmtime = fmtime;

    return cm_send_clipboard_file_async(sock, path, base, (uint32_t)fsize);
}

static void mac_set_clipboard_file_and_track(const char *path) {
    if (!path || !path[0]) return;
    struct stat st;
    if (stat(path, &st) == 0) {
        snprintf(g_mac_last_file, sizeof(g_mac_last_file), "%s", path);
        g_mac_last_fsize = (uint64_t)st.st_size;
        g_mac_last_fmtime = (int64_t)st.st_mtime;
    }
    cm_mac_set_clipboard_file(path);
}

static void mac_sync_clipboard_to_peer(cm_socket_t sock) {
    if (mac_try_send_clipboard_file(sock)) {
        return;
    }
    char *clip = NULL;
    size_t clip_len = 0;
    if (mac_get_clipboard_utf8(&clip, &clip_len)) {
        cm_send_clipboard(sock, clip, clip_len);
        free(clip);
    }
}

static void mac_request_permissions(void) {
    if (!AXIsProcessTrusted()) {
        const void *keys[] = { kAXTrustedCheckOptionPrompt };
        const void *vals[] = { kCFBooleanTrue };
        CFDictionaryRef opts = CFDictionaryCreate(
            kCFAllocatorDefault, keys, vals, 1,
            &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (opts) {
            AXIsProcessTrustedWithOptions(opts);
            CFRelease(opts);
        }
    }
    if (!CGPreflightListenEventAccess()) {
        CGRequestListenEventAccess();
    }
}

static void mac_enable_background_cursor_hide(void) {
    typedef int (*cgs_default_conn_fn)(void);
    typedef CGError (*cgs_set_prop_fn)(int, int, CFStringRef, CFTypeRef);
    typedef CGError (*cg_set_suppress_fn)(CFTimeInterval);

    cgs_default_conn_fn get_conn = (cgs_default_conn_fn)(uintptr_t)dlsym(RTLD_DEFAULT, "_CGSDefaultConnection");
    cgs_set_prop_fn set_prop = (cgs_set_prop_fn)(uintptr_t)dlsym(RTLD_DEFAULT, "CGSSetConnectionProperty");
    if (get_conn && set_prop) {
        int cid = get_conn();
        set_prop(cid, cid, CFSTR("SetsCursorInBackground"), kCFBooleanTrue);
    }

    /* Disable macOS default 0.25s event suppression after CGWarpMouseCursorPosition */
    cg_set_suppress_fn set_suppress = (cg_set_suppress_fn)(uintptr_t)dlsym(
        RTLD_DEFAULT, "CGSetLocalEventsSuppressionInterval");
    if (set_suppress) {
        set_suppress(0.0);
    }
}

bool cm_platform_init(void) {
    mac_enable_background_cursor_hide();
    mac_request_permissions();
    return true;
}

void cm_platform_shutdown(void) {
}

bool cm_platform_get_screen_size(int *width, int *height) {
    CGDirectDisplayID main_display = CGMainDisplayID();
    if (width) {
        *width = (int)CGDisplayPixelsWide(main_display);
    }
    if (height) {
        *height = (int)CGDisplayPixelsHigh(main_display);
    }
    return true;
}

void cm_platform_client_reset(bool swap_cmd_ctrl) {
    if (g_client.cursor_hidden) {
        CGDisplayShowCursor(CGMainDisplayID());
        g_client.cursor_hidden = false;
    }
    cm_platform_get_screen_size(&g_client.screen_w, &g_client.screen_h);
    g_client.cur_x = g_client.screen_w / 2;
    g_client.cur_y = g_client.screen_h / 2;
    g_client.return_edge = CM_EDGE_LEFT;
    g_client.swap_cmd_ctrl = swap_cmd_ctrl;
    g_client.btn_left = false;
    g_client.btn_right = false;
    g_client.btn_middle = false;
    g_client.mod_flags = 0;
    g_client.held_mods = 0;
}

static void mac_post_mouse_move(int32_t x, int32_t y) {
    CGEventType type = kCGEventMouseMoved;
    CGMouseButton btn = kCGMouseButtonLeft;
    if (g_client.btn_left) {
        type = kCGEventLeftMouseDragged;
        btn = kCGMouseButtonLeft;
    } else if (g_client.btn_right) {
        type = kCGEventRightMouseDragged;
        btn = kCGMouseButtonRight;
    } else if (g_client.btn_middle) {
        type = kCGEventOtherMouseDragged;
        btn = kCGMouseButtonCenter;
    }

    CGEventRef ev = CGEventCreateMouseEvent(NULL, type, CGPointMake((CGFloat)x, (CGFloat)y), btn);
    if (ev) {
        CGEventSetFlags(ev, g_client.mod_flags);
        CGEventPost(kCGHIDEventTap, ev);
        CFRelease(ev);
    }
}

static void update_mod_flag(uint16_t code, bool down) {
    CGEventFlags mask = 0;
    switch (code) {
        case CM_KEY_LSHIFT:
        case CM_KEY_RSHIFT:
            mask = kCGEventFlagMaskShift;
            break;
        case CM_KEY_LCTRL:
        case CM_KEY_RCTRL:
            mask = kCGEventFlagMaskControl;
            break;
        case CM_KEY_LALT:
        case CM_KEY_RALT:
            mask = kCGEventFlagMaskAlternate;
            break;
        case CM_KEY_LSUPER:
        case CM_KEY_RSUPER:
            mask = kCGEventFlagMaskCommand;
            break;
        default:
            return;
    }
    if (down) {
        g_client.mod_flags |= mask;
    } else {
        g_client.mod_flags &= ~mask;
    }
}

static void mac_release_held_modifiers(void) {
    for (int i = 0; i < 8; i++) {
        if (g_client.held_mods & (1u << i)) {
            CGKeyCode vk = 0;
            if (find_mac_vk(g_mac_mod_keys[i], &vk)) {
                CGEventRef ev = CGEventCreateKeyboardEvent(NULL, vk, false);
                if (ev) {
                    CGEventSetFlags(ev, 0);
                    CGEventPost(kCGHIDEventTap, ev);
                    CFRelease(ev);
                }
            }
        }
    }
    g_client.held_mods = 0;
    g_client.mod_flags = 0;
}

void cm_platform_inject_event(cm_socket_t sock, const cm_event_t *evt) {
    if (g_client.screen_w <= 0 || g_client.screen_h <= 0) {
        cm_platform_get_screen_size(&g_client.screen_w, &g_client.screen_h);
    }

    switch (evt->type) {
        case CM_EVT_FOCUS: {
            if (evt->x == 1) {
                switch ((cm_edge_t)evt->code) {
                    case CM_EDGE_RIGHT:
                        g_client.return_edge = CM_EDGE_LEFT;
                        g_client.cur_x = 10;
                        g_client.cur_y = norm_to_px(evt->y, g_client.screen_h);
                        break;
                    case CM_EDGE_LEFT:
                        g_client.return_edge = CM_EDGE_RIGHT;
                        g_client.cur_x = g_client.screen_w - 11;
                        g_client.cur_y = norm_to_px(evt->y, g_client.screen_h);
                        break;
                    case CM_EDGE_BOTTOM:
                        g_client.return_edge = CM_EDGE_TOP;
                        g_client.cur_x = norm_to_px(evt->y, g_client.screen_w);
                        g_client.cur_y = 10;
                        break;
                    case CM_EDGE_TOP:
                        g_client.return_edge = CM_EDGE_BOTTOM;
                        g_client.cur_x = norm_to_px(evt->y, g_client.screen_w);
                        g_client.cur_y = g_client.screen_h - 11;
                        break;
                }
                g_client.enter_time = CFAbsoluteTimeGetCurrent();
                if (g_client.cursor_hidden) {
                    CGDisplayShowCursor(CGMainDisplayID());
                    g_client.cursor_hidden = false;
                }
                CGWarpMouseCursorPosition(CGPointMake((CGFloat)g_client.cur_x, (CGFloat)g_client.cur_y));
                mac_post_mouse_move(g_client.cur_x, g_client.cur_y);
            }
            break;
        }
        case CM_EVT_MOUSE_MOVE: {
            g_client.cur_x += evt->x;
            g_client.cur_y += evt->y;

            bool leave = false;
            int32_t norm = 0;
            if (CFAbsoluteTimeGetCurrent() - g_client.enter_time >= 0.25) {
                if (g_client.return_edge == CM_EDGE_LEFT && g_client.cur_x < 0) {
                    leave = true;
                    norm = px_to_norm(g_client.cur_y, g_client.screen_h);
                } else if (g_client.return_edge == CM_EDGE_RIGHT && g_client.cur_x >= g_client.screen_w) {
                    leave = true;
                    norm = px_to_norm(g_client.cur_y, g_client.screen_h);
                } else if (g_client.return_edge == CM_EDGE_TOP && g_client.cur_y < 0) {
                    leave = true;
                    norm = px_to_norm(g_client.cur_x, g_client.screen_w);
                } else if (g_client.return_edge == CM_EDGE_BOTTOM && g_client.cur_y >= g_client.screen_h) {
                    leave = true;
                    norm = px_to_norm(g_client.cur_x, g_client.screen_w);
                }
            }

            g_client.cur_x = clamp_i32(g_client.cur_x, 0, g_client.screen_w - 1);
            g_client.cur_y = clamp_i32(g_client.cur_y, 0, g_client.screen_h - 1);
            mac_post_mouse_move(g_client.cur_x, g_client.cur_y);

            if (leave) {
                mac_release_held_modifiers();
                int32_t corner_x = g_client.screen_w - 1;
                int32_t corner_y = g_client.screen_h - 1;
                CGWarpMouseCursorPosition(CGPointMake((CGFloat)corner_x, (CGFloat)corner_y));
                if (!g_client.cursor_hidden) {
                    CGDisplayHideCursor(CGMainDisplayID());
                    g_client.cursor_hidden = true;
                }

                cm_event_t ret = {
                    .type = CM_EVT_FOCUS,
                    .code = (uint16_t)g_client.return_edge,
                    .x = 0,
                    .y = norm
                };
                cm_send_event(sock, &ret);

                mac_sync_clipboard_to_peer(sock);
            }
            break;
        }
        case CM_EVT_MOUSE_BTN: {
            bool down = (evt->x != 0);
            CGEventType type = kCGEventNull;
            CGMouseButton btn = kCGMouseButtonLeft;
            int64_t btn_num = 0;

            switch ((cm_mouse_btn_t)evt->code) {
                case CM_BTN_LEFT:
                    g_client.btn_left = down;
                    type = down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp;
                    btn = kCGMouseButtonLeft;
                    break;
                case CM_BTN_RIGHT:
                    g_client.btn_right = down;
                    type = down ? kCGEventRightMouseDown : kCGEventRightMouseUp;
                    btn = kCGMouseButtonRight;
                    break;
                case CM_BTN_MIDDLE:
                    g_client.btn_middle = down;
                    type = down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp;
                    btn = kCGMouseButtonCenter;
                    btn_num = 2;
                    break;
                case CM_BTN_X1:
                    type = down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp;
                    btn = (CGMouseButton)3;
                    btn_num = 3;
                    break;
                case CM_BTN_X2:
                    type = down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp;
                    btn = (CGMouseButton)4;
                    btn_num = 4;
                    break;
            }
            if (type != kCGEventNull) {
                CGEventRef ev = CGEventCreateMouseEvent(
                    NULL, type, CGPointMake((CGFloat)g_client.cur_x, (CGFloat)g_client.cur_y), btn);
                if (ev) {
                    if (btn_num >= 2) {
                        CGEventSetIntegerValueField(ev, kCGMouseEventButtonNumber, btn_num);
                    }
                    CGEventSetFlags(ev, g_client.mod_flags);
                    CGEventPost(kCGHIDEventTap, ev);
                    CFRelease(ev);
                }
            }
            break;
        }
        case CM_EVT_MOUSE_WHEEL: {
            int32_t dy = evt->y / 4;
            int32_t dx = -(evt->x / 4);
            CGEventRef ev = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, dy, dx);
            if (ev) {
                CGEventPost(kCGHIDEventTap, ev);
                CFRelease(ev);
            }
            break;
        }
        case CM_EVT_KEY: {
            uint16_t code = cm_key_apply_swap(evt->code, g_client.swap_cmd_ctrl);
            bool down = (evt->x != 0);
            update_mod_flag(code, down);
            int mb = mac_mod_bit_index(code);
            if (mb >= 0) {
                if (down) g_client.held_mods |= (uint8_t)(1u << mb);
                else g_client.held_mods &= (uint8_t)~(1u << mb);
            }

            CGKeyCode vk = 0;
            if (!find_mac_vk(code, &vk)) break;

            CGEventRef ev = CGEventCreateKeyboardEvent(NULL, vk, down);
            if (ev) {
                CGEventSetFlags(ev, g_client.mod_flags);
                CGEventPost(kCGHIDEventTap, ev);
                CFRelease(ev);
            }
            break;
        }
        case CM_EVT_CLIPBOARD: {
            if (evt->x > 0) {
                char *clip = NULL;
                if (cm_recv_clipboard(sock, (uint32_t)evt->x, &clip) && clip) {
                    mac_set_clipboard_utf8(clip);
                    free(clip);
                }
            }
            break;
        }
        case CM_EVT_CLIPBOARD_FILE: {
            if (evt->code > 0 && evt->x > 0) {
                char cache_dir[256];
                char saved_path[1024];
                mac_get_file_cache_dir(cache_dir, sizeof(cache_dir));
                if (cm_recv_clipboard_file(sock, evt->code, (uint32_t)evt->x,
                                           cache_dir, saved_path, sizeof(saved_path))) {
                    mac_set_clipboard_file_and_track(saved_path);
                }
            }
            break;
        }
        default:
            break;
    }
}

/* ---------------- Master State (Multi-Client) ---------------- */

typedef struct {
    bool connected;
    cm_socket_t sock;
    char ip[64];
    int screen_w;
    int screen_h;
    cm_layout_t layout;
} mac_master_client_t;

static struct {
    pthread_mutex_t lock;
    mac_master_client_t clients[CM_MAX_CLIENTS];
    atomic_int active_client; /* -1 = Master, 0..CM_MAX_CLIENTS-1 = client slot */
    bool swap_cmd_ctrl;
    atomic_int skip_warp_moves;
    int screen_w;
    int screen_h;
    CFMachPortRef tap;
    CFRunLoopRef run_loop;
} g_master = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .active_client = -1
};

static cm_socket_t master_get_active_sock(void) {
    int idx = atomic_load(&g_master.active_client);
    if (idx < 0 || idx >= CM_MAX_CLIENTS) return CM_INVALID_SOCKET;
    pthread_mutex_lock(&g_master.lock);
    cm_socket_t s = g_master.clients[idx].connected ? g_master.clients[idx].sock : CM_INVALID_SOCKET;
    pthread_mutex_unlock(&g_master.lock);
    if (s == CM_INVALID_SOCKET) {
        int expected = idx;
        atomic_compare_exchange_strong(&g_master.active_client, &expected, -1);
    }
    return s;
}

int cm_platform_master_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]) {
    int count = 0;
    pthread_mutex_lock(&g_master.lock);
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        if (out) {
            out[i].connected = g_master.clients[i].connected;
            out[i].slot = i;
            snprintf(out[i].ip, sizeof(out[i].ip), "%s", g_master.clients[i].ip);
            out[i].screen_w = g_master.clients[i].screen_w;
            out[i].screen_h = g_master.clients[i].screen_h;
            out[i].layout = g_master.clients[i].layout;
        }
        if (g_master.clients[i].connected) count++;
    }
    pthread_mutex_unlock(&g_master.lock);
    return count;
}

void cm_platform_master_update_client_layout(int slot, const cm_layout_t *layout) {
    if (!layout || slot < 0 || slot >= CM_MAX_CLIENTS) return;
    cm_layout_t l = *layout;
    cm_layout_normalize(&l);
    pthread_mutex_lock(&g_master.lock);
    if (g_master.clients[slot].connected) {
        g_master.clients[slot].layout = l;
    }
    pthread_mutex_unlock(&g_master.lock);
}

static bool master_hit_edge(CGPoint pt, int *out_slot, cm_socket_t *out_sock,
                            cm_edge_t *out_edge, int32_t *out_norm) {
    pthread_mutex_lock(&g_master.lock);
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        if (!g_master.clients[i].connected) continue;
        cm_layout_t l = g_master.clients[i].layout;
        bool hit = false;
        int pos = 0;
        switch (l.edge) {
            case CM_EDGE_RIGHT:
                if ((int)pt.x >= g_master.screen_w - 1) { hit = true; pos = (int)pt.y; }
                break;
            case CM_EDGE_LEFT:
                if ((int)pt.x <= 0) { hit = true; pos = (int)pt.y; }
                break;
            case CM_EDGE_BOTTOM:
                if ((int)pt.y >= g_master.screen_h - 1) { hit = true; pos = (int)pt.x; }
                break;
            case CM_EDGE_TOP:
                if ((int)pt.y <= 0) { hit = true; pos = (int)pt.x; }
                break;
        }
        if (!hit) continue;

        int32_t norm = 0;
        if (cm_layout_master_to_client_norm(&l, g_master.screen_w, g_master.screen_h,
                                            g_master.clients[i].screen_w, g_master.clients[i].screen_h,
                                            pos, &norm)) {
            if (out_slot) *out_slot = i;
            if (out_sock) *out_sock = g_master.clients[i].sock;
            if (out_edge) *out_edge = l.edge;
            if (out_norm) *out_norm = norm;
            pthread_mutex_unlock(&g_master.lock);
            return true;
        }
    }
    pthread_mutex_unlock(&g_master.lock);
    return false;
}

static void mac_master_drop_active_client(cm_socket_t sock) {
    atomic_store(&g_master.active_client, -1);
    CGAssociateMouseAndMouseCursorPosition(true);
    CGDisplayShowCursor(CGMainDisplayID());
    if (sock != CM_INVALID_SOCKET) {
        cm_tcp_close(sock);
    }
    printf("[master] Send failed -> Focus restored to Master\n");
    fflush(stdout);
}

static CGEventRef mac_event_tap_cb(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *refcon) {
    (void)proxy;
    (void)refcon;

    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        if (g_master.tap) {
            CGEventTapEnable(g_master.tap, true);
        }
        return event;
    }

    if (atomic_load(&g_master.active_client) < 0) {
        if (type == kCGEventMouseMoved || type == kCGEventLeftMouseDragged ||
            type == kCGEventRightMouseDragged || type == kCGEventOtherMouseDragged) {
            CGPoint pt = CGEventGetLocation(event);
            int slot = -1;
            cm_socket_t sock = CM_INVALID_SOCKET;
            cm_edge_t hit_edge = CM_EDGE_RIGHT;
            int32_t norm = 0;
            if (master_hit_edge(pt, &slot, &sock, &hit_edge, &norm) && sock != CM_INVALID_SOCKET) {
                atomic_store(&g_master.active_client, slot);
                atomic_store(&g_master.skip_warp_moves, 1);
                CGAssociateMouseAndMouseCursorPosition(false);
                CGDisplayHideCursor(CGMainDisplayID());
                CGWarpMouseCursorPosition(CGPointMake((CGFloat)(g_master.screen_w - 1), (CGFloat)(g_master.screen_h - 1)));
                cm_event_t evt = {
                    .type = CM_EVT_FOCUS,
                    .code = (uint16_t)hit_edge,
                    .x = 1,
                    .y = norm
                };
                if (!cm_send_event(sock, &evt)) {
                    mac_master_drop_active_client(sock);
                    return event;
                }

                mac_sync_clipboard_to_peer(sock);

                printf("[master] Focus -> Client #%d\n", slot + 2);
                fflush(stdout);
                return NULL;
            }
        }
        return event;
    }

    cm_socket_t sock = master_get_active_sock();
    if (sock == CM_INVALID_SOCKET) {
        CGAssociateMouseAndMouseCursorPosition(true);
        CGDisplayShowCursor(CGMainDisplayID());
        return event;
    }

    /* Focused on Client: capture & suppress local events */
    switch (type) {
        case kCGEventMouseMoved:
        case kCGEventLeftMouseDragged:
        case kCGEventRightMouseDragged:
        case kCGEventOtherMouseDragged: {
            int32_t dx = (int32_t)CGEventGetIntegerValueField(event, kCGMouseEventDeltaX);
            int32_t dy = (int32_t)CGEventGetIntegerValueField(event, kCGMouseEventDeltaY);
            if (atomic_load(&g_master.skip_warp_moves) > 0 &&
                (dx > 100 || dx < -100 || dy > 100 || dy < -100)) {
                atomic_fetch_sub(&g_master.skip_warp_moves, 1);
                return NULL;
            }
            atomic_store(&g_master.skip_warp_moves, 0);
            if (dx != 0 || dy != 0) {
                cm_event_t evt = { .type = CM_EVT_MOUSE_MOVE, .x = dx, .y = dy };
                if (!cm_send_event(sock, &evt)) {
                    mac_master_drop_active_client(sock);
                    return event;
                }
            }
            return NULL;
        }
        case kCGEventLeftMouseDown:
        case kCGEventLeftMouseUp: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_LEFT, .x = (type == kCGEventLeftMouseDown) ? 1 : 0 };
            if (!cm_send_event(sock, &evt)) {
                mac_master_drop_active_client(sock);
                return event;
            }
            return NULL;
        }
        case kCGEventRightMouseDown:
        case kCGEventRightMouseUp: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_RIGHT, .x = (type == kCGEventRightMouseDown) ? 1 : 0 };
            if (!cm_send_event(sock, &evt)) {
                mac_master_drop_active_client(sock);
                return event;
            }
            return NULL;
        }
        case kCGEventOtherMouseDown:
        case kCGEventOtherMouseUp: {
            int64_t btn_num = CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber);
            cm_mouse_btn_t btn = (btn_num == 3) ? CM_BTN_X1 : (btn_num == 4 ? CM_BTN_X2 : CM_BTN_MIDDLE);
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = (uint16_t)btn, .x = (type == kCGEventOtherMouseDown) ? 1 : 0 };
            if (!cm_send_event(sock, &evt)) {
                mac_master_drop_active_client(sock);
                return event;
            }
            return NULL;
        }
        case kCGEventScrollWheel: {
            int32_t dy = (int32_t)CGEventGetIntegerValueField(event, kCGScrollWheelEventPointDeltaAxis1) * 4;
            int32_t dx = -(int32_t)CGEventGetIntegerValueField(event, kCGScrollWheelEventPointDeltaAxis2) * 4;
            if (dx != 0 || dy != 0) {
                cm_event_t evt = { .type = CM_EVT_MOUSE_WHEEL, .x = dx, .y = dy };
                if (!cm_send_event(sock, &evt)) {
                    mac_master_drop_active_client(sock);
                    return event;
                }
            }
            return NULL;
        }
        case kCGEventKeyDown:
        case kCGEventKeyUp: {
            CGKeyCode vk = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
            CGEventFlags flags = CGEventGetFlags(event);
            bool down = (type == kCGEventKeyDown);

            /* Panic hotkey: Ctrl + Option + Shift + Esc */
            if (down && vk == 0x35 &&
                (flags & kCGEventFlagMaskControl) &&
                (flags & kCGEventFlagMaskAlternate) &&
                (flags & kCGEventFlagMaskShift)) {
                atomic_store(&g_master.active_client, -1);
                CGAssociateMouseAndMouseCursorPosition(true);
                CGDisplayShowCursor(CGMainDisplayID());
                printf("[master] Panic hotkey -> Focus restored to Master\n");
                fflush(stdout);
                return NULL;
            }

            cm_key_t key = mac_vk_to_cm(vk);
            if (key != CM_KEY_NONE) {
                uint16_t code = cm_key_apply_swap((uint16_t)key, g_master.swap_cmd_ctrl);
                cm_event_t evt = { .type = CM_EVT_KEY, .code = code, .x = down ? 1 : 0 };
                if (!cm_send_event(sock, &evt)) {
                    mac_master_drop_active_client(sock);
                    return event;
                }
            }
            return NULL;
        }
        case kCGEventFlagsChanged: {
            CGKeyCode vk = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
            CGEventFlags flags = CGEventGetFlags(event);
            cm_key_t key = mac_vk_to_cm(vk);
            if (key != CM_KEY_NONE) {
                bool down = false;
                if (key == CM_KEY_LSHIFT || key == CM_KEY_RSHIFT) down = (flags & kCGEventFlagMaskShift) != 0;
                else if (key == CM_KEY_LCTRL || key == CM_KEY_RCTRL) down = (flags & kCGEventFlagMaskControl) != 0;
                else if (key == CM_KEY_LALT || key == CM_KEY_RALT) down = (flags & kCGEventFlagMaskAlternate) != 0;
                else if (key == CM_KEY_LSUPER || key == CM_KEY_RSUPER) down = (flags & kCGEventFlagMaskCommand) != 0;
                uint16_t code = cm_key_apply_swap((uint16_t)key, g_master.swap_cmd_ctrl);
                cm_event_t evt = { .type = CM_EVT_KEY, .code = code, .x = down ? 1 : 0 };
                if (!cm_send_event(sock, &evt)) {
                    mac_master_drop_active_client(sock);
                    return event;
                }
            }
            return NULL;
        }
        default:
            break;
    }
    return event;
}

typedef struct {
    int slot;
    cm_socket_t sock;
} mac_recv_ctx_t;

static void *master_client_recv_thread(void *arg) {
    mac_recv_ctx_t *ctx = (mac_recv_ctx_t *)arg;
    int slot = ctx->slot;
    cm_socket_t sock = ctx->sock;
    free(ctx);

    cm_event_t evt;
    while (cm_recv_event(sock, &evt)) {
        if (evt.type == CM_EVT_FOCUS && evt.x == 0) {
            cm_layout_t cur_l = { .edge = CM_EDGE_RIGHT, .edge_offset = 0, .client_scale = 100 };
            int pw = 0, ph = 0;
            pthread_mutex_lock(&g_master.lock);
            cur_l = g_master.clients[slot].layout;
            pw = g_master.clients[slot].screen_w;
            ph = g_master.clients[slot].screen_h;
            pthread_mutex_unlock(&g_master.lock);

            int32_t mapped = cm_layout_client_norm_to_master_px(
                &cur_l, g_master.screen_w, g_master.screen_h, pw, ph, evt.y);
            int32_t rx = g_master.screen_w / 2;
            int32_t ry = g_master.screen_h / 2;
            switch (cur_l.edge) {
                case CM_EDGE_RIGHT:
                    rx = g_master.screen_w - 4;
                    ry = mapped;
                    break;
                case CM_EDGE_LEFT:
                    rx = 3;
                    ry = mapped;
                    break;
                case CM_EDGE_BOTTOM:
                    rx = mapped;
                    ry = g_master.screen_h - 4;
                    break;
                case CM_EDGE_TOP:
                    rx = mapped;
                    ry = 3;
                    break;
            }
            CGAssociateMouseAndMouseCursorPosition(true);
            CGDisplayShowCursor(CGMainDisplayID());
            CGWarpMouseCursorPosition(CGPointMake((CGFloat)rx, (CGFloat)ry));
            atomic_store(&g_master.active_client, -1);
            printf("[master] Focus <- Master\n");
            fflush(stdout);
        } else if (evt.type == CM_EVT_SCREEN_INFO && evt.x > 0 && evt.y > 0) {
            pthread_mutex_lock(&g_master.lock);
            if (g_master.clients[slot].connected && g_master.clients[slot].sock == sock) {
                g_master.clients[slot].screen_w = evt.x;
                g_master.clients[slot].screen_h = evt.y;
            }
            pthread_mutex_unlock(&g_master.lock);
            printf("[master] Client #%d screen: %dx%d\n", slot + 2, evt.x, evt.y);
            fflush(stdout);
        } else if (evt.type == CM_EVT_CLIPBOARD && evt.x > 0) {
            char *clip = NULL;
            if (cm_recv_clipboard(sock, (uint32_t)evt.x, &clip) && clip) {
                mac_set_clipboard_utf8(clip);
                free(clip);
            }
        } else if (evt.type == CM_EVT_CLIPBOARD_FILE && evt.code > 0 && evt.x > 0) {
            char cache_dir[256];
            char saved_path[1024];
            mac_get_file_cache_dir(cache_dir, sizeof(cache_dir));
            if (cm_recv_clipboard_file(sock, evt.code, (uint32_t)evt.x,
                                       cache_dir, saved_path, sizeof(saved_path))) {
                mac_set_clipboard_file_and_track(saved_path);
            }
        }
    }

    char ip_copy[64] = { 0 };
    pthread_mutex_lock(&g_master.lock);
    if (g_master.clients[slot].sock == sock) {
        snprintf(ip_copy, sizeof(ip_copy), "%s", g_master.clients[slot].ip);
        g_master.clients[slot].connected = false;
        g_master.clients[slot].sock = CM_INVALID_SOCKET;
        g_master.clients[slot].screen_w = 0;
        g_master.clients[slot].screen_h = 0;
        g_master.clients[slot].ip[0] = '\0';
    }
    pthread_mutex_unlock(&g_master.lock);

    cm_tcp_close(sock);
    int expected = slot;
    if (atomic_compare_exchange_strong(&g_master.active_client, &expected, -1)) {
        CGAssociateMouseAndMouseCursorPosition(true);
        CGDisplayShowCursor(CGMainDisplayID());
    }
    printf("[master] Client #%d disconnected (%s)\n", slot + 2, ip_copy[0] ? ip_copy : "unknown");
    fflush(stdout);
    return NULL;
}

int cm_platform_master_add_client(cm_socket_t sock, const char *ip, const cm_layout_t *layout) {
    cm_layout_t l = *layout;
    cm_layout_normalize(&l);

    int slot = -1;
    pthread_mutex_lock(&g_master.lock);
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        if (!g_master.clients[i].connected) {
            slot = i;
            g_master.clients[i].connected = true;
            g_master.clients[i].sock = sock;
            snprintf(g_master.clients[i].ip, sizeof(g_master.clients[i].ip), "%s", ip ? ip : "");
            g_master.clients[i].screen_w = 0;
            g_master.clients[i].screen_h = 0;
            g_master.clients[i].layout = l;
            break;
        }
    }
    pthread_mutex_unlock(&g_master.lock);

    if (slot < 0) return -1;

    mac_recv_ctx_t *ctx = (mac_recv_ctx_t *)malloc(sizeof(mac_recv_ctx_t));
    if (!ctx) {
        pthread_mutex_lock(&g_master.lock);
        g_master.clients[slot].connected = false;
        g_master.clients[slot].sock = CM_INVALID_SOCKET;
        pthread_mutex_unlock(&g_master.lock);
        return -1;
    }
    ctx->slot = slot;
    ctx->sock = sock;

    pthread_t tid;
    if (pthread_create(&tid, NULL, master_client_recv_thread, ctx) == 0) {
        pthread_detach(tid);
    } else {
        free(ctx);
        pthread_mutex_lock(&g_master.lock);
        g_master.clients[slot].connected = false;
        g_master.clients[slot].sock = CM_INVALID_SOCKET;
        pthread_mutex_unlock(&g_master.lock);
        return -1;
    }
    return slot;
}

void cm_platform_master_start(bool swap_cmd_ctrl) {
    atomic_store(&g_master.active_client, -1);
    g_master.swap_cmd_ctrl = swap_cmd_ctrl;
    cm_platform_get_screen_size(&g_master.screen_w, &g_master.screen_h);
    g_master.run_loop = CFRunLoopGetCurrent();

    CGEventMask mask =
        CGEventMaskBit(kCGEventMouseMoved) |
        CGEventMaskBit(kCGEventLeftMouseDown) | CGEventMaskBit(kCGEventLeftMouseUp) |
        CGEventMaskBit(kCGEventLeftMouseDragged) |
        CGEventMaskBit(kCGEventRightMouseDown) | CGEventMaskBit(kCGEventRightMouseUp) |
        CGEventMaskBit(kCGEventRightMouseDragged) |
        CGEventMaskBit(kCGEventOtherMouseDown) | CGEventMaskBit(kCGEventOtherMouseUp) |
        CGEventMaskBit(kCGEventOtherMouseDragged) |
        CGEventMaskBit(kCGEventScrollWheel) |
        CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventKeyUp) |
        CGEventMaskBit(kCGEventFlagsChanged);

    g_master.tap = CGEventTapCreate(
        kCGHIDEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault,
        mask, mac_event_tap_cb, NULL);
    if (!g_master.tap) {
        g_master.tap = CGEventTapCreate(
            kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault,
            mask, mac_event_tap_cb, NULL);
    }

    if (!g_master.tap) {
        fprintf(stderr,
            "[master] Failed to create CGEventTap.\n"
            "Grant Accessibility & Input Monitoring permissions in System Settings -> Privacy & Security.\n");
        g_master.run_loop = NULL;
        return;
    }

    CFRunLoopSourceRef source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, g_master.tap, 0);
    CFRunLoopAddSource(g_master.run_loop, source, kCFRunLoopCommonModes);
    CGEventTapEnable(g_master.tap, true);

    printf("[master] Active (move cursor to screen edge; panic hotkey: Ctrl+Option+Shift+Esc)\n");
    fflush(stdout);

    CFRunLoopRun();

    CGAssociateMouseAndMouseCursorPosition(true);
    CGDisplayShowCursor(CGMainDisplayID());
    CGEventTapEnable(g_master.tap, false);
    CFRunLoopRemoveSource(g_master.run_loop, source, kCFRunLoopCommonModes);
    CFRelease(source);
    CFRelease(g_master.tap);
    g_master.tap = NULL;
    g_master.run_loop = NULL;
    atomic_store(&g_master.active_client, -1);
}

void cm_platform_stop_master(void) {
    pthread_mutex_lock(&g_master.lock);
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        if (g_master.clients[i].connected && g_master.clients[i].sock != CM_INVALID_SOCKET) {
            cm_tcp_close(g_master.clients[i].sock);
        }
    }
    pthread_mutex_unlock(&g_master.lock);

    CFRunLoopRef rl = g_master.run_loop;
    if (rl) {
        CFRunLoopStop(rl);
    }
}

void cm_platform_on_sleep_wake(void) {
    /* Restore local cursor & focus immediately */
    atomic_store(&g_master.active_client, -1);
    CGAssociateMouseAndMouseCursorPosition(true);
    CGDisplayShowCursor(CGMainDisplayID());

    /* Reset any stuck client-side input/cursor state */
    mac_release_held_modifiers();
    g_client.btn_left = false;
    g_client.btn_right = false;
    g_client.btn_middle = false;
    g_client.cursor_hidden = false;

    /* Close stale Master client sockets so half-open Wi-Fi sessions don't linger */
    pthread_mutex_lock(&g_master.lock);
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        if (g_master.clients[i].connected && g_master.clients[i].sock != CM_INVALID_SOCKET) {
            cm_tcp_close(g_master.clients[i].sock);
        }
    }
    pthread_mutex_unlock(&g_master.lock);
}

#endif /* __APPLE__ */
