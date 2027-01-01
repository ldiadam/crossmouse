#ifdef _WIN32

#include "ui.h"
#include "platform.h"
#include "service_win.h"
#include "updater.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>

#define WM_TRAY_ICON (WM_APP + 10)
#define WM_UPDATE_RESULT (WM_APP + 11)
#define TRAY_TIMER_ID 1

enum {
    IDM_OPEN_WIN = 1001,
    IDM_CHECK_UPDATE,
    IDM_QUIT,
    IDC_STATUS = 2001,
    IDC_GRP_ARR,
    IDC_ARRANGE_CANVAS,
    IDC_ARR_INFO,
    IDC_RESET_LAYOUT_BTN,
    IDC_GRP_SET,
    IDC_RADIO_MASTER,
    IDC_RADIO_CLIENT,
    IDC_SWAP_CHK,
    IDC_HOST_LABEL,
    IDC_HOST_EDIT,
    IDC_APPLY_BTN,
    IDC_LOG_BOX,
    IDC_CLEAR_BTN,
    IDC_SERVICE_BTN,
    IDC_QUIT_BTN
};

static cm_config_t g_ui_cfg;
static NOTIFYICONDATAW g_nid;
static HWND g_hwnd = NULL;
static HWND g_lbl_status = NULL;
static HWND g_grp_arr = NULL;
static HWND g_canvas = NULL;
static HWND g_lbl_arr_info = NULL;
static HWND g_btn_reset = NULL;
static HWND g_grp_set = NULL;
static HWND g_rad_master = NULL;
static HWND g_rad_client = NULL;
static HWND g_chk_swap = NULL;
static HWND g_lbl_host = NULL;
static HWND g_edt_host = NULL;
static HWND g_btn_apply = NULL;
static HWND g_txt_log = NULL;
static HWND g_btn_clear = NULL;
static HWND g_btn_service = NULL;
static HWND g_btn_quit = NULL;

static HFONT g_font_ui = NULL;
static HFONT g_font_bold = NULL;
static HFONT g_font_num = NULL;
static HFONT g_font_small = NULL;
static HFONT g_font_mono = NULL;
static COLORREF g_status_color = RGB(100, 100, 100);
static long g_last_log_size = -1;

/* Multi-client Screen Adjuster state */
static bool g_dragging = false;
static bool g_ui_service_mode = false;
static int g_selected_slot = -1;  /* -1 = offline placeholder, 0..CM_MAX_CLIENTS-1 = connected slot */
static int g_hover_slot = -2;     /* -2 = none */
static double g_drag_grab_dx = 0.0;
static double g_drag_grab_dy = 0.0;
static unsigned int g_last_clients_sig = 0;

typedef struct {
    int slot;         /* -1 = placeholder, 0..CM_MAX_CLIENTS-1 = real client */
    bool connected;
    char ip[64];
    int cw, ch;
    cm_layout_t layout;
    double cx, cy, cw_v, ch_v;
    RECT rc;
} canvas_client_t;

typedef struct {
    double px_scale;
    double origin_x;
    double origin_y;
    int mw, mh;
    RECT master_rc;
    int count;
    canvas_client_t items[CM_MAX_CLIENTS];
} canvas_scene_t;

static int ui_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]) {
    if (g_ui_service_mode) {
        return cm_service_ipc_get_clients(out);
    }
    return cm_app_get_clients(out);
}

static void ui_update_client_layout(int slot, cm_edge_t edge, int edge_offset) {
    if (g_ui_service_mode) {
        cm_service_ipc_update_layout(slot, edge, edge_offset);
    } else {
        cm_app_update_client_layout(slot, edge, edge_offset);
    }
}

static void ui_get_status(char *buf, size_t len) {
    if (g_ui_service_mode) {
        if (!cm_service_ipc_get_status(buf, len)) {
            snprintf(buf, len, "Service: Connecting...");
        }
        return;
    }
    cm_app_get_status(buf, len);
}

static void build_canvas_scene(int canvas_w, int canvas_h, canvas_scene_t *s) {
    memset(s, 0, sizeof(*s));
    s->mw = 1920;
    s->mh = 1080;
    cm_platform_get_screen_size(&s->mw, &s->mh);
    if (s->mw <= 0) s->mw = 1920;
    if (s->mh <= 0) s->mh = 1080;

    cm_client_info_t raw[CM_MAX_CLIENTS];
    int connected_cnt = ui_get_clients(raw);

    if (connected_cnt > 0) {
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            if (!raw[i].connected) continue;
            canvas_client_t *it = &s->items[s->count++];
            it->slot = raw[i].slot;
            it->connected = true;
            snprintf(it->ip, sizeof(it->ip), "%s", raw[i].ip);
            it->cw = raw[i].screen_w > 0 ? raw[i].screen_w : s->mw;
            it->ch = raw[i].screen_h > 0 ? raw[i].screen_h : s->mh;
            it->layout = raw[i].layout;
            it->layout.client_scale = 100;
            cm_layout_normalize(&it->layout);
            cm_layout_client_rect(&it->layout, s->mw, s->mh, it->cw, it->ch,
                                  &it->cx, &it->cy, &it->cw_v, &it->ch_v);
        }
    } else {
        canvas_client_t *it = &s->items[0];
        s->count = 1;
        it->slot = -1;
        it->connected = false;
        it->ip[0] = '\0';
        it->cw = s->mw;
        it->ch = s->mh;
        it->layout.edge = g_ui_cfg.edge;
        it->layout.edge_offset = g_ui_cfg.edge_offset;
        it->layout.client_scale = 100;
        cm_layout_normalize(&it->layout);
        cm_layout_client_rect(&it->layout, s->mw, s->mh, it->cw, it->ch,
                              &it->cx, &it->cy, &it->cw_v, &it->ch_v);
    }

    double pad = 12.0;
    double avail_w = (double)canvas_w - pad * 2.0;
    double avail_h = (double)canvas_h - pad * 2.0;
    if (avail_w < 40.0) avail_w = 40.0;
    if (avail_h < 40.0) avail_h = 40.0;

    double max_side_w = (double)s->mw * 1.5;
    double max_side_h = (double)s->mh * 1.5;
    for (int i = 0; i < s->count; i++) {
        double sw = (double)s->mw * 0.5 + s->items[i].cw_v;
        double sh = (double)s->mh * 0.5 + s->items[i].ch_v;
        if (sw > max_side_w) max_side_w = sw;
        if (sh > max_side_h) max_side_h = sh;
    }

    double sx = avail_w / (max_side_w * 2.0);
    double sy = avail_h / (max_side_h * 2.0);
    s->px_scale = (sx < sy) ? sx : sy;

    s->origin_x = (double)canvas_w * 0.5 - (double)s->mw * 0.5 * s->px_scale;
    s->origin_y = (double)canvas_h * 0.5 - (double)s->mh * 0.5 * s->px_scale;

    s->master_rc.left   = (LONG)lround(s->origin_x);
    s->master_rc.top    = (LONG)lround(s->origin_y);
    s->master_rc.right  = (LONG)lround(s->origin_x + (double)s->mw * s->px_scale);
    s->master_rc.bottom = (LONG)lround(s->origin_y + (double)s->mh * s->px_scale);

    for (int i = 0; i < s->count; i++) {
        canvas_client_t *it = &s->items[i];
        it->rc.left   = (LONG)lround(s->origin_x + it->cx * s->px_scale);
        it->rc.top    = (LONG)lround(s->origin_y + it->cy * s->px_scale);
        it->rc.right  = (LONG)lround(s->origin_x + (it->cx + it->cw_v) * s->px_scale);
        it->rc.bottom = (LONG)lround(s->origin_y + (it->cy + it->ch_v) * s->px_scale);
    }
}

static void update_arrange_info_label(void) {
    if (!g_lbl_arr_info) return;
    cm_client_info_t raw[CM_MAX_CLIENTS];
    int cnt = ui_get_clients(raw);

    if (cnt == 0) {
        SetWindowTextW(g_lbl_arr_info, L"Drag screen 2 to set position");
        return;
    }

    int target = g_selected_slot;
    if (target < 0 || target >= CM_MAX_CLIENTS || !raw[target].connected) {
        for (int i = 0; i < CM_MAX_CLIENTS; i++) {
            if (raw[i].connected) {
                target = i;
                break;
            }
        }
    }

    if (target >= 0 && target < CM_MAX_CLIENTS && raw[target].connected) {
        char buf[128];
        if (raw[target].screen_w > 0 && raw[target].screen_h > 0) {
            snprintf(buf, sizeof(buf), "Screen %d: %dx%d (%s)",
                     target + 2, raw[target].screen_w, raw[target].screen_h, raw[target].ip);
        } else {
            snprintf(buf, sizeof(buf), "Screen %d: %s", target + 2, raw[target].ip);
        }
        wchar_t wbuf[128];
        MultiByteToWideChar(CP_UTF8, 0, buf, -1, wbuf, 128);
        SetWindowTextW(g_lbl_arr_info, wbuf);
    }
}

static void draw_monitor_card(HDC hdc, RECT rc, COLORREF fill, COLORREF border,
                              const wchar_t *num, const wchar_t *sub) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 2, border);
    HGDIOBJ old_br = SelectObject(hdc, br);
    HGDIOBJ old_pen = SelectObject(hdc, pen);

    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, 8, 8);

    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    int h = rc.bottom - rc.top;

    if (h >= 34) {
        RECT r_num = rc;
        r_num.bottom = rc.top + (h * 58) / 100;
        SetTextColor(hdc, RGB(255, 255, 255));
        SelectObject(hdc, g_font_num);
        DrawTextW(hdc, num, -1, &r_num, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);

        RECT r_sub = rc;
        r_sub.top = r_num.bottom - 1;
        SetTextColor(hdc, RGB(219, 234, 254));
        SelectObject(hdc, g_font_small);
        DrawTextW(hdc, sub, -1, &r_sub, DT_CENTER | DT_TOP | DT_SINGLELINE);
    } else {
        SetTextColor(hdc, RGB(255, 255, 255));
        SelectObject(hdc, g_font_bold);
        DrawTextW(hdc, num, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

static void paint_arrange_canvas(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc_screen = BeginPaint(hwnd, &ps);
    RECT cr;
    GetClientRect(hwnd, &cr);
    int w = cr.right - cr.left;
    int h = cr.bottom - cr.top;
    if (w <= 0 || h <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC hdc = CreateCompatibleDC(hdc_screen);
    HBITMAP bmp = CreateCompatibleBitmap(hdc_screen, w, h);
    HGDIOBJ old_bmp = SelectObject(hdc, bmp);

    /* Background */
    HBRUSH bg_br = CreateSolidBrush(RGB(26, 31, 38));
    FillRect(hdc, &cr, bg_br);
    DeleteObject(bg_br);

    /* Subtle dot grid */
    for (int gy = 14; gy < h; gy += 16) {
        for (int gx = 14; gx < w; gx += 16) {
            SetPixelV(hdc, gx, gy, RGB(45, 54, 66));
        }
    }

    canvas_scene_t s;
    build_canvas_scene(w, h, &s);

    wchar_t sub1[32];
    _snwprintf(sub1, 32, L"%dx%d", s.mw, s.mh);
    sub1[31] = L'\0';
    draw_monitor_card(hdc, s.master_rc, RGB(37, 99, 235), RGB(147, 197, 253), L"1", sub1);

    static const COLORREF slot_fills[CM_MAX_CLIENTS] = {
        RGB(22, 163, 74),   /* emerald */
        RGB(13, 148, 136),  /* teal */
        RGB(124, 58, 237),  /* violet */
        RGB(217, 119, 6)    /* amber */
    };
    static const COLORREF slot_borders[CM_MAX_CLIENTS] = {
        RGB(134, 239, 172),
        RGB(94, 234, 212),
        RGB(196, 181, 253),
        RGB(253, 224, 71)
    };

    HPEN seam_pen = CreatePen(PS_SOLID, 3, RGB(56, 189, 248));

    for (int i = 0; i < s.count; i++) {
        const canvas_client_t *it = &s.items[i];
        int num_val = (it->slot >= 0) ? (it->slot + 2) : 2;
        wchar_t num_str[8];
        _snwprintf(num_str, 8, L"%d", num_val);
        num_str[7] = L'\0';

        wchar_t sub[32];
        if (it->connected) {
            _snwprintf(sub, 32, L"%dx%d", it->cw, it->ch);
        } else {
            _snwprintf(sub, 32, L"Waiting");
        }
        sub[31] = L'\0';

        COLORREF fill = it->connected ? slot_fills[it->slot % CM_MAX_CLIENTS] : RGB(59, 74, 92);
        bool is_sel = (g_dragging && g_selected_slot == it->slot) ||
                      (g_hover_slot == it->slot) ||
                      (it->connected && g_selected_slot == it->slot && s.count > 1);
        COLORREF border = is_sel ? RGB(250, 204, 21)
                          : (it->connected ? slot_borders[it->slot % CM_MAX_CLIENTS] : RGB(148, 163, 184));

        draw_monitor_card(hdc, it->rc, fill, border, num_str, sub);

        /* Highlight shared crossing seam */
        HGDIOBJ old_pen = SelectObject(hdc, seam_pen);
        if (it->layout.edge == CM_EDGE_RIGHT || it->layout.edge == CM_EDGE_LEFT) {
            LONG sx = (it->layout.edge == CM_EDGE_RIGHT) ? s.master_rc.right : s.master_rc.left;
            LONG sy1 = (s.master_rc.top > it->rc.top) ? s.master_rc.top : it->rc.top;
            LONG sy2 = (s.master_rc.bottom < it->rc.bottom) ? s.master_rc.bottom : it->rc.bottom;
            if (sy2 > sy1) {
                MoveToEx(hdc, sx, sy1 + 2, NULL);
                LineTo(hdc, sx, sy2 - 2);
            }
        } else {
            LONG sy = (it->layout.edge == CM_EDGE_BOTTOM) ? s.master_rc.bottom : s.master_rc.top;
            LONG sx1 = (s.master_rc.left > it->rc.left) ? s.master_rc.left : it->rc.left;
            LONG sx2 = (s.master_rc.right < it->rc.right) ? s.master_rc.right : it->rc.right;
            if (sx2 > sx1) {
                MoveToEx(hdc, sx1 + 2, sy, NULL);
                LineTo(hdc, sx2 - 2, sy);
            }
        }
        SelectObject(hdc, old_pen);
    }

    DeleteObject(seam_pen);

    /* Outer border */
    HPEN border_pen = CreatePen(PS_SOLID, 1, RGB(60, 72, 86));
    HGDIOBJ old_bpen = SelectObject(hdc, border_pen);
    HGDIOBJ old_bbr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, w, h);
    SelectObject(hdc, old_bpen);
    SelectObject(hdc, old_bbr);
    DeleteObject(border_pen);

    BitBlt(hdc_screen, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(hdc);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK arrange_canvas_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT:
            paint_arrange_canvas(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_LBUTTONDOWN: {
            RECT cr;
            GetClientRect(hwnd, &cr);
            canvas_scene_t s;
            build_canvas_scene(cr.right - cr.left, cr.bottom - cr.top, &s);

            POINT pt = { (SHORT)LOWORD(lParam), (SHORT)HIWORD(lParam) };
            for (int i = s.count - 1; i >= 0; i--) {
                if (PtInRect(&s.items[i].rc, pt)) {
                    g_dragging = true;
                    g_selected_slot = s.items[i].slot;
                    SetCapture(hwnd);
                    double mx = ((double)pt.x - s.origin_x) / s.px_scale;
                    double my = ((double)pt.y - s.origin_y) / s.px_scale;
                    g_drag_grab_dx = mx - (s.items[i].cx + s.items[i].cw_v * 0.5);
                    g_drag_grab_dy = my - (s.items[i].cy + s.items[i].ch_v * 0.5);
                    update_arrange_info_label();
                    InvalidateRect(hwnd, NULL, FALSE);
                    break;
                }
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            RECT cr;
            GetClientRect(hwnd, &cr);
            canvas_scene_t s;
            build_canvas_scene(cr.right - cr.left, cr.bottom - cr.top, &s);
            POINT pt = { (SHORT)LOWORD(lParam), (SHORT)HIWORD(lParam) };

            if (g_dragging) {
                const canvas_client_t *target = NULL;
                for (int i = 0; i < s.count; i++) {
                    if (s.items[i].slot == g_selected_slot) {
                        target = &s.items[i];
                        break;
                    }
                }
                if (target) {
                    double mx = ((double)pt.x - s.origin_x) / s.px_scale;
                    double my = ((double)pt.y - s.origin_y) / s.px_scale;
                    double drag_cx = mx - g_drag_grab_dx;
                    double drag_cy = my - g_drag_grab_dy;

                    cm_edge_t new_edge = target->layout.edge;
                    int new_offset = target->layout.edge_offset;
                    cm_layout_snap_from_drag(s.mw, s.mh, target->cw, target->ch, 100,
                                             drag_cx, drag_cy, &new_edge, &new_offset);
                    if (new_edge != target->layout.edge || new_offset != target->layout.edge_offset) {
                        if (target->slot >= 0) {
                            ui_update_client_layout(target->slot, new_edge, new_offset);
                            cm_config_set_client_layout(&g_ui_cfg, target->ip, new_edge, new_offset);
                            if (s.count == 1) {
                                g_ui_cfg.edge = new_edge;
                                g_ui_cfg.edge_offset = new_offset;
                            }
                        } else {
                            g_ui_cfg.edge = new_edge;
                            g_ui_cfg.edge_offset = new_offset;
                            ui_update_client_layout(-1, new_edge, new_offset);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
            } else {
                int hover = -2;
                for (int i = s.count - 1; i >= 0; i--) {
                    if (PtInRect(&s.items[i].rc, pt)) {
                        hover = s.items[i].slot;
                        break;
                    }
                }
                if (hover != g_hover_slot) {
                    g_hover_slot = hover;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                SetCursor(LoadCursorW(NULL, hover != -2 ? MAKEINTRESOURCEW(32646) : MAKEINTRESOURCEW(32512)));
            }
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED: {
            if (g_dragging) {
                g_dragging = false;
                if (msg == WM_LBUTTONUP) ReleaseCapture();
                cm_config_save(&g_ui_cfg);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void refresh_log_box(void) {
    char log_path[512];
    if (!g_txt_log || !cm_app_get_log_path(log_path, sizeof(log_path))) return;

    FILE *fp = fopen(log_path, "rb");
    if (!fp) return;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz == g_last_log_size || sz < 0) {
        fclose(fp);
        return;
    }
    g_last_log_size = sz;

    long start = (sz > 4096) ? (sz - 4096) : 0;
    long read_len = sz - start;
    fseek(fp, start, SEEK_SET);
    char *raw = (char *)malloc((size_t)read_len + 1);
    if (!raw) {
        fclose(fp);
        return;
    }
    size_t n = fread(raw, 1, (size_t)read_len, fp);
    raw[n] = '\0';
    fclose(fp);

    char *crlf = (char *)malloc(n * 2 + 1);
    if (crlf) {
        size_t j = 0;
        for (size_t i = 0; i < n; i++) {
            if (raw[i] == '\n' && (i == 0 || raw[i - 1] != '\r')) {
                crlf[j++] = '\r';
            }
            crlf[j++] = raw[i];
        }
        crlf[j] = '\0';

        int wlen = MultiByteToWideChar(CP_UTF8, 0, crlf, -1, NULL, 0);
        if (wlen > 0) {
            wchar_t *wbuf = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
            if (wbuf) {
                MultiByteToWideChar(CP_UTF8, 0, crlf, -1, wbuf, wlen);
                SetWindowTextW(g_txt_log, wbuf);
                SendMessageW(g_txt_log, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
                SendMessageW(g_txt_log, EM_SCROLLCARET, 0, 0);
                free(wbuf);
            }
        }
        free(crlf);
    }
    free(raw);
}

static void clear_logs(void) {
    char log_path[512];
    if (cm_app_get_log_path(log_path, sizeof(log_path))) {
        FILE *fp = fopen(log_path, "w");
        if (fp) fclose(fp);
    }
    g_last_log_size = -1;
    if (g_txt_log) SetWindowTextW(g_txt_log, L"");
}

static unsigned int compute_clients_signature(void) {
    cm_client_info_t raw[CM_MAX_CLIENTS];
    ui_get_clients(raw);
    unsigned int sig = 2166136261u;
    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
        sig = (sig ^ (unsigned int)raw[i].connected) * 16777619u;
        sig = (sig ^ (unsigned int)raw[i].screen_w) * 16777619u;
        sig = (sig ^ (unsigned int)raw[i].screen_h) * 16777619u;
        sig = (sig ^ (unsigned int)raw[i].layout.edge) * 16777619u;
        sig = (sig ^ (unsigned int)(raw[i].layout.edge_offset + 200)) * 16777619u;
    }
    return sig;
}

static void update_status_ui(void) {
    char status[256];
    ui_get_status(status, sizeof(status));

    if (strstr(status, "Connected")) {
        g_status_color = RGB(22, 163, 74);
    } else if (strstr(status, "Sending") || strstr(status, "Receiving")) {
        g_status_color = RGB(37, 99, 235);
    } else if (strstr(status, "Waiting") || strstr(status, "Searching") ||
               strstr(status, "Connecting") || strstr(status, "Update") || strstr(status, "Wrong")) {
        g_status_color = RGB(217, 119, 6);
    } else {
        g_status_color = RGB(107, 114, 128);
    }

    wchar_t wstatus[256];
    MultiByteToWideChar(CP_UTF8, 0, status, -1, wstatus, 256);

    if (g_lbl_status) {
        wchar_t label[280];
        _snwprintf(label, 280, L"\x25CF  %ls", wstatus);
        label[279] = L'\0';
        SetWindowTextW(g_lbl_status, label);
    }

    _snwprintf(g_nid.szTip, sizeof(g_nid.szTip) / sizeof(wchar_t), L"CrossMouse: %ls", wstatus);
    g_nid.szTip[(sizeof(g_nid.szTip) / sizeof(wchar_t)) - 1] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);

    if (g_ui_cfg.role == ROLE_MASTER) {
        unsigned int sig = compute_clients_signature();
        if (sig != g_last_clients_sig) {
            g_last_clients_sig = sig;
            update_arrange_info_label();
            if (g_canvas) InvalidateRect(g_canvas, NULL, FALSE);
        }
    }

    refresh_log_box();
}

static void apply_role_layout(void) {
    BOOL is_master = (g_ui_cfg.role == ROLE_MASTER);
    int show_arr = is_master ? SW_SHOW : SW_HIDE;
    int show_host = is_master ? SW_HIDE : SW_SHOW;

    ShowWindow(g_grp_arr, show_arr);
    ShowWindow(g_canvas, show_arr);
    ShowWindow(g_lbl_arr_info, show_arr);
    ShowWindow(g_btn_reset, show_arr);

    ShowWindow(g_lbl_host, show_host);
    ShowWindow(g_edt_host, show_host);
    ShowWindow(g_btn_apply, show_host);

    int set_y = is_master ? 232 : 38;
    int set_h = is_master ? 84 : 114;
    int log_y = set_y + set_h + 10;
    int log_h = 122;
    int btn_y = log_y + log_h + 10;
    int win_h = btn_y + 38;

    MoveWindow(g_grp_set, 16, set_y, 408, set_h, TRUE);
    MoveWindow(g_rad_master, 30, set_y + 22, 180, 22, TRUE);
    MoveWindow(g_rad_client, 224, set_y + 22, 180, 22, TRUE);
    MoveWindow(g_chk_swap, 30, set_y + 50, 180, 22, TRUE);

    MoveWindow(g_lbl_host, 30, set_y + 80, 72, 20, TRUE);
    MoveWindow(g_edt_host, 106, set_y + 77, 222, 24, TRUE);
    MoveWindow(g_btn_apply, 336, set_y + 76, 76, 26, TRUE);

    MoveWindow(g_txt_log, 16, log_y, 408, log_h, TRUE);
    MoveWindow(g_btn_clear, 16, btn_y, 92, 28, TRUE);
    MoveWindow(g_btn_service, 114, btn_y, 126, 28, TRUE);
    MoveWindow(g_btn_quit, 340, btn_y, 84, 28, TRUE);

    DWORD style = (DWORD)GetWindowLongPtrW(g_hwnd, GWL_STYLE);
    RECT rc = { 0, 0, 440, win_h };
    AdjustWindowRect(&rc, style, FALSE);
    SetWindowPos(g_hwnd, NULL, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
                 SWP_NOMOVE | SWP_NOZORDER);
    InvalidateRect(g_hwnd, NULL, TRUE);
}

static void sync_controls_from_cfg(void) {
    BOOL is_master = (g_ui_cfg.role == ROLE_MASTER);
    BOOL is_client = (g_ui_cfg.role == ROLE_CLIENT);

    SendMessageW(g_rad_master, BM_SETCHECK, is_master ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_rad_client, BM_SETCHECK, is_client ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_chk_swap, BM_SETCHECK, g_ui_cfg.swap_cmd_ctrl ? BST_CHECKED : BST_UNCHECKED, 0);

    if (g_edt_host) {
        wchar_t whost[128];
        const char *host = g_ui_cfg.peer_host[0] ? g_ui_cfg.peer_host : "auto";
        MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 128);
        SetWindowTextW(g_edt_host, whost);
    }

    apply_role_layout();
    update_arrange_info_label();
    if (g_canvas && is_master) {
        InvalidateRect(g_canvas, NULL, FALSE);
    }
}

static void restart_service(void) {
    cm_config_save(&g_ui_cfg);
    if (g_ui_service_mode) {
        cm_service_ipc_reload();
    } else {
        cm_app_start(&g_ui_cfg);
    }
    update_status_ui();
}

static void show_main_window(void) {
    ShowWindow(g_hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_hwnd);
}

static void show_tray_menu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, IDM_OPEN_WIN, L"Open CrossMouse");
    AppendMenuW(menu, MF_STRING, IDM_CHECK_UPDATE, L"Check for Updates...");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, IDM_QUIT, L"Quit CrossMouse");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

static void init_fonts(void) {
    NONCLIENTMETRICSW ncm;
    ZeroMemory(&ncm, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        g_font_ui = CreateFontIndirectW(&ncm.lfMessageFont);
        LOGFONTW lf_bold = ncm.lfMessageFont;
        lf_bold.lfWeight = FW_SEMIBOLD;
        lf_bold.lfHeight = (lf_bold.lfHeight < 0) ? (lf_bold.lfHeight - 2) : (lf_bold.lfHeight + 2);
        g_font_bold = CreateFontIndirectW(&lf_bold);
    } else {
        g_font_ui = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        g_font_bold = g_font_ui;
    }

    g_font_num = CreateFontW(-18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_font_small = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_font_mono = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    if (!g_font_mono) {
        g_font_mono = (HFONT)GetStockObject(ANSI_FIXED_FONT);
    }
}

static void create_controls(HWND hwnd, HINSTANCE hinst) {
    init_fonts();

    g_lbl_status = CreateWindowW(L"STATIC", L"\x25CF  Starting...",
                                 WS_CHILD | WS_VISIBLE,
                                 16, 12, 408, 22, hwnd, (HMENU)IDC_STATUS, hinst, NULL);

    /* Screen Arrangement group (Master only) */
    g_grp_arr = CreateWindowW(L"BUTTON", L"Screen Arrangement",
                              WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                              16, 38, 408, 186, hwnd, (HMENU)IDC_GRP_ARR, hinst, NULL);

    g_canvas = CreateWindowW(L"CrossMouseArrangeCanvas", L"",
                             WS_CHILD | WS_VISIBLE,
                             28, 58, 384, 126, hwnd, (HMENU)IDC_ARRANGE_CANVAS, hinst, NULL);

    g_lbl_arr_info = CreateWindowW(L"STATIC", L"Drag screen 2 to set position",
                                   WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS,
                                   28, 194, 300, 20, hwnd, (HMENU)IDC_ARR_INFO, hinst, NULL);

    g_btn_reset = CreateWindowW(L"BUTTON", L"Reset",
                                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                336, 190, 76, 25, hwnd, (HMENU)IDC_RESET_LAYOUT_BTN, hinst, NULL);

    /* Settings group */
    g_grp_set = CreateWindowW(L"BUTTON", L"Settings",
                              WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                              16, 232, 408, 84, hwnd, (HMENU)IDC_GRP_SET, hinst, NULL);

    g_rad_master = CreateWindowW(L"BUTTON", L"Master (Share this PC)",
                                 WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP,
                                 30, 254, 180, 22, hwnd, (HMENU)IDC_RADIO_MASTER, hinst, NULL);

    g_rad_client = CreateWindowW(L"BUTTON", L"Client (Auto-connect)",
                                 WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
                                 224, 254, 180, 22, hwnd, (HMENU)IDC_RADIO_CLIENT, hinst, NULL);

    g_chk_swap = CreateWindowW(L"BUTTON", L"Swap Ctrl <-> Cmd",
                               WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                               30, 282, 180, 22, hwnd, (HMENU)IDC_SWAP_CHK, hinst, NULL);

    g_lbl_host = CreateWindowW(L"STATIC", L"Master IP:",
                               WS_CHILD | WS_VISIBLE,
                               30, 312, 72, 20, hwnd, (HMENU)IDC_HOST_LABEL, hinst, NULL);

    g_edt_host = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"auto",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 106, 309, 222, 24, hwnd, (HMENU)IDC_HOST_EDIT, hinst, NULL);

    g_btn_apply = CreateWindowW(L"BUTTON", L"Connect",
                                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                336, 308, 76, 26, hwnd, (HMENU)IDC_APPLY_BTN, hinst, NULL);

    /* Logs & footer */
    g_txt_log = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                16, 326, 408, 122, hwnd, (HMENU)IDC_LOG_BOX, hinst, NULL);

    g_btn_clear = CreateWindowW(L"BUTTON", L"Clear Logs",
                                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                16, 458, 92, 28, hwnd, (HMENU)IDC_CLEAR_BTN, hinst, NULL);

    g_btn_service = CreateWindowW(L"BUTTON",
                                  g_ui_service_mode ? L"Uninstall Service" : L"Install Service",
                                  WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  114, 458, 126, 28, hwnd, (HMENU)IDC_SERVICE_BTN, hinst, NULL);

    g_btn_quit = CreateWindowW(L"BUTTON", L"Quit",
                               WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                               340, 458, 84, 28, hwnd, (HMENU)IDC_QUIT_BTN, hinst, NULL);

    SendMessageW(g_lbl_status, WM_SETFONT, (WPARAM)g_font_bold, TRUE);
    SendMessageW(g_txt_log, WM_SETFONT, (WPARAM)g_font_mono, TRUE);

    HWND ui_ctrls[] = {
        g_grp_arr, g_lbl_arr_info, g_btn_reset,
        g_grp_set, g_rad_master, g_rad_client, g_chk_swap,
        g_lbl_host, g_edt_host, g_btn_apply, g_btn_clear, g_btn_service, g_btn_quit
    };
    for (size_t i = 0; i < sizeof(ui_ctrls) / sizeof(ui_ctrls[0]); i++) {
        SendMessageW(ui_ctrls[i], WM_SETFONT, (WPARAM)g_font_ui, TRUE);
    }
}

static bool run_elevated_self(const wchar_t *args) {
    wchar_t exe_path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, exe_path, MAX_PATH)) return false;

    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = g_hwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = exe_path;
    sei.lpParameters = args;
    sei.nShow = SW_HIDE;

    if (!ShellExecuteExW(&sei)) return false;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 10000);
        CloseHandle(sei.hProcess);
    }
    return true;
}

static void toggle_windows_service(void) {
    EnableWindow(g_btn_service, FALSE);
    if (!g_ui_service_mode) {
        /* Switch from Portable -> Installed Service */
        cm_app_stop();
        if (run_elevated_self(L"--install-service") && cm_service_is_running()) {
            g_ui_service_mode = true;
            cm_config_set_service_mode(true);
            cm_config_save(&g_ui_cfg);
            for (int i = 0; i < 10; i++) {
                if (cm_service_ipc_reload()) break;
                Sleep(200);
            }
            SetWindowTextW(g_hwnd, L"CrossMouse (Service)");
            SetWindowTextW(g_btn_service, L"Uninstall Service");
            g_last_log_size = -1;
        } else {
            /* User cancelled UAC or install failed: resume portable mode */
            cm_app_start(&g_ui_cfg);
        }
    } else {
        /* Switch from Installed Service -> Portable */
        if (run_elevated_self(L"--uninstall-service") && !cm_service_is_running()) {
            g_ui_service_mode = false;
            cm_config_set_service_mode(false);
            char log_path[512];
            if (cm_app_get_log_path(log_path, sizeof(log_path))) {
                freopen(log_path, "w", stdout);
                freopen(log_path, "w", stderr);
                setvbuf(stdout, NULL, _IOLBF, 0);
                setvbuf(stderr, NULL, _IOLBF, 0);
            }
            SetWindowTextW(g_hwnd, L"CrossMouse");
            SetWindowTextW(g_btn_service, L"Install Service");
            g_last_log_size = -1;
            cm_config_save(&g_ui_cfg);
            cm_app_start(&g_ui_cfg);
        }
    }
    EnableWindow(g_btn_service, TRUE);
    update_status_ui();
}

typedef struct {
    bool manual;
    bool ok;
    cm_update_info_t info;
} win_update_res_t;

static DWORD WINAPI update_check_thread(LPVOID arg) {
    bool manual = (arg != NULL);
    win_update_res_t *res = (win_update_res_t *)calloc(1, sizeof(win_update_res_t));
    if (!res) return 0;
    res->manual = manual;
    res->ok = cm_updater_check(g_ui_service_mode, &res->info);
    if (g_hwnd) {
        PostMessageW(g_hwnd, WM_UPDATE_RESULT, 0, (LPARAM)res);
    } else {
        free(res);
    }
    return 0;
}

static void start_update_check(bool manual) {
    HANDLE h = CreateThread(NULL, 0, update_check_thread, manual ? (LPVOID)1 : NULL, 0, NULL);
    if (h) CloseHandle(h);
}

static void handle_update_result(HWND hwnd, win_update_res_t *res) {
    if (!res) return;
    if (res->ok && res->info.has_update) {
        char body_utf8[2560];
        snprintf(body_utf8, sizeof(body_utf8),
                 "CrossMouse %s is available (you have v%s).\r\n\r\n"
                 "What's New:\r\n%s\r\n\r\n"
                 "Download and update now?",
                 res->info.tag_name, CM_VERSION, res->info.changelog);

        int wlen = MultiByteToWideChar(CP_UTF8, 0, body_utf8, -1, NULL, 0);
        wchar_t *wbody = (wlen > 0) ? (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t)) : NULL;
        if (wbody) {
            MultiByteToWideChar(CP_UTF8, 0, body_utf8, -1, wbody, wlen);
            int ans = MessageBoxW(hwnd, wbody, L"CrossMouse Update Available",
                                  MB_YESNO | MB_ICONINFORMATION | MB_SETFOREGROUND);
            free(wbody);
            if (ans == IDYES) {
                if (cm_updater_apply(&res->info, g_ui_service_mode)) {
                    DestroyWindow(hwnd);
                } else {
                    wchar_t wurl[256];
                    MultiByteToWideChar(CP_UTF8, 0, res->info.html_url, -1, wurl, 256);
                    ShellExecuteW(NULL, L"open", wurl, NULL, NULL, SW_SHOWNORMAL);
                }
            }
        }
    } else if (res->manual) {
        if (res->ok) {
            wchar_t msg[128];
            _snwprintf(msg, 128, L"You're up to date! (CrossMouse v%hs)", CM_VERSION);
            msg[127] = L'\0';
            MessageBoxW(hwnd, msg, L"CrossMouse", MB_OK | MB_ICONINFORMATION);
        } else {
            MessageBoxW(hwnd, L"Could not check for updates. Please check your internet connection.",
                        L"CrossMouse", MB_OK | MB_ICONWARNING);
        }
    }
    free(res);
}

static LRESULT CALLBACK main_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_TRAY_ICON:
            if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
                show_main_window();
            } else if (lParam == WM_RBUTTONUP) {
                show_tray_menu(hwnd);
            }
            return 0;
        case WM_TIMER:
            if (wParam == TRAY_TIMER_ID) {
                update_status_ui();
            }
            return 0;
        case WM_UPDATE_RESULT:
            handle_update_result(hwnd, (win_update_res_t *)lParam);
            return 0;
        case WM_CTLCOLORSTATIC: {
            HWND target = (HWND)lParam;
            HDC hdc = (HDC)wParam;
            if (target == g_lbl_status) {
                SetTextColor(hdc, g_status_color);
                SetBkMode(hdc, TRANSPARENT);
                return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
            }
            if (target == g_txt_log) {
                SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
                return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == IDM_OPEN_WIN) {
                show_main_window();
            } else if (id == IDM_CHECK_UPDATE) {
                start_update_check(true);
            } else if (id == IDM_QUIT || id == IDC_QUIT_BTN) {
                DestroyWindow(hwnd);
            } else if (id == IDC_CLEAR_BTN && code == BN_CLICKED) {
                clear_logs();
            } else if (id == IDC_SERVICE_BTN && code == BN_CLICKED) {
                toggle_windows_service();
            } else if (id == IDC_RESET_LAYOUT_BTN && code == BN_CLICKED) {
                static const cm_edge_t def_edges[CM_MAX_CLIENTS] = {
                    CM_EDGE_RIGHT, CM_EDGE_LEFT, CM_EDGE_TOP, CM_EDGE_BOTTOM
                };
                cm_client_info_t raw[CM_MAX_CLIENTS];
                int cnt = ui_get_clients(raw);
                if (cnt > 0) {
                    int idx = 0;
                    for (int i = 0; i < CM_MAX_CLIENTS; i++) {
                        if (!raw[i].connected) continue;
                        cm_edge_t e = def_edges[idx % CM_MAX_CLIENTS];
                        idx++;
                        ui_update_client_layout(i, e, 0);
                        cm_config_set_client_layout(&g_ui_cfg, raw[i].ip, e, 0);
                    }
                }
                g_ui_cfg.edge = CM_EDGE_RIGHT;
                g_ui_cfg.edge_offset = 0;
                cm_config_save(&g_ui_cfg);
                if (g_canvas) InvalidateRect(g_canvas, NULL, FALSE);
            } else if (id == IDC_RADIO_MASTER && code == BN_CLICKED) {
                g_ui_cfg.role = ROLE_MASTER;
                sync_controls_from_cfg();
                restart_service();
            } else if (id == IDC_RADIO_CLIENT && code == BN_CLICKED) {
                g_ui_cfg.role = ROLE_CLIENT;
                sync_controls_from_cfg();
                restart_service();
            } else if (id == IDC_APPLY_BTN && code == BN_CLICKED) {
                wchar_t whost[128];
                GetWindowTextW(g_edt_host, whost, 128);
                char host[128];
                WideCharToMultiByte(CP_UTF8, 0, whost, -1, host, sizeof(host), NULL, NULL);
                if (!host[0]) snprintf(host, sizeof(host), "auto");
                snprintf(g_ui_cfg.peer_host, sizeof(g_ui_cfg.peer_host), "%s", host);
                restart_service();
            } else if (id == IDC_SWAP_CHK && code == BN_CLICKED) {
                g_ui_cfg.swap_cmd_ctrl =
                    (SendMessageW(g_chk_swap, BM_GETCHECK, 0, 0) == BST_CHECKED);
                restart_service();
            }
            return 0;
        }
        case WM_POWERBROADCAST:
            if ((wParam == PBT_APMSUSPEND || wParam == PBT_APMRESUMEAUTOMATIC) && !g_ui_service_mode) {
                cm_app_on_sleep_wake();
            }
            return TRUE;
        case WM_CLOSE:
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, TRAY_TIMER_ID);
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            if (!g_ui_service_mode) {
                cm_app_stop();
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int cm_ui_run(cm_config_t *initial_cfg) {
    g_ui_service_mode = cm_service_is_running();
    if (g_ui_service_mode) {
        cm_config_set_service_mode(true);
        cm_config_load(&g_ui_cfg);
    } else {
        char log_path[512];
        if (cm_app_get_log_path(log_path, sizeof(log_path))) {
            freopen(log_path, "w", stdout);
            freopen(log_path, "w", stderr);
            setvbuf(stdout, NULL, _IOLBF, 0);
            setvbuf(stderr, NULL, _IOLBF, 0);
        }
        g_ui_cfg = *initial_cfg;
    }

    if (g_ui_cfg.role == ROLE_NONE) {
        g_ui_cfg.role = ROLE_CLIENT;
        g_ui_cfg.swap_cmd_ctrl = true;
    }

    HINSTANCE hinst = GetModuleHandleW(NULL);
    HICON icon = LoadIconW(hinst, MAKEINTRESOURCEW(1));
    if (!icon) {
        icon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
    }

    WNDCLASSW cwc;
    ZeroMemory(&cwc, sizeof(cwc));
    cwc.lpfnWndProc = arrange_canvas_proc;
    cwc.hInstance = hinst;
    cwc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    cwc.lpszClassName = L"CrossMouseArrangeCanvas";
    RegisterClassW(&cwc);

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = main_wnd_proc;
    wc.hInstance = hinst;
    wc.hIcon = icon;
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"CrossMouseMainWnd";
    RegisterClassW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = { 0, 0, 440, 496 };
    AdjustWindowRect(&rc, style, FALSE);

    const wchar_t *win_title = g_ui_service_mode ? L"CrossMouse (Service)" : L"CrossMouse";
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, win_title, style,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             rc.right - rc.left, rc.bottom - rc.top,
                             NULL, NULL, hinst, NULL);
    if (!g_hwnd) {
        return 1;
    }

    create_controls(g_hwnd, hinst);
    sync_controls_from_cfg();

    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY_ICON;
    g_nid.hIcon = icon;
    wcscpy(g_nid.szTip, L"CrossMouse");
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    if (!g_ui_service_mode) {
        cm_app_start(&g_ui_cfg);
    }
    update_status_ui();
    SetTimer(g_hwnd, TRAY_TIMER_ID, 500, NULL);
    start_update_check(false);
    ShowWindow(g_hwnd, SW_SHOWNORMAL);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

#endif /* _WIN32 */
