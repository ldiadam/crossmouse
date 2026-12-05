#ifdef _WIN32

#include "ui.h"
#include "platform.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#define WM_TRAY_ICON (WM_APP + 10)
#define TRAY_TIMER_ID 1

enum {
    IDM_OPEN_WIN = 1001,
    IDM_QUIT,
    IDC_STATUS = 2001,
    IDC_ARRANGE_CANVAS,
    IDC_SCALE_SLIDER,
    IDC_SCALE_LABEL,
    IDC_RESET_LAYOUT_BTN,
    IDC_RADIO_MASTER,
    IDC_RADIO_CLIENT,
    IDC_SWAP_CHK,
    IDC_HOST_EDIT,
    IDC_APPLY_BTN,
    IDC_LOG_BOX,
    IDC_CLEAR_BTN,
    IDC_QUIT_BTN
};

static cm_config_t g_ui_cfg;
static NOTIFYICONDATAW g_nid;
static HWND g_hwnd = NULL;
static HWND g_lbl_status = NULL;
static HWND g_canvas = NULL;
static HWND g_sld_scale = NULL;
static HWND g_lbl_scale = NULL;
static HWND g_btn_reset = NULL;
static HWND g_rad_master = NULL;
static HWND g_rad_client = NULL;
static HWND g_chk_swap = NULL;
static HWND g_edt_host = NULL;
static HWND g_btn_apply = NULL;
static HWND g_txt_log = NULL;
static HFONT g_font_ui = NULL;
static HFONT g_font_bold = NULL;
static HFONT g_font_num = NULL;
static HFONT g_font_small = NULL;
static HFONT g_font_mono = NULL;
static COLORREF g_status_color = RGB(100, 100, 100);
static long g_last_log_size = -1;

/* Screen Adjuster canvas state */
static bool g_dragging = false;
static bool g_hover_client = false;
static double g_drag_grab_dx = 0.0;
static double g_drag_grab_dy = 0.0;
static int g_last_peer_w = 0;
static int g_last_peer_h = 0;

static void get_display_sizes(int *mw, int *mh, int *cw, int *ch, bool *has_peer) {
    int lmw = 1920, lmh = 1080;
    cm_platform_get_screen_size(&lmw, &lmh);
    if (lmw <= 0) lmw = 1920;
    if (lmh <= 0) lmh = 1080;

    int lcw = 0, lch = 0;
    bool peer = cm_app_get_peer_screen(&lcw, &lch);
    if (!peer || lcw <= 0 || lch <= 0) {
        lcw = lmw;
        lch = lmh;
        peer = false;
    }

    if (mw) *mw = lmw;
    if (mh) *mh = lmh;
    if (cw) *cw = lcw;
    if (ch) *ch = lch;
    if (has_peer) *has_peer = peer;
}

typedef struct {
    double px_scale;
    double origin_x;
    double origin_y;
    RECT master_rc;
    RECT client_rc;
    double cx, cy, cw_v, ch_v;
    int mw, mh, cw, ch;
    bool has_peer;
} canvas_geom_t;

static void compute_canvas_geom(int canvas_w, int canvas_h, canvas_geom_t *g) {
    memset(g, 0, sizeof(*g));
    get_display_sizes(&g->mw, &g->mh, &g->cw, &g->ch, &g->has_peer);

    cm_layout_t layout = {
        .edge = g_ui_cfg.edge,
        .edge_offset = g_ui_cfg.edge_offset,
        .client_scale = g_ui_cfg.client_scale
    };
    cm_layout_normalize(&layout);
    cm_layout_client_rect(&layout, g->mw, g->mh, g->cw, g->ch, &g->cx, &g->cy, &g->cw_v, &g->ch_v);

    double pad = 12.0;
    double avail_w = (double)canvas_w - pad * 2.0;
    double avail_h = (double)canvas_h - pad * 2.0;
    if (avail_w < 40.0) avail_w = 40.0;
    if (avail_h < 40.0) avail_h = 40.0;

    /* Symmetric extent around master center so master stays rock-steady while dragging */
    double max_side_w = (double)g->mw * 0.5 + g->cw_v;
    double max_side_h = (double)g->mh * 0.5 + g->ch_v;
    double ref_w = (double)g->mw * 0.5 + ((double)g->mw > (double)g->cw ? (double)g->mw : (double)g->cw);
    double ref_h = (double)g->mh * 0.5 + ((double)g->mh > (double)g->ch ? (double)g->mh : (double)g->ch);
    if (max_side_w < ref_w) max_side_w = ref_w;
    if (max_side_h < ref_h) max_side_h = ref_h;

    double sx = avail_w / (max_side_w * 2.0);
    double sy = avail_h / (max_side_h * 2.0);
    g->px_scale = (sx < sy) ? sx : sy;

    g->origin_x = (double)canvas_w * 0.5 - (double)g->mw * 0.5 * g->px_scale;
    g->origin_y = (double)canvas_h * 0.5 - (double)g->mh * 0.5 * g->px_scale;

    g->master_rc.left   = (LONG)lround(g->origin_x);
    g->master_rc.top    = (LONG)lround(g->origin_y);
    g->master_rc.right  = (LONG)lround(g->origin_x + (double)g->mw * g->px_scale);
    g->master_rc.bottom = (LONG)lround(g->origin_y + (double)g->mh * g->px_scale);

    g->client_rc.left   = (LONG)lround(g->origin_x + g->cx * g->px_scale);
    g->client_rc.top    = (LONG)lround(g->origin_y + g->cy * g->px_scale);
    g->client_rc.right  = (LONG)lround(g->origin_x + (g->cx + g->cw_v) * g->px_scale);
    g->client_rc.bottom = (LONG)lround(g->origin_y + (g->cy + g->ch_v) * g->px_scale);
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

    if (g_ui_cfg.role == ROLE_CLIENT) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(156, 163, 175));
        SelectObject(hdc, g_font_ui);
        DrawTextW(hdc, L"Display arrangement is configured on the Master", -1, &cr,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        canvas_geom_t g;
        compute_canvas_geom(w, h, &g);

        wchar_t sub1[32];
        _snwprintf(sub1, 32, L"%dx%d", g.mw, g.mh);
        sub1[31] = L'\0';

        wchar_t sub2[32];
        if (g.has_peer) {
            _snwprintf(sub2, 32, L"%dx%d", g.cw, g.ch);
        } else {
            _snwprintf(sub2, 32, L"Client");
        }
        sub2[31] = L'\0';

        draw_monitor_card(hdc, g.master_rc, RGB(37, 99, 235), RGB(147, 197, 253), L"1", sub1);

        COLORREF c_fill = g.has_peer ? RGB(22, 163, 74) : RGB(59, 74, 92);
        COLORREF c_border = (g_dragging || g_hover_client) ? RGB(250, 204, 21)
                            : (g.has_peer ? RGB(134, 239, 172) : RGB(148, 163, 184));
        draw_monitor_card(hdc, g.client_rc, c_fill, c_border, L"2", sub2);

        /* Highlight the shared active crossing zone */
        HPEN seam_pen = CreatePen(PS_SOLID, 3, RGB(56, 189, 248));
        HGDIOBJ old_pen = SelectObject(hdc, seam_pen);
        if (g_ui_cfg.edge == CM_EDGE_RIGHT || g_ui_cfg.edge == CM_EDGE_LEFT) {
            LONG sx = (g_ui_cfg.edge == CM_EDGE_RIGHT) ? g.master_rc.right : g.master_rc.left;
            LONG sy1 = (g.master_rc.top > g.client_rc.top) ? g.master_rc.top : g.client_rc.top;
            LONG sy2 = (g.master_rc.bottom < g.client_rc.bottom) ? g.master_rc.bottom : g.client_rc.bottom;
            if (sy2 > sy1) {
                MoveToEx(hdc, sx, sy1 + 2, NULL);
                LineTo(hdc, sx, sy2 - 2);
            }
        } else {
            LONG sy = (g_ui_cfg.edge == CM_EDGE_BOTTOM) ? g.master_rc.bottom : g.master_rc.top;
            LONG sx1 = (g.master_rc.left > g.client_rc.left) ? g.master_rc.left : g.client_rc.left;
            LONG sx2 = (g.master_rc.right < g.client_rc.right) ? g.master_rc.right : g.client_rc.right;
            if (sx2 > sx1) {
                MoveToEx(hdc, sx1 + 2, sy, NULL);
                LineTo(hdc, sx2 - 2, sy);
            }
        }
        SelectObject(hdc, old_pen);
        DeleteObject(seam_pen);

        /* Subtle hint in bottom-left */
        RECT hint_rc = { 8, h - 18, w - 8, h - 2 };
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(148, 163, 184));
        SelectObject(hdc, g_font_small);
        DrawTextW(hdc, L"Drag screen 2 to position", -1, &hint_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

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
            if (g_ui_cfg.role == ROLE_CLIENT) return 0;
            RECT cr;
            GetClientRect(hwnd, &cr);
            canvas_geom_t g;
            compute_canvas_geom(cr.right - cr.left, cr.bottom - cr.top, &g);

            POINT pt = { (SHORT)LOWORD(lParam), (SHORT)HIWORD(lParam) };
            if (PtInRect(&g.client_rc, pt)) {
                g_dragging = true;
                SetCapture(hwnd);
                double mx = ((double)pt.x - g.origin_x) / g.px_scale;
                double my = ((double)pt.y - g.origin_y) / g.px_scale;
                g_drag_grab_dx = mx - (g.cx + g.cw_v * 0.5);
                g_drag_grab_dy = my - (g.cy + g.ch_v * 0.5);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (g_ui_cfg.role == ROLE_CLIENT) return 0;
            RECT cr;
            GetClientRect(hwnd, &cr);
            canvas_geom_t g;
            compute_canvas_geom(cr.right - cr.left, cr.bottom - cr.top, &g);
            POINT pt = { (SHORT)LOWORD(lParam), (SHORT)HIWORD(lParam) };

            if (g_dragging) {
                double mx = ((double)pt.x - g.origin_x) / g.px_scale;
                double my = ((double)pt.y - g.origin_y) / g.px_scale;
                double drag_cx = mx - g_drag_grab_dx;
                double drag_cy = my - g_drag_grab_dy;

                cm_edge_t new_edge = g_ui_cfg.edge;
                int new_offset = g_ui_cfg.edge_offset;
                cm_layout_snap_from_drag(g.mw, g.mh, g.cw, g.ch, g_ui_cfg.client_scale,
                                         drag_cx, drag_cy, &new_edge, &new_offset);
                if (new_edge != g_ui_cfg.edge || new_offset != g_ui_cfg.edge_offset) {
                    g_ui_cfg.edge = new_edge;
                    g_ui_cfg.edge_offset = new_offset;
                    cm_app_update_layout(g_ui_cfg.edge, g_ui_cfg.edge_offset, g_ui_cfg.client_scale);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else {
                bool hover = PtInRect(&g.client_rc, pt) != 0;
                if (hover != g_hover_client) {
                    g_hover_client = hover;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                SetCursor(LoadCursorW(NULL, hover ? MAKEINTRESOURCEW(32646) : MAKEINTRESOURCEW(32512)));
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

static void update_status_ui(void) {
    char status[256];
    cm_app_get_status(status, sizeof(status));

    if (strstr(status, "Connected")) {
        g_status_color = RGB(22, 163, 74);
    } else if (strstr(status, "Waiting") || strstr(status, "Searching") || strstr(status, "Connecting")) {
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

    /* Redraw canvas if peer screen resolution changed */
    int pw = 0, ph = 0;
    cm_app_get_peer_screen(&pw, &ph);
    if (pw != g_last_peer_w || ph != g_last_peer_h) {
        g_last_peer_w = pw;
        g_last_peer_h = ph;
        if (g_canvas) InvalidateRect(g_canvas, NULL, FALSE);
    }

    refresh_log_box();
}

static void sync_controls_from_cfg(void) {
    BOOL is_master = (g_ui_cfg.role == ROLE_MASTER);
    BOOL is_client = (g_ui_cfg.role == ROLE_CLIENT);

    SendMessageW(g_rad_master, BM_SETCHECK, is_master ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_rad_client, BM_SETCHECK, is_client ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_chk_swap, BM_SETCHECK, g_ui_cfg.swap_cmd_ctrl ? BST_CHECKED : BST_UNCHECKED, 0);

    int scale = cm_layout_clamp_i(g_ui_cfg.client_scale > 0 ? g_ui_cfg.client_scale : 100, 50, 200);
    g_ui_cfg.client_scale = scale;
    if (g_sld_scale) {
        SendMessageW(g_sld_scale, TBM_SETPOS, TRUE, scale);
        EnableWindow(g_sld_scale, is_master);
    }
    if (g_lbl_scale) {
        wchar_t sbuf[16];
        _snwprintf(sbuf, 16, L"%d%%", scale);
        sbuf[15] = L'\0';
        SetWindowTextW(g_lbl_scale, sbuf);
        EnableWindow(g_lbl_scale, is_master);
    }
    if (g_btn_reset) {
        EnableWindow(g_btn_reset, is_master);
    }
    if (g_canvas) {
        InvalidateRect(g_canvas, NULL, FALSE);
    }

    if (g_edt_host) {
        wchar_t whost[128];
        const char *host = g_ui_cfg.peer_host[0] ? g_ui_cfg.peer_host : "auto";
        MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 128);
        SetWindowTextW(g_edt_host, whost);
        EnableWindow(g_edt_host, is_client);
        EnableWindow(g_btn_apply, is_client);
    }
}

static void restart_service(void) {
    cm_config_save(&g_ui_cfg);
    cm_app_start(&g_ui_cfg);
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

    /* Screen Arrangement group */
    HWND grp_arr = CreateWindowW(L"BUTTON", L"Screen Arrangement",
                                 WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                                 16, 38, 408, 190, hwnd, NULL, hinst, NULL);

    g_canvas = CreateWindowW(L"CrossMouseArrangeCanvas", L"",
                             WS_CHILD | WS_VISIBLE,
                             28, 58, 384, 128, hwnd, (HMENU)IDC_ARRANGE_CANVAS, hinst, NULL);

    HWND lbl_sc_title = CreateWindowW(L"STATIC", L"Client Size:",
                                      WS_CHILD | WS_VISIBLE,
                                      28, 196, 68, 20, hwnd, NULL, hinst, NULL);

    g_sld_scale = CreateWindowW(TRACKBAR_CLASSW, L"",
                                WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                                98, 194, 184, 24, hwnd, (HMENU)IDC_SCALE_SLIDER, hinst, NULL);
    SendMessageW(g_sld_scale, TBM_SETRANGE, TRUE, MAKELONG(50, 200));
    SendMessageW(g_sld_scale, TBM_SETPAGESIZE, 0, 10);

    g_lbl_scale = CreateWindowW(L"STATIC", L"100%",
                                WS_CHILD | WS_VISIBLE | SS_RIGHT,
                                286, 196, 40, 20, hwnd, (HMENU)IDC_SCALE_LABEL, hinst, NULL);

    g_btn_reset = CreateWindowW(L"BUTTON", L"Reset",
                                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                336, 193, 76, 25, hwnd, (HMENU)IDC_RESET_LAYOUT_BTN, hinst, NULL);

    /* Settings group */
    HWND grp_set = CreateWindowW(L"BUTTON", L"Settings",
                                 WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                                 16, 236, 408, 114, hwnd, NULL, hinst, NULL);

    g_rad_master = CreateWindowW(L"BUTTON", L"Master (Share this PC)",
                                 WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP,
                                 30, 258, 180, 22, hwnd, (HMENU)IDC_RADIO_MASTER, hinst, NULL);

    g_rad_client = CreateWindowW(L"BUTTON", L"Client (Auto-connect)",
                                 WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
                                 224, 258, 180, 22, hwnd, (HMENU)IDC_RADIO_CLIENT, hinst, NULL);

    g_chk_swap = CreateWindowW(L"BUTTON", L"Swap Ctrl <-> Cmd",
                               WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                               30, 286, 180, 22, hwnd, (HMENU)IDC_SWAP_CHK, hinst, NULL);

    HWND lbl_host = CreateWindowW(L"STATIC", L"Master IP:",
                                  WS_CHILD | WS_VISIBLE,
                                  30, 316, 72, 20, hwnd, NULL, hinst, NULL);

    g_edt_host = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"auto",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 106, 313, 222, 24, hwnd, (HMENU)IDC_HOST_EDIT, hinst, NULL);

    g_btn_apply = CreateWindowW(L"BUTTON", L"Connect",
                                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                336, 312, 76, 26, hwnd, (HMENU)IDC_APPLY_BTN, hinst, NULL);

    /* Logs & footer */
    g_txt_log = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                16, 360, 408, 118, hwnd, (HMENU)IDC_LOG_BOX, hinst, NULL);

    HWND btn_clear = CreateWindowW(L"BUTTON", L"Clear Logs",
                                   WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                   16, 488, 92, 28, hwnd, (HMENU)IDC_CLEAR_BTN, hinst, NULL);

    HWND btn_quit = CreateWindowW(L"BUTTON", L"Quit",
                                  WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  340, 488, 84, 28, hwnd, (HMENU)IDC_QUIT_BTN, hinst, NULL);

    SendMessageW(g_lbl_status, WM_SETFONT, (WPARAM)g_font_bold, TRUE);
    SendMessageW(g_txt_log, WM_SETFONT, (WPARAM)g_font_mono, TRUE);

    HWND ui_ctrls[] = {
        grp_arr, lbl_sc_title, g_lbl_scale, g_btn_reset,
        grp_set, g_rad_master, g_rad_client, g_chk_swap,
        lbl_host, g_edt_host, g_btn_apply, btn_clear, btn_quit
    };
    for (size_t i = 0; i < sizeof(ui_ctrls) / sizeof(ui_ctrls[0]); i++) {
        SendMessageW(ui_ctrls[i], WM_SETFONT, (WPARAM)g_font_ui, TRUE);
    }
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
        case WM_HSCROLL: {
            if ((HWND)lParam == g_sld_scale) {
                int pos = (int)SendMessageW(g_sld_scale, TBM_GETPOS, 0, 0);
                pos = cm_layout_clamp_i(pos, 50, 200);
                if (pos != g_ui_cfg.client_scale) {
                    g_ui_cfg.client_scale = pos;
                    wchar_t sbuf[16];
                    _snwprintf(sbuf, 16, L"%d%%", pos);
                    sbuf[15] = L'\0';
                    SetWindowTextW(g_lbl_scale, sbuf);
                    cm_app_update_layout(g_ui_cfg.edge, g_ui_cfg.edge_offset, g_ui_cfg.client_scale);
                    if (g_canvas) InvalidateRect(g_canvas, NULL, FALSE);
                }
                if (LOWORD(wParam) == TB_ENDTRACK) {
                    cm_config_save(&g_ui_cfg);
                }
            }
            return 0;
        }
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
            } else if (id == IDM_QUIT || id == IDC_QUIT_BTN) {
                DestroyWindow(hwnd);
            } else if (id == IDC_CLEAR_BTN && code == BN_CLICKED) {
                clear_logs();
            } else if (id == IDC_RESET_LAYOUT_BTN && code == BN_CLICKED) {
                g_ui_cfg.edge = CM_EDGE_RIGHT;
                g_ui_cfg.edge_offset = 0;
                g_ui_cfg.client_scale = 100;
                sync_controls_from_cfg();
                cm_app_update_layout(g_ui_cfg.edge, g_ui_cfg.edge_offset, g_ui_cfg.client_scale);
                cm_config_save(&g_ui_cfg);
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
        case WM_DESTROY:
            KillTimer(hwnd, TRAY_TIMER_ID);
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            cm_app_stop();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int cm_ui_run(cm_config_t *initial_cfg) {
    char log_path[512];
    if (cm_app_get_log_path(log_path, sizeof(log_path))) {
        freopen(log_path, "w", stdout);
        freopen(log_path, "w", stderr);
        setvbuf(stdout, NULL, _IOLBF, 0);
        setvbuf(stderr, NULL, _IOLBF, 0);
    }

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    g_ui_cfg = *initial_cfg;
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
    RECT rc = { 0, 0, 440, 528 };
    AdjustWindowRect(&rc, style, FALSE);

    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"CrossMouse", style,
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

    cm_app_start(&g_ui_cfg);
    update_status_ui();
    SetTimer(g_hwnd, TRAY_TIMER_ID, 500, NULL);
    ShowWindow(g_hwnd, SW_SHOWNORMAL);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

#endif /* _WIN32 */
