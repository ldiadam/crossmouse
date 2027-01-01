#ifdef _WIN32

#include "platform.h"
#include "app.h"
#include "keymap.h"
#include "service_win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#define WM_APP_RETURN_FOCUS (WM_APP + 1)

typedef struct {
    cm_key_t cm;
    WORD vk;
    bool extended;
} win_key_entry_t;

static const win_key_entry_t g_win_keymap[] = {
    { CM_KEY_A, 'A', false }, { CM_KEY_B, 'B', false }, { CM_KEY_C, 'C', false },
    { CM_KEY_D, 'D', false }, { CM_KEY_E, 'E', false }, { CM_KEY_F, 'F', false },
    { CM_KEY_G, 'G', false }, { CM_KEY_H, 'H', false }, { CM_KEY_I, 'I', false },
    { CM_KEY_J, 'J', false }, { CM_KEY_K, 'K', false }, { CM_KEY_L, 'L', false },
    { CM_KEY_M, 'M', false }, { CM_KEY_N, 'N', false }, { CM_KEY_O, 'O', false },
    { CM_KEY_P, 'P', false }, { CM_KEY_Q, 'Q', false }, { CM_KEY_R, 'R', false },
    { CM_KEY_S, 'S', false }, { CM_KEY_T, 'T', false }, { CM_KEY_U, 'U', false },
    { CM_KEY_V, 'V', false }, { CM_KEY_W, 'W', false }, { CM_KEY_X, 'X', false },
    { CM_KEY_Y, 'Y', false }, { CM_KEY_Z, 'Z', false },

    { CM_KEY_1, '1', false }, { CM_KEY_2, '2', false }, { CM_KEY_3, '3', false },
    { CM_KEY_4, '4', false }, { CM_KEY_5, '5', false }, { CM_KEY_6, '6', false },
    { CM_KEY_7, '7', false }, { CM_KEY_8, '8', false }, { CM_KEY_9, '9', false },
    { CM_KEY_0, '0', false },

    { CM_KEY_ENTER,     VK_RETURN,  false },
    { CM_KEY_ESC,       VK_ESCAPE,  false },
    { CM_KEY_BACKSPACE, VK_BACK,    false },
    { CM_KEY_TAB,       VK_TAB,     false },
    { CM_KEY_SPACE,     VK_SPACE,   false },

    { CM_KEY_MINUS,      VK_OEM_MINUS,  false },
    { CM_KEY_EQUAL,      VK_OEM_PLUS,   false },
    { CM_KEY_LBRACKET,   VK_OEM_4,      false },
    { CM_KEY_RBRACKET,   VK_OEM_6,      false },
    { CM_KEY_BACKSLASH,  VK_OEM_5,      false },
    { CM_KEY_SEMICOLON,  VK_OEM_1,      false },
    { CM_KEY_APOSTROPHE, VK_OEM_7,      false },
    { CM_KEY_GRAVE,      VK_OEM_3,      false },
    { CM_KEY_COMMA,      VK_OEM_COMMA,  false },
    { CM_KEY_DOT,        VK_OEM_PERIOD, false },
    { CM_KEY_SLASH,      VK_OEM_2,      false },
    { CM_KEY_CAPSLOCK,   VK_CAPITAL,    false },

    { CM_KEY_F1,  VK_F1,  false }, { CM_KEY_F2,  VK_F2,  false },
    { CM_KEY_F3,  VK_F3,  false }, { CM_KEY_F4,  VK_F4,  false },
    { CM_KEY_F5,  VK_F5,  false }, { CM_KEY_F6,  VK_F6,  false },
    { CM_KEY_F7,  VK_F7,  false }, { CM_KEY_F8,  VK_F8,  false },
    { CM_KEY_F9,  VK_F9,  false }, { CM_KEY_F10, VK_F10, false },
    { CM_KEY_F11, VK_F11, false }, { CM_KEY_F12, VK_F12, false },

    { CM_KEY_HOME,     VK_HOME,   true },
    { CM_KEY_PAGEUP,   VK_PRIOR,  true },
    { CM_KEY_DELETE,   VK_DELETE, true },
    { CM_KEY_END,      VK_END,    true },
    { CM_KEY_PAGEDOWN, VK_NEXT,   true },
    { CM_KEY_RIGHT,    VK_RIGHT,  true },
    { CM_KEY_LEFT,     VK_LEFT,   true },
    { CM_KEY_DOWN,     VK_DOWN,   true },
    { CM_KEY_UP,       VK_UP,     true },

    { CM_KEY_LCTRL,  VK_LCONTROL, false },
    { CM_KEY_LSHIFT, VK_LSHIFT,   false },
    { CM_KEY_LALT,   VK_LMENU,    false },
    { CM_KEY_LSUPER, VK_LWIN,     true  },
    { CM_KEY_RCTRL,  VK_RCONTROL, true  },
    { CM_KEY_RSHIFT, VK_RSHIFT,   false },
    { CM_KEY_RALT,   VK_RMENU,    true  },
    { CM_KEY_RSUPER, VK_RWIN,     true  }
};

static const win_key_entry_t *find_by_cm(uint16_t cm) {
    size_t count = sizeof(g_win_keymap) / sizeof(g_win_keymap[0]);
    for (size_t i = 0; i < count; i++) {
        if ((uint16_t)g_win_keymap[i].cm == cm) {
            return &g_win_keymap[i];
        }
    }
    return NULL;
}

static cm_key_t vk_to_cm(DWORD vk) {
    if (vk == VK_CONTROL) return CM_KEY_LCTRL;
    if (vk == VK_SHIFT)   return CM_KEY_LSHIFT;
    if (vk == VK_MENU)    return CM_KEY_LALT;

    size_t count = sizeof(g_win_keymap) / sizeof(g_win_keymap[0]);
    for (size_t i = 0; i < count; i++) {
        if (g_win_keymap[i].vk == (WORD)vk) {
            return g_win_keymap[i].cm;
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

/* Switch current thread to the active input desktop (enables UAC Secure Desktop & Lock Screen
 * when running as SYSTEM in Service mode; harmless no-op in Portable mode). */
static bool win_sync_input_desktop(void) {
    HDESK input_desk = OpenInputDesktop(0, FALSE, GENERIC_ALL);
    if (!input_desk) {
        input_desk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS);
    }
    if (!input_desk) return false;

    HDESK cur_desk = GetThreadDesktop(GetCurrentThreadId());
    wchar_t in_name[128] = { 0 };
    wchar_t cur_name[128] = { 0 };
    DWORD needed = 0;

    bool in_ok = GetUserObjectInformationW(input_desk, UOI_NAME, in_name, sizeof(in_name), &needed) != 0;
    bool cur_ok = cur_desk &&
        GetUserObjectInformationW(cur_desk, UOI_NAME, cur_name, sizeof(cur_name), &needed) != 0;

    bool switched = false;
    if (in_ok && (!cur_ok || _wcsicmp(in_name, cur_name) != 0)) {
        if (SetThreadDesktop(input_desk)) {
            switched = true;
        }
    }
    CloseDesktop(input_desk);
    return switched;
}

/* ---------------- Client State ---------------- */

static struct {
    int screen_w;
    int screen_h;
    int32_t cur_x;
    int32_t cur_y;
    cm_edge_t return_edge;
    bool swap_cmd_ctrl;
    ULONGLONG enter_tick_ms;
    uint8_t held_mods;
} g_client;

static const uint16_t g_mod_keys[8] = {
    CM_KEY_LSHIFT, CM_KEY_RSHIFT, CM_KEY_LCTRL, CM_KEY_RCTRL,
    CM_KEY_LALT, CM_KEY_RALT, CM_KEY_LSUPER, CM_KEY_RSUPER
};

static int mod_bit_index(uint16_t code) {
    for (int i = 0; i < 8; i++) {
        if (g_mod_keys[i] == code) return i;
    }
    return -1;
}

static void win_send_vk(uint16_t cm_code, bool down) {
    const win_key_entry_t *entry = find_by_cm(cm_code);
    if (!entry) return;
    INPUT in;
    ZeroMemory(&in, sizeof(in));
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = entry->vk;
    in.ki.wScan = (WORD)MapVirtualKeyW(entry->vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) |
                    (entry->extended ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &in, sizeof(in));
}

static void win_release_held_modifiers(void) {
    for (int i = 0; i < 8; i++) {
        if (g_client.held_mods & (1u << i)) {
            win_send_vk(g_mod_keys[i], false);
        }
    }
    g_client.held_mods = 0;
}

static bool win_get_clipboard_utf8(char **out_text, size_t *out_len) {
    *out_text = NULL;
    *out_len = 0;
    if (!OpenClipboard(NULL)) return false;

    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t *wstr = (const wchar_t *)GlobalLock(h);
        if (wstr) {
            int bytes = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, NULL, 0, NULL, NULL);
            if (bytes > 1 && (size_t)(bytes - 1) <= CM_CLIPBOARD_MAX) {
                char *buf = (char *)malloc((size_t)bytes);
                if (buf) {
                    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, buf, bytes, NULL, NULL);
                    *out_text = buf;
                    *out_len = (size_t)(bytes - 1);
                }
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return *out_text != NULL;
}

static void win_set_clipboard_utf8(const char *text) {
    if (!text) return;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (wlen <= 0) return;

    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)wlen * sizeof(wchar_t));
    if (!hmem) return;

    wchar_t *dst = (wchar_t *)GlobalLock(hmem);
    if (!dst) {
        GlobalFree(hmem);
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, text, -1, dst, wlen);
    GlobalUnlock(hmem);

    if (OpenClipboard(NULL)) {
        EmptyClipboard();
        if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
            GlobalFree(hmem);
        }
        CloseClipboard();
    } else {
        GlobalFree(hmem);
    }
}

static char g_win_last_file[1024] = { 0 };
static uint64_t g_win_last_fsize = 0;
static uint64_t g_win_last_fmtime = 0;

static void win_get_file_cache_dir(char *out, size_t out_len) {
    if (cm_config_is_service_mode()) {
        char base[480];
        if (cm_service_get_data_dir(base, sizeof(base))) {
            cm_service_ensure_data_dir();
            snprintf(out, out_len, "%s\\Files", base);
            wchar_t wdir[512];
            MultiByteToWideChar(CP_UTF8, 0, out, -1, wdir, 512);
            CreateDirectoryW(wdir, NULL);
            return;
        }
    }
    const char *tmp = getenv("TEMP");
    if (!tmp || !tmp[0]) tmp = getenv("TMP");
    if (!tmp || !tmp[0]) tmp = ".";
    snprintf(out, out_len, "%s\\CrossMouseFiles", tmp);
    wchar_t wdir[512];
    MultiByteToWideChar(CP_UTF8, 0, out, -1, wdir, 512);
    CreateDirectoryW(wdir, NULL);
}

static bool win_try_send_clipboard_file(cm_socket_t sock) {
    int max_mb = cm_app_get_max_file_mb();
    if (max_mb <= 0) return false;

    if (!OpenClipboard(NULL)) return false;
    HDROP hdrop = (HDROP)GetClipboardData(CF_HDROP);
    wchar_t wpath[1024] = { 0 };
    bool got = false;
    if (hdrop && DragQueryFileW(hdrop, 0xFFFFFFFF, NULL, 0) >= 1) {
        if (DragQueryFileW(hdrop, 0, wpath, 1024) > 0) {
            got = true;
        }
    }
    CloseClipboard();
    if (!got) return false;

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(wpath, GetFileExInfoStandard, &fad)) return false;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;

    uint64_t fsize = ((uint64_t)fad.nFileSizeHigh << 32) | (uint64_t)fad.nFileSizeLow;
    uint64_t fmtime = ((uint64_t)fad.ftLastWriteTime.dwHighDateTime << 32) |
                      (uint64_t)fad.ftLastWriteTime.dwLowDateTime;
    uint64_t max_bytes = (uint64_t)max_mb * 1024ULL * 1024ULL;
    if (fsize == 0 || fsize > max_bytes) {
        if (fsize > max_bytes) {
            printf("[file] Skipped file (%.1f MB > %d MB limit)\n",
                   (double)fsize / (1024.0 * 1024.0), max_mb);
            fflush(stdout);
        }
        return false;
    }

    char path_utf8[1024];
    if (WideCharToMultiByte(CP_UTF8, 0, wpath, -1, path_utf8, sizeof(path_utf8), NULL, NULL) <= 0) {
        return false;
    }

    if (strcmp(path_utf8, g_win_last_file) == 0 &&
        fsize == g_win_last_fsize &&
        fmtime == g_win_last_fmtime) {
        return true; /* Already synced this exact file */
    }

    const char *base = strrchr(path_utf8, '\\');
    base = base ? (base + 1) : path_utf8;

    snprintf(g_win_last_file, sizeof(g_win_last_file), "%s", path_utf8);
    g_win_last_fsize = fsize;
    g_win_last_fmtime = fmtime;

    return cm_send_clipboard_file_async(sock, path_utf8, base, (uint32_t)fsize);
}

static void win_set_clipboard_file(const char *path_utf8) {
    if (!path_utf8 || !path_utf8[0]) return;
    wchar_t wpath[1024];
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path_utf8, -1, wpath, 1024);
    if (wlen <= 1) return;

    /* Record as last synced so we don't bounce it right back */
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(wpath, GetFileExInfoStandard, &fad)) {
        snprintf(g_win_last_file, sizeof(g_win_last_file), "%s", path_utf8);
        g_win_last_fsize = ((uint64_t)fad.nFileSizeHigh << 32) | (uint64_t)fad.nFileSizeLow;
        g_win_last_fmtime = ((uint64_t)fad.ftLastWriteTime.dwHighDateTime << 32) |
                            (uint64_t)fad.ftLastWriteTime.dwLowDateTime;
    }

    /* DROPFILES header + path + double null terminator */
    SIZE_T bytes = sizeof(DROPFILES) + ((SIZE_T)wlen + 1) * sizeof(wchar_t);
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!hmem) return;
    DROPFILES *df = (DROPFILES *)GlobalLock(hmem);
    if (!df) {
        GlobalFree(hmem);
        return;
    }
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    memcpy((uint8_t *)df + sizeof(DROPFILES), wpath, (SIZE_T)wlen * sizeof(wchar_t));
    GlobalUnlock(hmem);

    if (OpenClipboard(NULL)) {
        EmptyClipboard();
        if (!SetClipboardData(CF_HDROP, hmem)) {
            GlobalFree(hmem);
        }
        CloseClipboard();
    } else {
        GlobalFree(hmem);
    }
}

static void win_sync_clipboard_to_peer(cm_socket_t sock) {
    if (win_try_send_clipboard_file(sock)) {
        return;
    }
    char *clip = NULL;
    size_t clip_len = 0;
    if (win_get_clipboard_utf8(&clip, &clip_len)) {
        cm_send_clipboard(sock, clip, clip_len);
        free(clip);
    }
}

bool cm_platform_init(void) {
    SetProcessDPIAware();
    return true;
}

void cm_platform_shutdown(void) {
}

bool cm_platform_get_screen_size(int *width, int *height) {
    if (width) {
        *width = GetSystemMetrics(SM_CXSCREEN);
    }
    if (height) {
        *height = GetSystemMetrics(SM_CYSCREEN);
    }
    return true;
}

void cm_platform_client_reset(bool swap_cmd_ctrl) {
    win_release_held_modifiers();
    cm_platform_get_screen_size(&g_client.screen_w, &g_client.screen_h);
    g_client.cur_x = g_client.screen_w / 2;
    g_client.cur_y = g_client.screen_h / 2;
    g_client.return_edge = CM_EDGE_LEFT;
    g_client.swap_cmd_ctrl = swap_cmd_ctrl;
    g_client.held_mods = 0;
}

static void win_move_abs(int32_t x, int32_t y) {
    INPUT in;
    ZeroMemory(&in, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dx = (LONG)(((int64_t)x * 65535) / (g_client.screen_w > 1 ? g_client.screen_w - 1 : 1));
    in.mi.dy = (LONG)(((int64_t)y * 65535) / (g_client.screen_h > 1 ? g_client.screen_h - 1 : 1));
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    SendInput(1, &in, sizeof(in));
}

void cm_platform_inject_event(cm_socket_t sock, const cm_event_t *evt) {
    static ULONGLONG last_desk_check = 0;
    ULONGLONG now = GetTickCount64();
    if (evt->type == CM_EVT_FOCUS || now - last_desk_check >= 100) {
        last_desk_check = now;
        win_sync_input_desktop();
    }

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
                g_client.enter_tick_ms = GetTickCount64();
                win_move_abs(g_client.cur_x, g_client.cur_y);
            }
            break;
        }
        case CM_EVT_MOUSE_MOVE: {
            g_client.cur_x += evt->x;
            g_client.cur_y += evt->y;

            bool leave = false;
            int32_t norm = 0;
            if (GetTickCount64() - g_client.enter_tick_ms >= 250) {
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
            win_move_abs(g_client.cur_x, g_client.cur_y);

            if (leave) {
                win_release_held_modifiers();
                win_move_abs(g_client.screen_w - 1, g_client.screen_h - 1);

                cm_event_t ret = {
                    .type = CM_EVT_FOCUS,
                    .code = (uint16_t)g_client.return_edge,
                    .x = 0,
                    .y = norm
                };
                cm_send_event(sock, &ret);

                win_sync_clipboard_to_peer(sock);
            }
            break;
        }
        case CM_EVT_MOUSE_BTN: {
            INPUT in;
            ZeroMemory(&in, sizeof(in));
            in.type = INPUT_MOUSE;
            bool down = (evt->x != 0);
            switch ((cm_mouse_btn_t)evt->code) {
                case CM_BTN_LEFT:
                    in.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
                    break;
                case CM_BTN_RIGHT:
                    in.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
                    break;
                case CM_BTN_MIDDLE:
                    in.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
                    break;
                case CM_BTN_X1:
                    in.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
                    in.mi.mouseData = XBUTTON1;
                    break;
                case CM_BTN_X2:
                    in.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
                    in.mi.mouseData = XBUTTON2;
                    break;
            }
            if (in.mi.dwFlags != 0) {
                SendInput(1, &in, sizeof(in));
            }
            break;
        }
        case CM_EVT_MOUSE_WHEEL: {
            INPUT in;
            if (evt->y != 0) {
                ZeroMemory(&in, sizeof(in));
                in.type = INPUT_MOUSE;
                in.mi.dwFlags = MOUSEEVENTF_WHEEL;
                in.mi.mouseData = (DWORD)evt->y;
                SendInput(1, &in, sizeof(in));
            }
            if (evt->x != 0) {
                ZeroMemory(&in, sizeof(in));
                in.type = INPUT_MOUSE;
                in.mi.dwFlags = MOUSEEVENTF_HWHEEL;
                in.mi.mouseData = (DWORD)evt->x;
                SendInput(1, &in, sizeof(in));
            }
            break;
        }
        case CM_EVT_KEY: {
            uint16_t code = cm_key_apply_swap(evt->code, g_client.swap_cmd_ctrl);
            bool down = (evt->x != 0);
            int mb = mod_bit_index(code);
            if (mb >= 0) {
                if (down) g_client.held_mods |= (uint8_t)(1u << mb);
                else g_client.held_mods &= (uint8_t)~(1u << mb);
            }
            win_send_vk(code, down);
            break;
        }
        case CM_EVT_CLIPBOARD: {
            if (evt->x > 0) {
                char *clip = NULL;
                if (cm_recv_clipboard(sock, (uint32_t)evt->x, &clip) && clip) {
                    win_set_clipboard_utf8(clip);
                    free(clip);
                }
            }
            break;
        }
        case CM_EVT_CLIPBOARD_FILE: {
            if (evt->code > 0 && evt->x > 0) {
                char cache_dir[512];
                char saved_path[1024];
                win_get_file_cache_dir(cache_dir, sizeof(cache_dir));
                if (cm_recv_clipboard_file(sock, evt->code, (uint32_t)evt->x,
                                           cache_dir, saved_path, sizeof(saved_path))) {
                    win_set_clipboard_file(saved_path);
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
} win_master_client_t;

static struct {
    CRITICAL_SECTION lock;
    bool lock_init;
    win_master_client_t clients[CM_MAX_CLIENTS];
    volatile LONG active_client; /* -1 = Master, 0..CM_MAX_CLIENTS-1 = client slot */
    bool swap_cmd_ctrl;
    int screen_w;
    int screen_h;
    int center_x;
    int center_y;
    DWORD main_thread_id;
    HHOOK mouse_hook;
    HHOOK kbd_hook;
} g_master;

static void master_ensure_lock(void) {
    if (!g_master.lock_init) {
        InitializeCriticalSection(&g_master.lock);
        g_master.lock_init = true;
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            g_master.clients[i].sock = CM_INVALID_SOCKET;
        }
        g_master.active_client = -1;
    }
}

static cm_socket_t master_get_active_sock(void) {
    LONG idx = InterlockedCompareExchange(&g_master.active_client, -1, -1);
    if (idx < 0 || idx >= CM_MAX_CLIENTS) return CM_INVALID_SOCKET;
    EnterCriticalSection(&g_master.lock);
    cm_socket_t s = g_master.clients[idx].connected ? g_master.clients[idx].sock : CM_INVALID_SOCKET;
    LeaveCriticalSection(&g_master.lock);
    if (s == CM_INVALID_SOCKET) {
        InterlockedCompareExchange(&g_master.active_client, -1, idx);
    }
    return s;
}

int cm_platform_master_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]) {
    master_ensure_lock();
    int count = 0;
    EnterCriticalSection(&g_master.lock);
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
    LeaveCriticalSection(&g_master.lock);
    return count;
}

void cm_platform_master_update_client_layout(int slot, const cm_layout_t *layout) {
    if (!layout || slot < 0 || slot >= CM_MAX_CLIENTS) return;
    master_ensure_lock();
    cm_layout_t l = *layout;
    cm_layout_normalize(&l);
    EnterCriticalSection(&g_master.lock);
    if (g_master.clients[slot].connected) {
        g_master.clients[slot].layout = l;
    }
    LeaveCriticalSection(&g_master.lock);
}

static bool master_hit_edge(POINT pt, int *out_slot, cm_socket_t *out_sock,
                            cm_edge_t *out_edge, int32_t *out_norm) {
    EnterCriticalSection(&g_master.lock);
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        if (!g_master.clients[i].connected) continue;
        cm_layout_t l = g_master.clients[i].layout;
        bool hit = false;
        int pos = 0;
        switch (l.edge) {
            case CM_EDGE_RIGHT:
                if (pt.x >= g_master.screen_w - 1) { hit = true; pos = pt.y; }
                break;
            case CM_EDGE_LEFT:
                if (pt.x <= 0) { hit = true; pos = pt.y; }
                break;
            case CM_EDGE_BOTTOM:
                if (pt.y >= g_master.screen_h - 1) { hit = true; pos = pt.x; }
                break;
            case CM_EDGE_TOP:
                if (pt.y <= 0) { hit = true; pos = pt.x; }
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
            LeaveCriticalSection(&g_master.lock);
            return true;
        }
    }
    LeaveCriticalSection(&g_master.lock);
    return false;
}

static void win_master_drop_active_client(cm_socket_t sock) {
    InterlockedExchange(&g_master.active_client, -1);
    if (sock != CM_INVALID_SOCKET) {
        cm_tcp_close(sock);
    }
    printf("[master] Send failed -> Focus restored to Master\n");
    fflush(stdout);
}

static LRESULT CALLBACK low_level_mouse_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }

    const MSLLHOOKSTRUCT *info = (const MSLLHOOKSTRUCT *)lParam;
    if (info->flags & LLMHF_INJECTED) {
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }

    LONG active = InterlockedCompareExchange(&g_master.active_client, -1, -1);
    if (active < 0) {
        if (wParam == WM_MOUSEMOVE) {
            int slot = -1;
            cm_socket_t sock = CM_INVALID_SOCKET;
            cm_edge_t hit_edge = CM_EDGE_RIGHT;
            int32_t norm = 0;
            if (master_hit_edge(info->pt, &slot, &sock, &hit_edge, &norm) && sock != CM_INVALID_SOCKET) {
                InterlockedExchange(&g_master.active_client, (LONG)slot);
                SetCursorPos(g_master.center_x, g_master.center_y);
                cm_event_t evt = {
                    .type = CM_EVT_FOCUS,
                    .code = (uint16_t)hit_edge,
                    .x = 1,
                    .y = norm
                };
                if (!cm_send_event(sock, &evt)) {
                    win_master_drop_active_client(sock);
                    return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
                }

                win_sync_clipboard_to_peer(sock);

                printf("[master] Focus -> Client #%d\n", slot + 2);
                fflush(stdout);
                return 1;
            }
        }
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }

    cm_socket_t sock = master_get_active_sock();
    if (sock == CM_INVALID_SOCKET) {
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }

    /* Focused on Client: capture & suppress local mouse */
    bool send_ok = true;
    switch (wParam) {
        case WM_MOUSEMOVE: {
            int32_t dx = (int32_t)(info->pt.x - g_master.center_x);
            int32_t dy = (int32_t)(info->pt.y - g_master.center_y);
            if (dx != 0 || dy != 0) {
                SetCursorPos(g_master.center_x, g_master.center_y);
                cm_event_t evt = { .type = CM_EVT_MOUSE_MOVE, .x = dx, .y = dy };
                send_ok = cm_send_event(sock, &evt);
            }
            break;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_LEFT, .x = (wParam == WM_LBUTTONDOWN) ? 1 : 0 };
            send_ok = cm_send_event(sock, &evt);
            break;
        }
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_RIGHT, .x = (wParam == WM_RBUTTONDOWN) ? 1 : 0 };
            send_ok = cm_send_event(sock, &evt);
            break;
        }
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_MIDDLE, .x = (wParam == WM_MBUTTONDOWN) ? 1 : 0 };
            send_ok = cm_send_event(sock, &evt);
            break;
        }
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP: {
            WORD xbtn = HIWORD(info->mouseData);
            cm_mouse_btn_t btn = (xbtn == XBUTTON2) ? CM_BTN_X2 : CM_BTN_X1;
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = (uint16_t)btn, .x = (wParam == WM_XBUTTONDOWN) ? 1 : 0 };
            send_ok = cm_send_event(sock, &evt);
            break;
        }
        case WM_MOUSEWHEEL: {
            int32_t delta = (int16_t)HIWORD(info->mouseData);
            cm_event_t evt = { .type = CM_EVT_MOUSE_WHEEL, .x = 0, .y = delta };
            send_ok = cm_send_event(sock, &evt);
            break;
        }
        case WM_MOUSEHWHEEL: {
            int32_t delta = (int16_t)HIWORD(info->mouseData);
            cm_event_t evt = { .type = CM_EVT_MOUSE_WHEEL, .x = delta, .y = 0 };
            send_ok = cm_send_event(sock, &evt);
            break;
        }
        default:
            break;
    }
    if (!send_ok) {
        win_master_drop_active_client(sock);
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }
    return 1;
}

static LRESULT CALLBACK low_level_kbd_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(g_master.kbd_hook, nCode, wParam, lParam);
    }

    const KBDLLHOOKSTRUCT *info = (const KBDLLHOOKSTRUCT *)lParam;
    if (info->flags & LLKHF_INJECTED) {
        return CallNextHookEx(g_master.kbd_hook, nCode, wParam, lParam);
    }

    if (InterlockedCompareExchange(&g_master.active_client, -1, -1) < 0) {
        return CallNextHookEx(g_master.kbd_hook, nCode, wParam, lParam);
    }

    bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);

    /* Panic hotkey: Ctrl + Alt + Shift + Esc returns focus to Master */
    if (down && info->vkCode == VK_ESCAPE &&
        (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
        (GetAsyncKeyState(VK_MENU) & 0x8000) &&
        (GetAsyncKeyState(VK_SHIFT) & 0x8000)) {
        InterlockedExchange(&g_master.active_client, -1);
        printf("[master] Panic hotkey -> Focus restored to Master\n");
        fflush(stdout);
        return 1;
    }

    cm_socket_t sock = master_get_active_sock();
    if (sock == CM_INVALID_SOCKET) {
        return CallNextHookEx(g_master.kbd_hook, nCode, wParam, lParam);
    }

    cm_key_t key = vk_to_cm(info->vkCode);
    if (key != CM_KEY_NONE) {
        uint16_t code = cm_key_apply_swap((uint16_t)key, g_master.swap_cmd_ctrl);
        cm_event_t evt = { .type = CM_EVT_KEY, .code = code, .x = down ? 1 : 0 };
        if (!cm_send_event(sock, &evt)) {
            win_master_drop_active_client(sock);
            return CallNextHookEx(g_master.kbd_hook, nCode, wParam, lParam);
        }
    }
    return 1;
}

typedef struct {
    int slot;
    cm_socket_t sock;
} win_recv_ctx_t;

static DWORD WINAPI master_client_recv_thread(LPVOID arg) {
    win_recv_ctx_t *ctx = (win_recv_ctx_t *)arg;
    int slot = ctx->slot;
    cm_socket_t sock = ctx->sock;
    free(ctx);

    cm_event_t evt;
    while (cm_recv_event(sock, &evt)) {
        if (evt.type == CM_EVT_FOCUS && evt.x == 0) {
            DWORD tid = g_master.main_thread_id;
            if (tid != 0) {
                PostThreadMessageW(tid, WM_APP_RETURN_FOCUS, (WPARAM)evt.y, (LPARAM)slot);
            }
        } else if (evt.type == CM_EVT_SCREEN_INFO && evt.x > 0 && evt.y > 0) {
            EnterCriticalSection(&g_master.lock);
            if (g_master.clients[slot].connected && g_master.clients[slot].sock == sock) {
                g_master.clients[slot].screen_w = (int)evt.x;
                g_master.clients[slot].screen_h = (int)evt.y;
            }
            LeaveCriticalSection(&g_master.lock);
            printf("[master] Client #%d screen: %dx%d\n", slot + 2, evt.x, evt.y);
            fflush(stdout);
        } else if (evt.type == CM_EVT_CLIPBOARD && evt.x > 0) {
            char *clip = NULL;
            if (cm_recv_clipboard(sock, (uint32_t)evt.x, &clip) && clip) {
                win_set_clipboard_utf8(clip);
                free(clip);
            }
        } else if (evt.type == CM_EVT_CLIPBOARD_FILE && evt.code > 0 && evt.x > 0) {
            char cache_dir[512];
            char saved_path[1024];
            win_get_file_cache_dir(cache_dir, sizeof(cache_dir));
            if (cm_recv_clipboard_file(sock, evt.code, (uint32_t)evt.x,
                                       cache_dir, saved_path, sizeof(saved_path))) {
                win_set_clipboard_file(saved_path);
            }
        }
    }

    char ip_copy[64] = { 0 };
    EnterCriticalSection(&g_master.lock);
    if (g_master.clients[slot].sock == sock) {
        snprintf(ip_copy, sizeof(ip_copy), "%s", g_master.clients[slot].ip);
        g_master.clients[slot].connected = false;
        g_master.clients[slot].sock = CM_INVALID_SOCKET;
        g_master.clients[slot].screen_w = 0;
        g_master.clients[slot].screen_h = 0;
        g_master.clients[slot].ip[0] = '\0';
    }
    LeaveCriticalSection(&g_master.lock);

    cm_tcp_close(sock);
    InterlockedCompareExchange(&g_master.active_client, -1, (LONG)slot);
    printf("[master] Client #%d disconnected (%s)\n", slot + 2, ip_copy[0] ? ip_copy : "unknown");
    fflush(stdout);
    return 0;
}

int cm_platform_master_add_client(cm_socket_t sock, const char *ip, const cm_layout_t *layout) {
    master_ensure_lock();
    cm_layout_t l = *layout;
    cm_layout_normalize(&l);

    int slot = -1;
    EnterCriticalSection(&g_master.lock);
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
    LeaveCriticalSection(&g_master.lock);

    if (slot < 0) return -1;

    win_recv_ctx_t *ctx = (win_recv_ctx_t *)malloc(sizeof(win_recv_ctx_t));
    if (!ctx) {
        EnterCriticalSection(&g_master.lock);
        g_master.clients[slot].connected = false;
        g_master.clients[slot].sock = CM_INVALID_SOCKET;
        LeaveCriticalSection(&g_master.lock);
        return -1;
    }
    ctx->slot = slot;
    ctx->sock = sock;
    HANDLE h = CreateThread(NULL, 0, master_client_recv_thread, ctx, 0, NULL);
    if (h) {
        CloseHandle(h);
    } else {
        free(ctx);
        EnterCriticalSection(&g_master.lock);
        g_master.clients[slot].connected = false;
        g_master.clients[slot].sock = CM_INVALID_SOCKET;
        LeaveCriticalSection(&g_master.lock);
        return -1;
    }
    return slot;
}

void cm_platform_master_start(bool swap_cmd_ctrl) {
    master_ensure_lock();
    InterlockedExchange(&g_master.active_client, -1);
    g_master.swap_cmd_ctrl = swap_cmd_ctrl;
    cm_platform_get_screen_size(&g_master.screen_w, &g_master.screen_h);
    g_master.center_x = g_master.screen_w / 2;
    g_master.center_y = g_master.screen_h / 2;
    g_master.main_thread_id = GetCurrentThreadId();

    g_master.mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, low_level_mouse_proc, NULL, 0);
    g_master.kbd_hook = SetWindowsHookExW(WH_KEYBOARD_LL, low_level_kbd_proc, NULL, 0);
    if (!g_master.mouse_hook || !g_master.kbd_hook) {
        fprintf(stderr, "[master] Failed to install Windows input hooks\n");
        if (g_master.mouse_hook) UnhookWindowsHookEx(g_master.mouse_hook);
        if (g_master.kbd_hook) UnhookWindowsHookEx(g_master.kbd_hook);
        g_master.mouse_hook = NULL;
        g_master.kbd_hook = NULL;
        g_master.main_thread_id = 0;
        return;
    }

    printf("[master] Active (move cursor to screen edge; panic hotkey: Ctrl+Alt+Shift+Esc)\n");
    fflush(stdout);

    UINT_PTR desk_timer = SetTimer(NULL, 0, 250, NULL);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_TIMER && msg.wParam == desk_timer) {
            if (win_sync_input_desktop()) {
                if (g_master.mouse_hook) UnhookWindowsHookEx(g_master.mouse_hook);
                if (g_master.kbd_hook) UnhookWindowsHookEx(g_master.kbd_hook);
                g_master.mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, low_level_mouse_proc, NULL, 0);
                g_master.kbd_hook = SetWindowsHookExW(WH_KEYBOARD_LL, low_level_kbd_proc, NULL, 0);
            }
            continue;
        }
        if (msg.message == WM_APP_RETURN_FOCUS) {
            int32_t norm = (int32_t)msg.wParam;
            int slot = (int)msg.lParam;
            cm_layout_t cur_l = { .edge = CM_EDGE_RIGHT, .edge_offset = 0, .client_scale = 100 };
            int pw = 0, ph = 0;
            if (slot >= 0 && slot < CM_MAX_CLIENTS) {
                EnterCriticalSection(&g_master.lock);
                cur_l = g_master.clients[slot].layout;
                pw = g_master.clients[slot].screen_w;
                ph = g_master.clients[slot].screen_h;
                LeaveCriticalSection(&g_master.lock);
            }
            int32_t mapped = cm_layout_client_norm_to_master_px(
                &cur_l, g_master.screen_w, g_master.screen_h, pw, ph, norm);
            int32_t rx = g_master.center_x;
            int32_t ry = g_master.center_y;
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
            SetCursorPos(rx, ry);
            InterlockedExchange(&g_master.active_client, -1);
            printf("[master] Focus <- Master\n");
            fflush(stdout);
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (desk_timer) KillTimer(NULL, desk_timer);
    if (g_master.mouse_hook) UnhookWindowsHookEx(g_master.mouse_hook);
    if (g_master.kbd_hook) UnhookWindowsHookEx(g_master.kbd_hook);
    g_master.mouse_hook = NULL;
    g_master.kbd_hook = NULL;
    g_master.main_thread_id = 0;
    InterlockedExchange(&g_master.active_client, -1);
}

void cm_platform_stop_master(void) {
    if (g_master.lock_init) {
        EnterCriticalSection(&g_master.lock);
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            if (g_master.clients[i].connected && g_master.clients[i].sock != CM_INVALID_SOCKET) {
                cm_tcp_close(g_master.clients[i].sock);
            }
        }
        LeaveCriticalSection(&g_master.lock);
    }
    DWORD tid = g_master.main_thread_id;
    if (tid != 0) {
        PostThreadMessageW(tid, WM_QUIT, 0, 0);
    }
}

void cm_platform_on_sleep_wake(void) {
    InterlockedExchange(&g_master.active_client, -1);
    win_release_held_modifiers();
    if (g_master.lock_init) {
        EnterCriticalSection(&g_master.lock);
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            if (g_master.clients[i].connected && g_master.clients[i].sock != CM_INVALID_SOCKET) {
                cm_tcp_close(g_master.clients[i].sock);
            }
        }
        LeaveCriticalSection(&g_master.lock);
    }
}

#endif /* _WIN32 */
