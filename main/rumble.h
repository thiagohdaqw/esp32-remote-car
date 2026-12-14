#pragma once

#include "esp_hidh.h"
#include "gamepad.h"

/* Call once, before rumble_play(). */
void rumble_init(void);

/*
 * Shakes the controller for CONFIG_CONTROLLER_RUMBLE_MS. Returns at once.
 * A PlayStation controller switches to its long input reports when told to shake.
 */
void rumble_play(esp_hidh_dev_t *dev, gamepad_type_t type);
