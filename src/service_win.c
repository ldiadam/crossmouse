#ifdef _WIN32

#include "service_win.h"
#include "app.h"

#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>
#include <windows.h>
#include <wtsapi32.h>

bool cm_service_get_data_dir(char *buf, size_t len) {
    if (!buf || len == 0) return false;
    const char *pd = getenv("ProgramData");
    if (!pd || !pd[0]) pd = "C:\\ProgramData";
    snprintf(buf, len, "%s\\CrossMouse", pd);
    return true;
}

static bool create_permissive_sa(SECURITY_ATTRIBUTES *sa, PSECURITY_DESCRIPTOR *out_sd) {
    ZeroMemory(sa, sizeof(*sa));
    *out_sd = NULL;
    /* SYSTEM: Full, Administrators: Full, Authenticated Users: Read+Write */
    const wchar_t *sddl = L"D:(A;OICI;GA;;;SY)(A;OICI;GA;;;BA)(A;OICI;GRGW;;;AU)";
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, out_sd, NULL)) {
        return false;
    }
    sa->nLength = sizeof(*sa);
    sa->lpSecurityDescriptor = *out_sd;
    sa->bInheritHandle = FALSE;
    return true;
}

void cm_service_ensure_data_dir(void) {
    char dir[512];
    if (!cm_service_get_data_dir(dir, sizeof(dir))) return;
    wchar_t wdir[512];
    MultiByteToWideChar(CP_UTF8, 0, dir, -1, wdir, 512);

    SECURITY_ATTRIBUTES sa;
    PSECURITY_DESCRIPTOR sd = NULL;
    if (create_permissive_sa(&sa, &sd)) {
        CreateDirectoryW(wdir, &sa);
        LocalFree(sd);
    } else {
        CreateDirectoryW(wdir, NULL);
    }
}

bool cm_service_is_running(void) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return false;
    SC_HANDLE svc = OpenServiceW(scm, CM_SERVICE_NAME, SERVICE_QUERY_STATUS);
    if (!svc) {
        CloseServiceHandle(scm);
        return false;
    }
    SERVICE_STATUS st;
    bool running = QueryServiceStatus(svc, &st) && (st.dwCurrentState == SERVICE_RUNNING);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return running;
}

bool cm_service_install(void) {
    cm_service_ensure_data_dir();

    wchar_t exe_path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, exe_path, MAX_PATH)) {
        fprintf(stderr, "[service] Failed to get executable path\n");
        return false;
    }

    wchar_t cmd_line[MAX_PATH + 32];
    _snwprintf(cmd_line, MAX_PATH + 32, L"\"%ls\" --service", exe_path);
    cmd_line[MAX_PATH + 31] = L'\0';

    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!scm) {
        fprintf(stderr, "[service] OpenSCManager failed (err=%lu). Run as Administrator.\n", GetLastError());
        return false;
    }

    SC_HANDLE svc = OpenServiceW(scm, CM_SERVICE_NAME, SERVICE_ALL_ACCESS);
    if (svc) {
        SERVICE_STATUS st;
        if (ControlService(svc, SERVICE_CONTROL_STOP, &st)) {
            for (int i = 0; i < 25; i++) {
                Sleep(200);
                if (QueryServiceStatus(svc, &st) && st.dwCurrentState == SERVICE_STOPPED) {
                    break;
                }
            }
        }
        ChangeServiceConfigW(
            svc, SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
            cmd_line, NULL, NULL, NULL, NULL, NULL, CM_SERVICE_DISPLAY);
    } else {
        svc = CreateServiceW(
            scm, CM_SERVICE_NAME, CM_SERVICE_DISPLAY,
            SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
            SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
            cmd_line, NULL, NULL, NULL, NULL, NULL);
    }

    if (!svc) {
        fprintf(stderr, "[service] CreateService failed (err=%lu)\n", GetLastError());
        CloseServiceHandle(scm);
        return false;
    }

    SERVICE_DESCRIPTIONW desc;
    desc.lpDescription = (LPWSTR)L"CrossMouse background input service (enables UAC and Task Manager support).";
    ChangeServiceConfig2W(svc, SERVICE_CONFIG_DESCRIPTION, &desc);

    if (!StartServiceW(svc, 0, NULL)) {
        DWORD err = GetLastError();
        if (err != ERROR_SERVICE_ALREADY_RUNNING) {
            fprintf(stderr, "[service] StartService warning (err=%lu)\n", err);
        }
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    printf("[service] Installed and started CrossMouseService\n");
    return true;
}

bool cm_service_uninstall(void) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) {
        fprintf(stderr, "[service] OpenSCManager failed (err=%lu). Run as Administrator.\n", GetLastError());
        return false;
    }

    SC_HANDLE svc = OpenServiceW(scm, CM_SERVICE_NAME, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE);
    if (!svc) {
        CloseServiceHandle(scm);
        printf("[service] CrossMouseService is not installed\n");
        return true;
    }

    SERVICE_STATUS st;
    if (ControlService(svc, SERVICE_CONTROL_STOP, &st)) {
        for (int i = 0; i < 25; i++) {
            Sleep(200);
            if (QueryServiceStatus(svc, &st) && st.dwCurrentState == SERVICE_STOPPED) {
                break;
            }
        }
    }

    bool ok = DeleteService(svc) != 0;
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    if (ok) {
        printf("[service] Uninstalled CrossMouseService\n");
    } else {
        fprintf(stderr, "[service] DeleteService failed (err=%lu)\n", GetLastError());
    }
    return ok;
}

/* ---------------- Session 0 Service Controller ---------------- */

static SERVICE_STATUS_HANDLE g_svc_status_handle = NULL;
static SERVICE_STATUS g_svc_status;
static HANDLE g_svc_stop_event = NULL;

static void report_svc_status(DWORD state, DWORD exit_code, DWORD wait_hint) {
    g_svc_status.dwCurrentState = state;
    g_svc_status.dwWin32ExitCode = exit_code;
    g_svc_status.dwWaitHint = wait_hint;
    g_svc_status.dwControlsAccepted = (state == SERVICE_RUNNING)
        ? (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN)
        : 0;
    if (g_svc_status_handle) {
        SetServiceStatus(g_svc_status_handle, &g_svc_status);
    }
}

static void WINAPI service_ctrl_handler(DWORD ctrl) {
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        report_svc_status(SERVICE_STOP_PENDING, NO_ERROR, 3000);
        if (g_svc_stop_event) {
            SetEvent(g_svc_stop_event);
        }
    }
}

static DWORD find_winlogon_pid(DWORD session_id) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe;
    ZeroMemory(&pe, sizeof(pe));
    pe.dwSize = sizeof(pe);
    DWORD found = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"winlogon.exe") == 0) {
                DWORD psid = 0;
                if (ProcessIdToSessionId(pe.th32ProcessID, &psid) && psid == session_id) {
                    found = pe.th32ProcessID;
                    break;
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static HANDLE launch_worker_in_session(DWORD session_id) {
    DWORD wl_pid = find_winlogon_pid(session_id);
    if (wl_pid == 0) return NULL;

    HANDLE wl_proc = OpenProcess(MAXIMUM_ALLOWED, FALSE, wl_pid);
    if (!wl_proc) return NULL;

    HANDLE wl_tok = NULL;
    HANDLE dup_tok = NULL;
    HANDLE worker_proc = NULL;

    if (OpenProcessToken(wl_proc, TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &wl_tok)) {
        if (DuplicateTokenEx(wl_tok, MAXIMUM_ALLOWED, NULL, SecurityIdentification, TokenPrimary, &dup_tok)) {
            wchar_t exe_path[MAX_PATH];
            if (GetModuleFileNameW(NULL, exe_path, MAX_PATH)) {
                wchar_t cmd[MAX_PATH + 32];
                _snwprintf(cmd, MAX_PATH + 32, L"\"%ls\" --service-worker", exe_path);
                cmd[MAX_PATH + 31] = L'\0';

                STARTUPINFOW si;
                PROCESS_INFORMATION pi;
                ZeroMemory(&si, sizeof(si));
                ZeroMemory(&pi, sizeof(pi));
                si.cb = sizeof(si);
                si.lpDesktop = (LPWSTR)L"winsta0\\default";

                if (CreateProcessAsUserW(dup_tok, NULL, cmd, NULL, NULL, FALSE,
                                         CREATE_NO_WINDOW | NORMAL_PRIORITY_CLASS,
                                         NULL, NULL, &si, &pi)) {
                    CloseHandle(pi.hThread);
                    worker_proc = pi.hProcess;
                }
            }
            CloseHandle(dup_tok);
        }
        CloseHandle(wl_tok);
    }
    CloseHandle(wl_proc);
    return worker_proc;
}

static void WINAPI service_main(DWORD argc, LPWSTR *argv) {
    (void)argc;
    (void)argv;

    ZeroMemory(&g_svc_status, sizeof(g_svc_status));
    g_svc_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;

    g_svc_status_handle = RegisterServiceCtrlHandlerW(CM_SERVICE_NAME, service_ctrl_handler);
    if (!g_svc_status_handle) return;

    report_svc_status(SERVICE_START_PENDING, NO_ERROR, 3000);
    cm_service_ensure_data_dir();

    g_svc_stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_svc_stop_event) {
        report_svc_status(SERVICE_STOPPED, GetLastError(), 0);
        return;
    }

    report_svc_status(SERVICE_RUNNING, NO_ERROR, 0);

    HANDLE worker = NULL;
    DWORD worker_sid = 0xFFFFFFFF;

    while (WaitForSingleObject(g_svc_stop_event, 1000) == WAIT_TIMEOUT) {
        DWORD active_sid = WTSGetActiveConsoleSessionId();

        if (worker) {
            DWORD exit_code = STILL_ACTIVE;
            if (!GetExitCodeProcess(worker, &exit_code) || exit_code != STILL_ACTIVE) {
                CloseHandle(worker);
                worker = NULL;
                worker_sid = 0xFFFFFFFF;
            } else if (active_sid != 0xFFFFFFFF && active_sid != worker_sid) {
                TerminateProcess(worker, 0);
                WaitForSingleObject(worker, 2000);
                CloseHandle(worker);
                worker = NULL;
                worker_sid = 0xFFFFFFFF;
            }
        }

        if (!worker && active_sid != 0xFFFFFFFF) {
            worker = launch_worker_in_session(active_sid);
            if (worker) {
                worker_sid = active_sid;
            }
        }
    }

    if (worker) {
        TerminateProcess(worker, 0);
        WaitForSingleObject(worker, 2000);
        CloseHandle(worker);
    }
    CloseHandle(g_svc_stop_event);
    g_svc_stop_event = NULL;
    report_svc_status(SERVICE_STOPPED, NO_ERROR, 0);
}

int cm_service_run_dispatcher(void) {
    SERVICE_TABLE_ENTRYW table[] = {
        { (LPWSTR)CM_SERVICE_NAME, service_main },
        { NULL, NULL }
    };
    return StartServiceCtrlDispatcherW(table) ? 0 : 1;
}

/* ---------------- Session 1+ SYSTEM Worker & Named Pipe IPC ---------------- */

static volatile LONG g_worker_stop = 0;

static void handle_ipc_request(HANDLE pipe) {
    char req[512];
    DWORD read_bytes = 0;
    if (!ReadFile(pipe, req, sizeof(req) - 1, &read_bytes, NULL) || read_bytes == 0) {
        return;
    }
    req[read_bytes] = '\0';
    while (read_bytes > 0 && (req[read_bytes - 1] == '\n' || req[read_bytes - 1] == '\r')) {
        req[--read_bytes] = '\0';
    }

    char resp[1024];
    resp[0] = '\0';

    if (strcmp(req, "STATUS") == 0) {
        char st[256];
        cm_app_get_status(st, sizeof(st));
        snprintf(resp, sizeof(resp), "%s\n", st);
    } else if (strcmp(req, "CLIENTS") == 0) {
        cm_client_info_t clients[CM_MAX_CLIENTS];
        int cnt = cm_app_get_clients(clients);
        int off = snprintf(resp, sizeof(resp), "%d\n", cnt);
        for (int i = 0; i < CM_MAX_CLIENTS && off < (int)sizeof(resp) - 96; i++) {
            if (!clients[i].connected) continue;
            off += snprintf(resp + off, sizeof(resp) - (size_t)off, "%d|%s|%d|%d|%d|%d\n",
                            clients[i].slot, clients[i].ip,
                            clients[i].screen_w, clients[i].screen_h,
                            (int)clients[i].layout.edge, clients[i].layout.edge_offset);
        }
    } else if (strncmp(req, "LAYOUT ", 7) == 0) {
        int slot = -1, edge = 2, offset = 0;
        if (sscanf(req + 7, "%d %d %d", &slot, &edge, &offset) == 3) {
            cm_app_update_client_layout(slot, (cm_edge_t)edge, offset);
            snprintf(resp, sizeof(resp), "OK\n");
        } else {
            snprintf(resp, sizeof(resp), "ERR\n");
        }
    } else if (strcmp(req, "RELOAD") == 0) {
        cm_config_t cfg;
        cm_config_load(&cfg);
        if (cfg.role == ROLE_NONE) {
            cfg.role = ROLE_CLIENT;
            cfg.swap_cmd_ctrl = true;
        }
        cm_app_start(&cfg);
        snprintf(resp, sizeof(resp), "OK\n");
    } else {
        snprintf(resp, sizeof(resp), "ERR\n");
    }

    DWORD written = 0;
    WriteFile(pipe, resp, (DWORD)strlen(resp), &written, NULL);
    FlushFileBuffers(pipe);
}

int cm_service_run_worker(void) {
    cm_config_set_service_mode(true);
    cm_service_ensure_data_dir();

    char log_path[512];
    if (cm_app_get_log_path(log_path, sizeof(log_path))) {
        freopen(log_path, "w", stdout);
        freopen(log_path, "w", stderr);
        setvbuf(stdout, NULL, _IOLBF, 0);
        setvbuf(stderr, NULL, _IOLBF, 0);
    }

    printf("[service] Worker started in interactive session (SYSTEM)\n");
    fflush(stdout);

    cm_config_t cfg;
    cm_config_load(&cfg);
    if (cfg.role == ROLE_NONE) {
        cfg.role = ROLE_CLIENT;
        cfg.swap_cmd_ctrl = true;
        cm_config_save(&cfg);
    }
    cm_app_start(&cfg);

    SECURITY_ATTRIBUTES sa;
    PSECURITY_DESCRIPTOR sd = NULL;
    bool has_sa = create_permissive_sa(&sa, &sd);

    while (!InterlockedCompareExchange(&g_worker_stop, 0, 0)) {
        HANDLE pipe = CreateNamedPipeW(
            CM_PIPE_NAME,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            4, 2048, 2048, 0,
            has_sa ? &sa : NULL);

        if (pipe == INVALID_HANDLE_VALUE) {
            Sleep(500);
            continue;
        }

        BOOL connected = ConnectNamedPipe(pipe, NULL) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (connected) {
            handle_ipc_request(pipe);
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }

    if (sd) LocalFree(sd);
    cm_app_stop();
    return 0;
}

/* ---------------- IPC Client Helpers ---------------- */

static bool ipc_exchange(const char *cmd, char *resp, size_t resp_len) {
    if (!WaitNamedPipeW(CM_PIPE_NAME, 300)) {
        return false;
    }
    HANDLE pipe = CreateFileW(CM_PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (pipe == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    BOOL ok = WriteFile(pipe, cmd, (DWORD)strlen(cmd), &written, NULL);
    if (ok && resp && resp_len > 0) {
        DWORD total = 0;
        DWORD n = 0;
        while (total + 1 < resp_len &&
               ReadFile(pipe, resp + total, (DWORD)(resp_len - 1 - total), &n, NULL) && n > 0) {
            total += n;
        }
        resp[total] = '\0';
        ok = (total > 0);
    }
    CloseHandle(pipe);
    return ok != FALSE;
}

bool cm_service_ipc_get_status(char *buf, size_t len) {
    if (!buf || len == 0) return false;
    char resp[300];
    if (!ipc_exchange("STATUS\n", resp, sizeof(resp))) return false;
    size_t n = strlen(resp);
    while (n > 0 && (resp[n - 1] == '\n' || resp[n - 1] == '\r')) resp[--n] = '\0';
    snprintf(buf, len, "%s", resp);
    return true;
}

int cm_service_ipc_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]) {
    if (out) ZeroMemory(out, sizeof(cm_client_info_t) * CM_MAX_CLIENTS);
    char resp[1024];
    if (!ipc_exchange("CLIENTS\n", resp, sizeof(resp))) return 0;

    int count = 0;
    char *line = resp;
    char *nl = strchr(line, '\n');
    if (!nl) return 0;
    *nl = '\0';
    int expected = atoi(line);
    (void)expected;
    line = nl + 1;

    while (*line) {
        nl = strchr(line, '\n');
        if (nl) *nl = '\0';

        int slot = -1, w = 0, h = 0, edge = 2, off = 0;
        char ip[64] = { 0 };
        if (sscanf(line, "%d|%63[^|]|%d|%d|%d|%d", &slot, ip, &w, &h, &edge, &off) == 6 &&
            slot >= 0 && slot < CM_MAX_CLIENTS) {
            if (out) {
                out[slot].connected = true;
                out[slot].slot = slot;
                snprintf(out[slot].ip, sizeof(out[slot].ip), "%s", ip);
                out[slot].screen_w = w;
                out[slot].screen_h = h;
                out[slot].layout.edge = (cm_edge_t)edge;
                out[slot].layout.edge_offset = off;
                out[slot].layout.client_scale = 100;
            }
            count++;
        }

        if (!nl) break;
        line = nl + 1;
    }
    return count;
}

bool cm_service_ipc_update_layout(int slot, cm_edge_t edge, int edge_offset) {
    char cmd[64];
    char resp[32];
    snprintf(cmd, sizeof(cmd), "LAYOUT %d %d %d\n", slot, (int)edge, edge_offset);
    return ipc_exchange(cmd, resp, sizeof(resp));
}

bool cm_service_ipc_reload(void) {
    char resp[32];
    return ipc_exchange("RELOAD\n", resp, sizeof(resp));
}

#endif /* _WIN32 */
