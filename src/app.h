#ifndef CROSSMOUSE_APP_H
#define CROSSMOUSE_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "layout.h"
#include "platform.h"
#include "protocol.h"

#define CM_MAX_SAVED_CLIENTS 16

typedef enum {
    ROLE_NONE = 0,
    ROLE_MASTER = 1,
    ROLE_CLIENT = 2
} cm_role_t;

typedef struct {
    char ip[64];
    cm_edge_t edge;
    int edge_offset;
} cm_saved_client_t;

typedef struct {
    cm_role_t role;
    cm_edge_t edge;
    int edge_offset;   /* -100..100 */
    int client_scale;  /* 50..200 (default 100 = true resolution ratio) */
    uint16_t port;
    int max_file_mb;   /* max file clipboard size in MB (default 100, 0 = disabled) */
    bool swap_cmd_ctrl;
    bool test_ping;
    char peer_host[128];
    char secret[64];
    int saved_client_count;
    cm_saved_client_t saved_clients[CM_MAX_SAVED_CLIENTS];
} cm_config_t;

void cm_config_set_service_mode(bool enabled);
bool cm_config_is_service_mode(void);
void cm_config_defaults(cm_config_t *cfg);
void cm_config_load(cm_config_t *cfg);
void cm_config_save(const cm_config_t *cfg);
void cm_config_set_client_layout(cm_config_t *cfg, const char *ip, cm_edge_t edge, int edge_offset);
bool cm_config_find_client_layout(const cm_config_t *cfg, const char *ip, cm_edge_t *out_edge, int *out_offset);

/* Blocking CLI runners */
int cm_app_run_cli(const cm_config_t *cfg);

/* Non-blocking background service control for Tray / Menu Bar UI */
bool cm_app_start(const cm_config_t *cfg);
void cm_app_stop(void);
void cm_app_on_sleep_wake(void);
void cm_app_update_client_layout(int slot, cm_edge_t edge, int edge_offset);
int cm_app_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]);
void cm_app_get_status(char *buf, size_t len);
void cm_app_set_transfer_status(const char *status);
int  cm_app_get_max_file_mb(void);
bool cm_app_is_running(void);
bool cm_app_get_log_path(char *buf, size_t len);

#endif /* CROSSMOUSE_APP_H */
