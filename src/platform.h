#ifndef CROSSMOUSE_PLATFORM_H
#define CROSSMOUSE_PLATFORM_H

#include <stdbool.h>
#include "layout.h"
#include "net.h"
#include "protocol.h"

bool cm_platform_init(void);
void cm_platform_shutdown(void);

bool cm_platform_get_screen_size(int *width, int *height);
bool cm_platform_get_peer_screen_size(int *width, int *height);

/* Client mode: initialize/reset state and inject received events. */
void cm_platform_client_reset(bool swap_cmd_ctrl);
void cm_platform_inject_event(cm_socket_t sock, const cm_event_t *evt);

/* Master mode: capture local input, handle edge switching, block until disconnect. */
void cm_platform_run_master(cm_socket_t sock, const cm_layout_t *layout, bool swap_cmd_ctrl);
void cm_platform_update_master_layout(const cm_layout_t *layout);
void cm_platform_stop_master(void);

#endif /* CROSSMOUSE_PLATFORM_H */
