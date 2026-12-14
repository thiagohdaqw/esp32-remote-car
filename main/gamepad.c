/*
 * Input reports (multi-byte values little endian):
 *
 * Xbox Wireless Controller
 *   id 1: [0..7] LX, LY, RX, RY  [8..11] LT, RT (0..1023)  [12] D-pad  [13..14] buttons
 *   id 2: [0] bit 0 is the Xbox button
 *
 * Switch Pro Controller
 *   id 0x3F: [0..1] buttons  [2] D-pad  [3..10] LX, LY, RX, RY
 *
 * DualShock 4, in the mode it starts in over Bluetooth
 *   id 1: [0..3] LX, LY, RX, RY (8-bit)  [4] D-pad and face buttons  [5..6] buttons
 *         [7..8] L2, R2 (0..255)
 *   id 0x11, once it has been sent an output report (to shake, for one)
 *         [2..10] same layout as id 1
 *
 * DualSense
 *   id 1: as the DualShock 4
 *   id 0x31, once it has been sent an output report
 *         [1..4] LX, LY, RX, RY  [5..6] L2, R2  [8] D-pad and face buttons  [9..10] buttons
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

/* `value` is relative to the stick's center, where `max` is full travel */
static int stick_percent(int value, int max)
{
    int percent = value * 100 / max;

    if (percent < -100) {
        percent = -100;
    }
    return (percent > -DEADZONE && percent < DEADZONE) ? 0 : percent;
}

static int axis_percent(const uint8_t *data)
{
    return stick_percent(read_u16(data) - 0x8000, 0x7FFF);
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

/* The same fields in every PlayStation report, at places that differ */
static void parse_sony(const uint8_t *sticks, const uint8_t *bits, const uint8_t *triggers, gamepad_state_t *state)
{
    state->lx = stick_percent(sticks[0] - 128, 127);
    state->ly = -stick_percent(sticks[1] - 128, 127);
    state->rx = stick_percent(sticks[2] - 128, 127);
    state->ry = -stick_percent(sticks[3] - 128, 127);
    state->lt = triggers[0] * 100 / 255;
    state->rt = triggers[1] * 100 / 255;

    uint32_t buttons = 0;
    buttons |= (bits[0] & 0x20) ? GAMEPAD_A : 0;     /* cross */
    buttons |= (bits[0] & 0x40) ? GAMEPAD_B : 0;     /* circle */
    buttons |= (bits[0] & 0x10) ? GAMEPAD_X : 0;     /* square */
    buttons |= (bits[0] & 0x80) ? GAMEPAD_Y : 0;     /* triangle */
    buttons |= (bits[1] & 0x01) ? GAMEPAD_LB : 0;
    buttons |= (bits[1] & 0x02) ? GAMEPAD_RB : 0;
    buttons |= (bits[1] & 0x10) ? GAMEPAD_VIEW : 0;  /* share */
    buttons |= (bits[1] & 0x20) ? GAMEPAD_MENU : 0;  /* options */
    buttons |= (bits[1] & 0x40) ? GAMEPAD_LS : 0;
    buttons |= (bits[1] & 0x80) ? GAMEPAD_RS : 0;
    buttons |= (bits[2] & 0x01) ? GAMEPAD_HOME : 0;  /* PS; the other bits are a counter */
    /* D-pad: 0 is up, above 7 is released */
    if ((bits[0] & 0x0F) < 8) {
        buttons |= DPAD[bits[0] & 0x0F];
    }
    state->buttons = buttons;
    state->unknown = 0;
}

gamepad_type_t gamepad_identify(uint16_t vendor_id, uint16_t product_id)
{
    if (vendor_id == 0x045e && product_id == 0x02e0) {
        return GAMEPAD_TYPE_XBOX;
    }
    if (vendor_id == 0x057e && product_id == 0x2009) {
        return GAMEPAD_TYPE_SWITCH;
    }
    if (vendor_id == 0x054c && (product_id == 0x05c4 || product_id == 0x09cc)) {
        return GAMEPAD_TYPE_PS4;
    }
    if (vendor_id == 0x054c && (product_id == 0x0ce6 || product_id == 0x0df2)) {  /* DualSense, DualSense Edge */
        return GAMEPAD_TYPE_PS5;
    }
    return GAMEPAD_TYPE_UNKNOWN;
}

bool gamepad_parse(gamepad_type_t type, uint8_t report_id, const uint8_t *data, size_t len, gamepad_state_t *state)
{
    if (type == GAMEPAD_TYPE_XBOX && report_id == 1 && len == 15) {
        parse_xbox(data, state);
    } else if (type == GAMEPAD_TYPE_XBOX && report_id == 2 && len == 1) {
        state->buttons = (state->buttons & ~GAMEPAD_HOME) | ((data[0] & 1) ? GAMEPAD_HOME : 0);
    } else if (type == GAMEPAD_TYPE_SWITCH && report_id == 0x3F && len == 11) {
        parse_switch(data, state);
    } else if ((type == GAMEPAD_TYPE_PS4 || type == GAMEPAD_TYPE_PS5) && report_id == 1 && len >= 9) {
        parse_sony(&data[0], &data[4], &data[7], state);
    } else if (type == GAMEPAD_TYPE_PS4 && report_id == 0x11 && len >= 11) {
        parse_sony(&data[2], &data[6], &data[9], state);
    } else if (type == GAMEPAD_TYPE_PS5 && report_id == 0x31 && len >= 11) {
        parse_sony(&data[1], &data[8], &data[5], state);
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
