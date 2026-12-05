#ifdef _WIN32

#include "ui.h"

#include <stdio.h>
#include <windows.h>
#include <shellapi.h>

#define WM_TRAY_ICON (WM_APP + 10)
#define TRAY_TIMER_ID 1

enum {
    IDM_STATUS = 1001,
    IDM_MASTER,
    IDM_CLIENT,
    IDM_EDGE_LEFT,
    IDM_EDGE_RIGHT,
    IDM_EDGE_TOP,
    IDM_EDGE_BOTTOM,
    IDM_SWAP_MODS,
    IDM_QUIT
};

static cm_config_t g_ui_cfg;
static NOTIFYICONDATAW g_nid;
static HWND g_hwnd = NULL;

static void update_tray_tooltip(void) {
    char status[128];
    cm_app_get_status(status, sizeof(status));

    wchar_t wstatus[128];
    MultiByteToWideChar(CP_UTF8, 0, status, -1, wstatus, 128);
    _snwprintf(g_nid.szTip, sizeof(g_nid.szTip) / sizeof(wchar_t), L"CrossMouse: %ls", wstatus);
    g_nid.szTip[(sizeof(g_nid.szTip) / sizeof(wchar_t)) - 1] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

static void restart_service(void) {
    cm_config_save(&g_ui_cfg);
    cm_app_start(&g_ui_cfg);
    update_tray_tooltip();
}

static void show_tray_menu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    char status[128];
    cm_app_get_status(status, sizeof(status));
    wchar_t wstatus[128];
    MultiByteToWideChar(CP_UTF8, 0, status, -1, wstatus, 128);

    AppendMenuW(menu, MF_STRING | MF_GRAYED, IDM_STATUS, wstatus);
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);

    AppendMenuW(menu, MF_STRING | (g_ui_cfg.role == ROLE_MASTER ? MF_CHECKED : 0),
                IDM_MASTER, L"Master (Share this PC)");
    AppendMenuW(menu, MF_STRING | (g_ui_cfg.role == ROLE_CLIENT ? MF_CHECKED : 0),
                IDM_CLIENT, L"Client (Control this PC)");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);

    AppendMenuW(menu, MF_STRING | (g_ui_cfg.edge == CM_EDGE_LEFT ? MF_CHECKED : 0),
                IDM_EDGE_LEFT, L"Edge: Left");
    AppendMenuW(menu, MF_STRING | (g_ui_cfg.edge == CM_EDGE_RIGHT ? MF_CHECKED : 0),
                IDM_EDGE_RIGHT, L"Edge: Right");
    AppendMenuW(menu, MF_STRING | (g_ui_cfg.edge == CM_EDGE_TOP ? MF_CHECKED : 0),
                IDM_EDGE_TOP, L"Edge: Top");
    AppendMenuW(menu, MF_STRING | (g_ui_cfg.edge == CM_EDGE_BOTTOM ? MF_CHECKED : 0),
                IDM_EDGE_BOTTOM, L"Edge: Bottom");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);

    AppendMenuW(menu, MF_STRING | (g_ui_cfg.swap_cmd_ctrl ? MF_CHECKED : 0),
                IDM_SWAP_MODS, L"Swap Ctrl <-> Cmd");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);

    AppendMenuW(menu, MF_STRING, IDM_QUIT, L"Quit CrossMouse");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

static LRESULT CALLBACK tray_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_TRAY_ICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP) {
                show_tray_menu(hwnd);
            }
            return 0;
        case WM_TIMER:
            if (wParam == TRAY_TIMER_ID) {
                update_tray_tooltip();
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IDM_MASTER:
                    g_ui_cfg.role = ROLE_MASTER;
                    restart_service();
                    break;
                case IDM_CLIENT:
                    g_ui_cfg.role = ROLE_CLIENT;
                    restart_service();
                    break;
                case IDM_EDGE_LEFT:
                    g_ui_cfg.edge = CM_EDGE_LEFT;
                    restart_service();
                    break;
                case IDM_EDGE_RIGHT:
                    g_ui_cfg.edge = CM_EDGE_RIGHT;
                    restart_service();
                    break;
                case IDM_EDGE_TOP:
                    g_ui_cfg.edge = CM_EDGE_TOP;
                    restart_service();
                    break;
                case IDM_EDGE_BOTTOM:
                    g_ui_cfg.edge = CM_EDGE_BOTTOM;
                    restart_service();
                    break;
                case IDM_SWAP_MODS:
                    g_ui_cfg.swap_cmd_ctrl = !g_ui_cfg.swap_cmd_ctrl;
                    restart_service();
                    break;
                case IDM_QUIT:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;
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
    g_ui_cfg = *initial_cfg;
    if (g_ui_cfg.role == ROLE_NONE) {
        g_ui_cfg.role = ROLE_CLIENT;
        g_ui_cfg.swap_cmd_ctrl = true;
    }

    HWND con = GetConsoleWindow();
    if (con) {
        ShowWindow(con, SW_HIDE);
    }

    HINSTANCE hinst = GetModuleHandleW(NULL);
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = tray_wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"CrossMouseTrayWnd";
    RegisterClassW(&wc);

    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"CrossMouse", 0,
                             0, 0, 0, 0, HWND_MESSAGE, NULL, hinst, NULL);
    if (!g_hwnd) {
        return 1;
    }

    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY_ICON;
    g_nid.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(1));
    if (!g_nid.hIcon) {
        g_nid.hIcon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
    }
    wcscpy(g_nid.szTip, L"CrossMouse");
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    cm_app_start(&g_ui_cfg);
    update_tray_tooltip();
    SetTimer(g_hwnd, TRAY_TIMER_ID, 1000, NULL);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

#endif /* _WIN32 */
