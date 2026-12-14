#pragma once

#include <stdbool.h>
#include "esp_bt_defs.h"

/* Starts the controller and Bluedroid for Classic Bluetooth. NVS must already be initialized. */
void bluetooth_init(void);

/* Turns Bluetooth off, as required before sleeping. */
void bluetooth_shutdown(void);

/*
 * Accepts connections started by the remote side, such as a paired controller
 * reconnecting. With `discoverable`, a phone searching for the car also sees it.
 */
void bluetooth_allow_connections(bool discoverable);

/*
 * Searches for `preferred`, blocking until it is seen or the inquiry ends (about
 * 5 s). If it is not seen and `accept_other` is set, settles for the first other
 * gamepad that answered. Returns the address to connect to in `found`. The radio
 * is no longer searching on return.
 */
bool bluetooth_find(const esp_bd_addr_t preferred, bool accept_other, esp_bd_addr_t found);

/* Stops offering this device as the "other gamepad", e.g. an unsupported model. */
void bluetooth_ignore(const esp_bd_addr_t address);
