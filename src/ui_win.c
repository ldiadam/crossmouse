#ifdef _WIN32

#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>

#define WM_TRAY_ICON (WM_APP + 10)
#define TRAY_TIMER_ID 1

enum {
    IDM_OPEN_WIN = 1001,
    IDM_QUIT,
    IDC_STATUS = 2001,
    IDC_RADIO_MASTER,
    IDC_RADIO_CLIENT,
    IDC_EDGE_COMBO,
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
static HWND g_rad_master = NULL;
static HWND g_rad_client = NULL;
static HWND g_cmb_edge = NULL;
static HWND g_chk_swap = NULL;
static HWND g_edt_host = NULL;
static HWND g_btn_apply = NULL;
static HWND g_txt_log = NULL;
static HFONT g_font_ui = NULL;
static HFONT g_font_bold = NULL;
static HFONT g_font_mono = NULL;
static COLORREF g_status_color = RGB(100, 100, 100);
static long g_last_log_size = -1;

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

    refresh_log_box();
}

static void sync_controls_from_cfg(void) {
    SendMessageW(g_rad_master, BM_SETCHECK, g_ui_cfg.role == ROLE_MASTER ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_rad_client, BM_SETCHECK, g_ui_cfg.role == ROLE_CLIENT ? BST_CHECKED : BST_UNCHECKED, 0);
    int idx = 1;
    switch (g_ui_cfg.edge) {
        case CM_EDGE_LEFT: idx = 0; break;
        case CM_EDGE_RIGHT: idx = 1; break;
        case CM_EDGE_TOP: idx = 2; break;
        case CM_EDGE_BOTTOM: idx = 3; break;
    }
    SendMessageW(g_cmb_edge, CB_SETCURSEL, (WPARAM)idx, 0);
    SendMessageW(g_chk_swap, BM_SETCHECK, g_ui_cfg.swap_cmd_ctrl ? BST_CHECKED : BST_UNCHECKED, 0);

    if (g_edt_host) {
        wchar_t whost[128];
        const char *host = g_ui_cfg.peer_host[0] ? g_ui_cfg.peer_host : "auto";
        MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 128);
        SetWindowTextW(g_edt_host, whost);
        BOOL is_client = (g_ui_cfg.role == ROLE_CLIENT);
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
                                 16, 14, 388, 24, hwnd, (HMENU)IDC_STATUS, hinst, NULL);

    HWND grp = CreateWindowW(L"BUTTON", L"Settings",
                             WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                             16, 42, 388, 124, hwnd, NULL, hinst, NULL);

    g_rad_master = CreateWindowW(L"BUTTON", L"Master (Share this PC)",
                                 WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP,
                                 30, 66, 174, 22, hwnd, (HMENU)IDC_RADIO_MASTER, hinst, NULL);

    g_rad_client = CreateWindowW(L"BUTTON", L"Client (Auto-connect)",
                                 WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
                                 214, 66, 174, 22, hwnd, (HMENU)IDC_RADIO_CLIENT, hinst, NULL);

    HWND lbl_edge = CreateWindowW(L"STATIC", L"Screen Edge:",
                                  WS_CHILD | WS_VISIBLE,
                                  30, 100, 82, 20, hwnd, NULL, hinst, NULL);

    g_cmb_edge = CreateWindowW(L"COMBOBOX", L"",
                               WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                               116, 96, 100, 120, hwnd, (HMENU)IDC_EDGE_COMBO, hinst, NULL);
    SendMessageW(g_cmb_edge, CB_ADDSTRING, 0, (LPARAM)L"Left");
    SendMessageW(g_cmb_edge, CB_ADDSTRING, 0, (LPARAM)L"Right");
    SendMessageW(g_cmb_edge, CB_ADDSTRING, 0, (LPARAM)L"Top");
    SendMessageW(g_cmb_edge, CB_ADDSTRING, 0, (LPARAM)L"Bottom");

    g_chk_swap = CreateWindowW(L"BUTTON", L"Swap Ctrl <-> Cmd",
                               WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                               232, 98, 156, 22, hwnd, (HMENU)IDC_SWAP_CHK, hinst, NULL);

    HWND lbl_host = CreateWindowW(L"STATIC", L"Master IP:",
                                  WS_CHILD | WS_VISIBLE,
                                  30, 134, 82, 20, hwnd, NULL, hinst, NULL);

    g_edt_host = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"auto",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 116, 130, 194, 24, hwnd, (HMENU)IDC_HOST_EDIT, hinst, NULL);

    g_btn_apply = CreateWindowW(L"BUTTON", L"Connect",
                                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                318, 129, 72, 26, hwnd, (HMENU)IDC_APPLY_BTN, hinst, NULL);

    g_txt_log = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                16, 178, 388, 134, hwnd, (HMENU)IDC_LOG_BOX, hinst, NULL);

    HWND btn_clear = CreateWindowW(L"BUTTON", L"Clear Logs",
                                   WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                   16, 322, 92, 28, hwnd, (HMENU)IDC_CLEAR_BTN, hinst, NULL);

    HWND btn_quit = CreateWindowW(L"BUTTON", L"Quit",
                                  WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  320, 322, 84, 28, hwnd, (HMENU)IDC_QUIT_BTN, hinst, NULL);

    SendMessageW(g_lbl_status, WM_SETFONT, (WPARAM)g_font_bold, TRUE);
    SendMessageW(g_txt_log, WM_SETFONT, (WPARAM)g_font_mono, TRUE);

    HWND ui_ctrls[] = { grp, g_rad_master, g_rad_client, lbl_edge,
                        g_cmb_edge, g_chk_swap, lbl_host, g_edt_host, g_btn_apply,
                        btn_clear, btn_quit };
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
            } else if (id == IDC_EDGE_COMBO && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(g_cmb_edge, CB_GETCURSEL, 0, 0);
                static const cm_edge_t edges[4] = {
                    CM_EDGE_LEFT, CM_EDGE_RIGHT, CM_EDGE_TOP, CM_EDGE_BOTTOM
                };
                if (sel >= 0 && sel < 4) {
                    g_ui_cfg.edge = edges[sel];
                    restart_service();
                }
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
    RECT rc = { 0, 0, 420, 362 };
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
