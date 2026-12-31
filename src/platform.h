#ifndef CROSSMOUSE_PLATFORM_H
#define CROSSMOUSE_PLATFORM_H

#include <stdbool.h>
#include "layout.h"
#include "net.h"
#include "protocol.h"

#define CM_MAX_CLIENTS 4

typedef struct {
    bool connected;
    int slot;
    char ip[64];
    int screen_w;
    int screen_h;
    cm_layout_t layout;
} cm_client_info_t;

bool cm_platform_init(void);
void cm_platform_shutdown(void);

bool cm_platform_get_screen_size(int *width, int *height);

/* Client mode: initialize/reset state and inject received events. */
void cm_platform_client_reset(bool swap_cmd_ctrl);
void cm_platform_inject_event(cm_socket_t sock, const cm_event_t *evt);

/* Master mode: multi-client input capture & routing. */
void cm_platform_master_start(bool swap_cmd_ctrl);
int cm_platform_master_add_client(cm_socket_t sock, const char *ip, const cm_layout_t *layout);
void cm_platform_master_update_client_layout(int slot, const cm_layout_t *layout);
int cm_platform_master_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]);
void cm_platform_stop_master(void);
void cm_platform_on_sleep_wake(void);

#endif /* CROSSMOUSE_PLATFORM_H */
