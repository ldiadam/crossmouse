#ifndef CROSSMOUSE_PROTOCOL_H
#define CROSSMOUSE_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#define CM_DEFAULT_PORT 24800
#define CM_PACKET_SIZE 12
#define CM_HANDSHAKE_SIZE 40
#define CM_MAGIC "CMOUSE02"
#define CM_MAGIC_LEN 8
#define CM_CLIENT_NAME_LEN 32
#define CM_SECRET_MAX 32
#define CM_CLIPBOARD_MAX (1024 * 1024)
#define CM_FILE_DEFAULT_MAX_MB 100
#define CM_FILE_ABS_MAX_MB 512
#define CM_FILE_CHUNK_SIZE 65536
#define CM_DISCOVER_MAGIC "CMOUSE_DISCOVER_V1"
#define CM_DISCOVER_REPLY "CMOUSE_HERE_V1"

typedef enum {
    CM_EVT_NONE = 0,
    CM_EVT_MOUSE_MOVE = 1,   /* dx, dy relative deltas */
    CM_EVT_MOUSE_BTN = 2,    /* code = button (1=L,2=R,3=M,4=X1,5=X2), x = down(1)/up(0) */
    CM_EVT_MOUSE_WHEEL = 3,  /* dx = horizontal, dy = vertical */
    CM_EVT_KEY = 4,          /* code = cm_key_t, x = down(1)/up(0) */
    CM_EVT_FOCUS = 5,        /* code = edge (1=left,2=right,3=top,4=bottom), x = enter(1)/leave(0), y = norm_pos(0..65535) */
    CM_EVT_HEARTBEAT = 6,
    CM_EVT_CLIPBOARD = 7,    /* x = utf8 payload byte length (followed by payload bytes) */
    CM_EVT_SCREEN_INFO = 8,  /* x = screen width, y = screen height */
    CM_EVT_CLIPBOARD_FILE = 9 /* code = filename len (1..255), x = file size in bytes */
} cm_event_type_t;

typedef enum {
    CM_BTN_LEFT = 1,
    CM_BTN_RIGHT = 2,
    CM_BTN_MIDDLE = 3,
    CM_BTN_X1 = 4,
    CM_BTN_X2 = 5
} cm_mouse_btn_t;

typedef enum {
    CM_EDGE_LEFT = 1,
    CM_EDGE_RIGHT = 2,
    CM_EDGE_TOP = 3,
    CM_EDGE_BOTTOM = 4
} cm_edge_t;

typedef struct {
    uint8_t type;
    uint8_t flags;
    uint16_t code;
    int32_t x;
    int32_t y;
} cm_event_t;

/* Serialize cm_event_t into a 12-byte big-endian buffer. */
static inline void cm_event_encode(const cm_event_t *evt, uint8_t out[CM_PACKET_SIZE]) {
    out[0] = evt->type;
    out[1] = evt->flags;
    out[2] = (uint8_t)((evt->code >> 8) & 0xFF);
    out[3] = (uint8_t)(evt->code & 0xFF);

    uint32_t ux = (uint32_t)evt->x;
    out[4] = (uint8_t)((ux >> 24) & 0xFF);
    out[5] = (uint8_t)((ux >> 16) & 0xFF);
    out[6] = (uint8_t)((ux >> 8) & 0xFF);
    out[7] = (uint8_t)(ux & 0xFF);

    uint32_t uy = (uint32_t)evt->y;
    out[8]  = (uint8_t)((uy >> 24) & 0xFF);
    out[9]  = (uint8_t)((uy >> 16) & 0xFF);
    out[10] = (uint8_t)((uy >> 8) & 0xFF);
    out[11] = (uint8_t)(uy & 0xFF);
}

/* Deserialize a 12-byte big-endian buffer into cm_event_t. */
static inline void cm_event_decode(const uint8_t in[CM_PACKET_SIZE], cm_event_t *evt) {
    evt->type = in[0];
    evt->flags = in[1];
    evt->code = (uint16_t)(((uint16_t)in[2] << 8) | (uint16_t)in[3]);

    uint32_t ux = ((uint32_t)in[4] << 24) | ((uint32_t)in[5] << 16) |
                  ((uint32_t)in[6] << 8)  | (uint32_t)in[7];
    uint32_t uy = ((uint32_t)in[8] << 24) | ((uint32_t)in[9] << 16) |
                  ((uint32_t)in[10] << 8) | (uint32_t)in[11];

    evt->x = (int32_t)ux;
    evt->y = (int32_t)uy;
}

#endif /* CROSSMOUSE_PROTOCOL_H */
