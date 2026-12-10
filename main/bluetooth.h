#pragma once

#include <stdbool.h>
#include "esp_bt_defs.h"

/* Starts the controller and Bluedroid for Classic Bluetooth. NVS must already be initialized. */
void bluetooth_init(void);

/* Accepts connections started by the remote side, such as a paired controller reconnecting. */
void bluetooth_allow_connections(void);

/*
 * Searches for one address. Blocks until the device is seen or the inquiry ends
 * (about 5 s). The radio is no longer searching on return.
 */
bool bluetooth_find(const esp_bd_addr_t address);
