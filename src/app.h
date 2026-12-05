#ifndef CROSSMOUSE_APP_H
#define CROSSMOUSE_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "layout.h"
#include "protocol.h"

typedef enum {
    ROLE_NONE = 0,
    ROLE_MASTER = 1,
    ROLE_CLIENT = 2
} cm_role_t;

typedef struct {
    cm_role_t role;
    cm_edge_t edge;
    int edge_offset;   /* -100..100 */
    int client_scale;  /* 50..200 */
    uint16_t port;
    bool swap_cmd_ctrl;
    bool test_ping;
    char peer_host[128];
    char secret[64];
} cm_config_t;

void cm_config_defaults(cm_config_t *cfg);
void cm_config_load(cm_config_t *cfg);
void cm_config_save(const cm_config_t *cfg);

/* Blocking CLI runners */
int cm_app_run_cli(const cm_config_t *cfg);

/* Non-blocking background service control for Tray / Menu Bar UI */
bool cm_app_start(const cm_config_t *cfg);
void cm_app_stop(void);
void cm_app_update_layout(cm_edge_t edge, int edge_offset, int client_scale);
bool cm_app_get_peer_screen(int *width, int *height);
void cm_app_get_status(char *buf, size_t len);
bool cm_app_is_running(void);
bool cm_app_get_log_path(char *buf, size_t len);

#endif /* CROSSMOUSE_APP_H */
