/*
 * Input reports (all values little endian):
 *
 * Xbox Wireless Controller (045e:02e0)
 *   id 1: [0..7] LX, LY, RX, RY  [8..11] LT, RT (0..1023)  [12] D-pad  [13..14] buttons
 *   id 2: [0] bit 0 is the Xbox button
 *
 * Switch Pro Controller (057e:2009)
 *   id 0x3F: [0..1] buttons  [2] D-pad  [3..10] LX, LY, RX, RY
 */

#include <stdio.h>
#include "gamepad.h"

#define DEADZONE     8     /* percent */
#define TRIGGER_MAX  1023

static const char *const BUTTON_NAMES[] = {
    "A", "B", "X", "Y", "LB", "RB", "View", "Menu",
    "LS", "RS", "Home", "Share", "Up", "Down", "Left", "Right",
};

/* Clockwise, starting at up */
static const uint32_t DPAD[] = {
    GAMEPAD_UP,   GAMEPAD_UP | GAMEPAD_RIGHT,  GAMEPAD_RIGHT, GAMEPAD_DOWN | GAMEPAD_RIGHT,
    GAMEPAD_DOWN, GAMEPAD_DOWN | GAMEPAD_LEFT, GAMEPAD_LEFT,  GAMEPAD_UP | GAMEPAD_LEFT,
};

static int read_u16(const uint8_t *data)
{
    return data[0] | (data[1] << 8);
}

static int axis_percent(const uint8_t *data)
{
    int percent = (read_u16(data) - 0x8000) * 100 / 0x7FFF;

    if (percent < -100) {
        percent = -100;
    }
    return (percent > -DEADZONE && percent < DEADZONE) ? 0 : percent;
}

/* Both formats send LX, LY, RX, RY in this order, counting Y downwards */
static void parse_sticks(const uint8_t *data, gamepad_state_t *state)
{
    state->lx = axis_percent(&data[0]);
    state->ly = -axis_percent(&data[2]);
    state->rx = axis_percent(&data[4]);
    state->ry = -axis_percent(&data[6]);
}

static void parse_xbox(const uint8_t *data, gamepad_state_t *state)
{
    parse_sticks(data, state);
    state->lt = read_u16(&data[8]) * 100 / TRIGGER_MAX;
    state->rt = read_u16(&data[10]) * 100 / TRIGGER_MAX;

    /* The first ten bits are in gamepad_button_t order */
    int bits = read_u16(&data[13]);
    state->buttons = (state->buttons & GAMEPAD_HOME) | (bits & 0x3FF);
    state->unknown = (bits >> 10) & 0x3F;
    /* D-pad: 1 is up, 0 is released */
    if (data[12] >= 1 && data[12] <= 8) {
        state->buttons |= DPAD[data[12] - 1];
    }
}

static void parse_switch(const uint8_t *data, gamepad_state_t *state)
{
    parse_sticks(&data[3], state);
    state->lt = (data[0] & 0x40) ? 100 : 0;
    state->rt = (data[0] & 0x80) ? 100 : 0;

    /* data[0]: A B X Y LB RB. data[1]: View Menu LS RS Home Share */
    state->buttons = (data[0] & 0x3F) | ((uint32_t)(data[1] & 0x3F) << 6);
    state->unknown = data[1] & 0xC0;
    /* D-pad: 0 is up, above 7 is released */
    if (data[2] < 8) {
        state->buttons |= DPAD[data[2]];
    }
}

bool gamepad_parse(uint8_t report_id, const uint8_t *data, size_t len, gamepad_state_t *state)
{
    if (report_id == 1 && len == 15) {
        parse_xbox(data, state);
    } else if (report_id == 2 && len == 1) {
        state->buttons = (state->buttons & ~GAMEPAD_HOME) | ((data[0] & 1) ? GAMEPAD_HOME : 0);
    } else if (report_id == 0x3F && len == 11) {
        parse_switch(data, state);
    } else {
        return false;
    }
    return true;
}

bool gamepad_equal(const gamepad_state_t *a, const gamepad_state_t *b)
{
    return a->buttons == b->buttons && a->unknown == b->unknown &&
           a->lx == b->lx && a->ly == b->ly &&
           a->rx == b->rx && a->ry == b->ry &&
           a->lt == b->lt && a->rt == b->rt;
}

void gamepad_format(const gamepad_state_t *state, char *text, size_t size)
{
    int len = snprintf(text, size, "left x %4d y %4d | right x %4d y %4d | LT %3d RT %3d | buttons:",
                       state->lx, state->ly, state->rx, state->ry, state->lt, state->rt);

    for (size_t i = 0; i < sizeof(BUTTON_NAMES) / sizeof(BUTTON_NAMES[0]) && len < (int)size; i++) {
        if (state->buttons & (1u << i)) {
            len += snprintf(text + len, size - len, " %s", BUTTON_NAMES[i]);
        }
    }
    if (state->unknown && len < (int)size) {
        len += snprintf(text + len, size - len, " unknown 0x%02x", state->unknown);
    }
    if (!state->buttons && !state->unknown && len < (int)size) {
        snprintf(text + len, size - len, " -");
    }
}
