#ifndef CROSSMOUSE_SERVICE_WIN_H
#define CROSSMOUSE_SERVICE_WIN_H

#ifdef _WIN32

#include <stdbool.h>
#include <stddef.h>

#include "platform.h"

#define CM_SERVICE_NAME L"CrossMouseService"
#define CM_SERVICE_DISPLAY L"CrossMouse Input Service"
#define CM_PIPE_NAME L"\\\\.\\pipe\\CrossMouseIPC"

/* Shared ProgramData directory for Service mode (e.g. C:\ProgramData\CrossMouse) */
bool cm_service_get_data_dir(char *buf, size_t len);
void cm_service_ensure_data_dir(void);

/* Service installation & detection */
bool cm_service_install(void);
bool cm_service_uninstall(void);
bool cm_service_is_running(void);

/* Service entry points */
int cm_service_run_dispatcher(void);
int cm_service_run_worker(void);

/* IPC client helpers (used by Tray UI when Service is active) */
bool cm_service_ipc_get_status(char *buf, size_t len);
int  cm_service_ipc_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]);
bool cm_service_ipc_update_layout(int slot, cm_edge_t edge, int edge_offset);
bool cm_service_ipc_reload(void);

#endif /* _WIN32 */

#endif /* CROSSMOUSE_SERVICE_WIN_H */
