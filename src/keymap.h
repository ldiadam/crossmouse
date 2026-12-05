#ifndef CORSSMOUSE_KEYMAP_H
#define CORSSMOUSE_KEYMAP_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Normalized cross-platform keycodes (based on USB HID Usage IDs)
 * so Windows VK codes and macOS CGKeyCodes map cleanly in both directions.
 */
typedef enum {
    CM_KEY_NONE = 0x00,

    /* Letters */
    CM_KEY_A = 0x04, CM_KEY_B, CM_KEY_C, CM_KEY_D, CM_KEY_E, CM_KEY_F,
    CM_KEY_G, CM_KEY_H, CM_KEY_I, CM_KEY_J, CM_KEY_K, CM_KEY_L, CM_KEY_M,
    CM_KEY_N, CM_KEY_O, CM_KEY_P, CM_KEY_Q, CM_KEY_R, CM_KEY_S, CM_KEY_T,
    CM_KEY_U, CM_KEY_V, CM_KEY_W, CM_KEY_X, CM_KEY_Y, CM_KEY_Z,

    /* Numbers */
    CM_KEY_1 = 0x1E, CM_KEY_2, CM_KEY_3, CM_KEY_4, CM_KEY_5,
    CM_KEY_6, CM_KEY_7, CM_KEY_8, CM_KEY_9, CM_KEY_0,

    /* Control / Whitespace */
    CM_KEY_ENTER     = 0x28,
    CM_KEY_ESC       = 0x29,
    CM_KEY_BACKSPACE = 0x2A,
    CM_KEY_TAB       = 0x2B,
    CM_KEY_SPACE     = 0x2C,

    /* Punctuation */
    CM_KEY_MINUS      = 0x2D,
    CM_KEY_EQUAL      = 0x2E,
    CM_KEY_LBRACKET   = 0x2F,
    CM_KEY_RBRACKET   = 0x30,
    CM_KEY_BACKSLASH  = 0x31,
    CM_KEY_SEMICOLON  = 0x33,
    CM_KEY_APOSTROPHE = 0x34,
    CM_KEY_GRAVE      = 0x35,
    CM_KEY_COMMA      = 0x36,
    CM_KEY_DOT        = 0x37,
    CM_KEY_SLASH      = 0x38,
    CM_KEY_CAPSLOCK   = 0x39,

    /* Function Keys */
    CM_KEY_F1 = 0x3A, CM_KEY_F2, CM_KEY_F3, CM_KEY_F4, CM_KEY_F5, CM_KEY_F6,
    CM_KEY_F7, CM_KEY_F8, CM_KEY_F9, CM_KEY_F10, CM_KEY_F11, CM_KEY_F12,

    /* Navigation */
    CM_KEY_HOME      = 0x4A,
    CM_KEY_PAGEUP    = 0x4B,
    CM_KEY_DELETE    = 0x4C,
    CM_KEY_END       = 0x4D,
    CM_KEY_PAGEDOWN  = 0x4E,
    CM_KEY_RIGHT     = 0x4F,
    CM_KEY_LEFT      = 0x50,
    CM_KEY_DOWN      = 0x51,
    CM_KEY_UP        = 0x52,

    /* Modifiers */
    CM_KEY_LCTRL  = 0xE0,
    CM_KEY_LSHIFT = 0xE1,
    CM_KEY_LALT   = 0xE2,
    CM_KEY_LSUPER = 0xE3, /* Win / Cmd */
    CM_KEY_RCTRL  = 0xE4,
    CM_KEY_RSHIFT = 0xE5,
    CM_KEY_RALT   = 0xE6,
    CM_KEY_RSUPER = 0xE7
} cm_key_t;

static inline uint16_t cm_key_apply_swap(uint16_t code, bool swap_cmd_ctrl) {
    if (!swap_cmd_ctrl) {
        return code;
    }
    switch (code) {
        case CM_KEY_LCTRL:  return CM_KEY_LSUPER;
        case CM_KEY_LSUPER: return CM_KEY_LCTRL;
        case CM_KEY_RCTRL:  return CM_KEY_RSUPER;
        case CM_KEY_RSUPER: return CM_KEY_RCTRL;
        default:            return code;
    }
}

#endif /* CORSSMOUSE_KEYMAP_H */
