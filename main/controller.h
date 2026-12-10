#pragma once

#include "gamepad.h"

typedef enum {
    CONTROLLER_WAITING_CONNECTION,  /* looking for the controller every 10 s */
    CONTROLLER_CONNECTING,
    CONTROLLER_CONNECTED,           /* printing the commands received */
} controller_state_t;

/* Starts the HID host and the controller state machine. Call after bluetooth_init(). */
void controller_start(void);

/* Latest controller input; all zeros (nothing pressed) unless connected. Safe from any task. */
gamepad_state_t controller_get_gamepad(void);
