#ifdef _WIN32

#include "platform.h"
#include "keymap.h"

#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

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

                char *clip = NULL;
                size_t clip_len = 0;
                if (win_get_clipboard_utf8(&clip, &clip_len)) {
                    cm_send_clipboard(sock, clip, clip_len);
                    free(clip);
                }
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
        default:
            break;
    }
}

/* ---------------- Master State ---------------- */

static struct {
    cm_socket_t sock;
    volatile LONG edge;
    volatile LONG edge_offset;
    volatile LONG client_scale;
    volatile LONG peer_w;
    volatile LONG peer_h;
    bool swap_cmd_ctrl;
    volatile LONG focused_on_client;
    int screen_w;
    int screen_h;
    int center_x;
    int center_y;
    DWORD main_thread_id;
    HHOOK mouse_hook;
    HHOOK kbd_hook;
} g_master;

static cm_layout_t master_get_layout(void) {
    cm_layout_t l = {
        .edge = (cm_edge_t)InterlockedCompareExchange(&g_master.edge, 0, 0),
        .edge_offset = (int)InterlockedCompareExchange(&g_master.edge_offset, 0, 0),
        .client_scale = (int)InterlockedCompareExchange(&g_master.client_scale, 0, 0)
    };
    cm_layout_normalize(&l);
    return l;
}

bool cm_platform_get_peer_screen_size(int *width, int *height) {
    int pw = (int)InterlockedCompareExchange(&g_master.peer_w, 0, 0);
    int ph = (int)InterlockedCompareExchange(&g_master.peer_h, 0, 0);
    if (pw > 0 && ph > 0) {
        if (width) *width = pw;
        if (height) *height = ph;
        return true;
    }
    return false;
}

void cm_platform_update_master_layout(const cm_layout_t *layout) {
    if (!layout) return;
    cm_layout_t l = *layout;
    cm_layout_normalize(&l);
    InterlockedExchange(&g_master.edge, (LONG)l.edge);
    InterlockedExchange(&g_master.edge_offset, (LONG)l.edge_offset);
    InterlockedExchange(&g_master.client_scale, (LONG)l.client_scale);
}

static bool master_hit_edge(POINT pt, cm_edge_t *out_edge, int32_t *out_norm) {
    cm_layout_t l = master_get_layout();
    int pw = (int)InterlockedCompareExchange(&g_master.peer_w, 0, 0);
    int ph = (int)InterlockedCompareExchange(&g_master.peer_h, 0, 0);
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

    if (!hit) return false;
    if (!cm_layout_master_to_client_norm(&l, g_master.screen_w, g_master.screen_h, pw, ph, pos, out_norm)) {
        return false;
    }
    if (out_edge) *out_edge = l.edge;
    return true;
}

static LRESULT CALLBACK low_level_mouse_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }

    const MSLLHOOKSTRUCT *info = (const MSLLHOOKSTRUCT *)lParam;
    if (info->flags & LLMHF_INJECTED) {
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }

    if (!InterlockedCompareExchange(&g_master.focused_on_client, 0, 0)) {
        if (wParam == WM_MOUSEMOVE) {
            cm_edge_t hit_edge = CM_EDGE_RIGHT;
            int32_t norm = 0;
            if (master_hit_edge(info->pt, &hit_edge, &norm)) {
                InterlockedExchange(&g_master.focused_on_client, 1);
                SetCursorPos(g_master.center_x, g_master.center_y);
                cm_event_t evt = {
                    .type = CM_EVT_FOCUS,
                    .code = (uint16_t)hit_edge,
                    .x = 1,
                    .y = norm
                };
                cm_send_event(g_master.sock, &evt);

                char *clip = NULL;
                size_t clip_len = 0;
                if (win_get_clipboard_utf8(&clip, &clip_len)) {
                    cm_send_clipboard(g_master.sock, clip, clip_len);
                    free(clip);
                }

                printf("[master] Focus -> Client\n");
                fflush(stdout);
                return 1;
            }
        }
        return CallNextHookEx(g_master.mouse_hook, nCode, wParam, lParam);
    }

    /* Focused on Client: capture & suppress local mouse */
    switch (wParam) {
        case WM_MOUSEMOVE: {
            int32_t dx = (int32_t)(info->pt.x - g_master.center_x);
            int32_t dy = (int32_t)(info->pt.y - g_master.center_y);
            if (dx != 0 || dy != 0) {
                SetCursorPos(g_master.center_x, g_master.center_y);
                cm_event_t evt = { .type = CM_EVT_MOUSE_MOVE, .x = dx, .y = dy };
                cm_send_event(g_master.sock, &evt);
            }
            break;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_LEFT, .x = (wParam == WM_LBUTTONDOWN) ? 1 : 0 };
            cm_send_event(g_master.sock, &evt);
            break;
        }
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_RIGHT, .x = (wParam == WM_RBUTTONDOWN) ? 1 : 0 };
            cm_send_event(g_master.sock, &evt);
            break;
        }
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP: {
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = CM_BTN_MIDDLE, .x = (wParam == WM_MBUTTONDOWN) ? 1 : 0 };
            cm_send_event(g_master.sock, &evt);
            break;
        }
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP: {
            WORD xbtn = HIWORD(info->mouseData);
            cm_mouse_btn_t btn = (xbtn == XBUTTON2) ? CM_BTN_X2 : CM_BTN_X1;
            cm_event_t evt = { .type = CM_EVT_MOUSE_BTN, .code = (uint16_t)btn, .x = (wParam == WM_XBUTTONDOWN) ? 1 : 0 };
            cm_send_event(g_master.sock, &evt);
            break;
        }
        case WM_MOUSEWHEEL: {
            int32_t delta = (int16_t)HIWORD(info->mouseData);
            cm_event_t evt = { .type = CM_EVT_MOUSE_WHEEL, .x = 0, .y = delta };
            cm_send_event(g_master.sock, &evt);
            break;
        }
        case WM_MOUSEHWHEEL: {
            int32_t delta = (int16_t)HIWORD(info->mouseData);
            cm_event_t evt = { .type = CM_EVT_MOUSE_WHEEL, .x = delta, .y = 0 };
            cm_send_event(g_master.sock, &evt);
            break;
        }
        default:
            break;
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

    if (!InterlockedCompareExchange(&g_master.focused_on_client, 0, 0)) {
        return CallNextHookEx(g_master.kbd_hook, nCode, wParam, lParam);
    }

    bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);

    /* Panic hotkey: Ctrl + Alt + Shift + Esc returns focus to Master */
    if (down && info->vkCode == VK_ESCAPE &&
        (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
        (GetAsyncKeyState(VK_MENU) & 0x8000) &&
        (GetAsyncKeyState(VK_SHIFT) & 0x8000)) {
        InterlockedExchange(&g_master.focused_on_client, 0);
        printf("[master] Panic hotkey -> Focus restored to Master\n");
        fflush(stdout);
        return 1;
    }

    cm_key_t key = vk_to_cm(info->vkCode);
    if (key != CM_KEY_NONE) {
        uint16_t code = cm_key_apply_swap((uint16_t)key, g_master.swap_cmd_ctrl);
        cm_event_t evt = { .type = CM_EVT_KEY, .code = code, .x = down ? 1 : 0 };
        cm_send_event(g_master.sock, &evt);
    }
    return 1;
}

static DWORD WINAPI master_recv_thread(LPVOID arg) {
    (void)arg;
    cm_event_t evt;
    while (cm_recv_event(g_master.sock, &evt)) {
        if (evt.type == CM_EVT_FOCUS && evt.x == 0) {
            PostThreadMessageW(g_master.main_thread_id, WM_APP_RETURN_FOCUS, (WPARAM)evt.y, 0);
        } else if (evt.type == CM_EVT_SCREEN_INFO && evt.x > 0 && evt.y > 0) {
            InterlockedExchange(&g_master.peer_w, (LONG)evt.x);
            InterlockedExchange(&g_master.peer_h, (LONG)evt.y);
            printf("[master] Client screen: %dx%d\n", evt.x, evt.y);
            fflush(stdout);
        } else if (evt.type == CM_EVT_CLIPBOARD && evt.x > 0) {
            char *clip = NULL;
            if (cm_recv_clipboard(g_master.sock, (uint32_t)evt.x, &clip) && clip) {
                win_set_clipboard_utf8(clip);
                free(clip);
            }
        }
    }
    InterlockedExchange(&g_master.focused_on_client, 0);
    PostThreadMessageW(g_master.main_thread_id, WM_QUIT, 0, 0);
    return 0;
}

void cm_platform_run_master(cm_socket_t sock, const cm_layout_t *layout, bool swap_cmd_ctrl) {
    ZeroMemory(&g_master, sizeof(g_master));
    g_master.sock = sock;
    cm_layout_t l = *layout;
    cm_layout_normalize(&l);
    InterlockedExchange(&g_master.edge, (LONG)l.edge);
    InterlockedExchange(&g_master.edge_offset, (LONG)l.edge_offset);
    InterlockedExchange(&g_master.client_scale, (LONG)l.client_scale);
    InterlockedExchange(&g_master.peer_w, 0);
    InterlockedExchange(&g_master.peer_h, 0);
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
        return;
    }

    HANDLE recv_thread = CreateThread(NULL, 0, master_recv_thread, NULL, 0, NULL);

    printf("[master] Active (move cursor to screen edge; panic hotkey: Ctrl+Alt+Shift+Esc)\n");
    fflush(stdout);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_APP_RETURN_FOCUS) {
            int32_t norm = (int32_t)msg.wParam;
            cm_layout_t cur_l = master_get_layout();
            int pw = (int)InterlockedCompareExchange(&g_master.peer_w, 0, 0);
            int ph = (int)InterlockedCompareExchange(&g_master.peer_h, 0, 0);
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
            InterlockedExchange(&g_master.focused_on_client, 0);
            printf("[master] Focus <- Master\n");
            fflush(stdout);
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    UnhookWindowsHookEx(g_master.mouse_hook);
    UnhookWindowsHookEx(g_master.kbd_hook);
    g_master.main_thread_id = 0;
    InterlockedExchange(&g_master.peer_w, 0);
    InterlockedExchange(&g_master.peer_h, 0);
    if (recv_thread) {
        WaitForSingleObject(recv_thread, 1000);
        CloseHandle(recv_thread);
    }
}

void cm_platform_stop_master(void) {
    DWORD tid = g_master.main_thread_id;
    if (tid != 0) {
        PostThreadMessageW(tid, WM_QUIT, 0, 0);
    }
}

#endif /* _WIN32 */
