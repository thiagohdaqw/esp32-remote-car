#pragma once

#include "gamepad.h"

typedef enum {
    CONTROLLER_WAITING_CONNECTION,  /* looking for the controller every 10 s */
    CONTROLLER_CONNECTING,
    CONTROLLER_CONNECTED,           /* printing the commands received */
    CONTROLLER_LOW_POWER,           /* no controller for a while: looking less often */
} controller_state_t;

/* Starts the HID host, the phone link and the controller state machine. Call after bluetooth_init(). */
void controller_start(void);

/* Safe from any task. */
controller_state_t controller_get_state(void);

/* Latest controller input; all zeros (nothing pressed) unless connected. Safe from any task. */
gamepad_state_t controller_get_gamepad(void);
