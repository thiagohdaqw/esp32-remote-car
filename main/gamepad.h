#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Buttons are named after their position on an Xbox pad */
typedef enum {
    GAMEPAD_A     = 1 << 0,   /* bottom */
    GAMEPAD_B     = 1 << 1,   /* right */
    GAMEPAD_X     = 1 << 2,   /* left */
    GAMEPAD_Y     = 1 << 3,   /* top */
    GAMEPAD_LB    = 1 << 4,
    GAMEPAD_RB    = 1 << 5,
    GAMEPAD_VIEW  = 1 << 6,
    GAMEPAD_MENU  = 1 << 7,
    GAMEPAD_LS    = 1 << 8,   /* stick clicks */
    GAMEPAD_RS    = 1 << 9,
    GAMEPAD_HOME  = 1 << 10,
    GAMEPAD_SHARE = 1 << 11,
    GAMEPAD_UP    = 1 << 12,
    GAMEPAD_DOWN  = 1 << 13,
    GAMEPAD_LEFT  = 1 << 14,
    GAMEPAD_RIGHT = 1 << 15,
} gamepad_button_t;

/* Controller models whose reports can be decoded */
typedef enum {
    GAMEPAD_TYPE_UNKNOWN,
    GAMEPAD_TYPE_XBOX,    /* Xbox Wireless Controller */
    GAMEPAD_TYPE_SWITCH,  /* Switch Pro Controller */
    GAMEPAD_TYPE_PS4,     /* DualShock 4 */
    GAMEPAD_TYPE_PS5,     /* DualSense: its simple report matches the DualShock 4 */
} gamepad_type_t;

typedef struct {
    uint32_t buttons;  /* gamepad_button_t bits */
    int lx, ly;        /* sticks: -100..100, positive is right and up */
    int rx, ry;
    int lt, rt;        /* triggers: 0..100, only 0 or 100 on a Switch controller */
    uint8_t unknown;   /* button bits with no known meaning */
} gamepad_state_t;

/* The type for a device's USB vendor and product ids */
gamepad_type_t gamepad_identify(uint16_t vendor_id, uint16_t product_id);

/*
 * Applies an input report to `state`, which must hold the previous state (or
 * zeros): some reports carry only part of it. Returns false, leaving `state`
 * alone, for reports it does not understand.
 */
bool gamepad_parse(gamepad_type_t type, uint8_t report_id, const uint8_t *data, size_t len, gamepad_state_t *state);

bool gamepad_equal(const gamepad_state_t *a, const gamepad_state_t *b);

#define GAMEPAD_TEXT_LEN  200

/* Describes the state in one line, for logging. */
void gamepad_format(const gamepad_state_t *state, char *text, size_t size);
