#pragma once

#include <stdbool.h>
#include "esp_bt_defs.h"
#include "esp_hidh.h"

typedef struct {
    esp_hid_transport_t transport;  /* Classic or BLE */
    uint8_t ble_addr_type;          /* only meaningful for BLE */
} bluetooth_device_t;

/* Starts the controller and Bluedroid in dual mode. NVS must already be initialized. */
void bluetooth_init(void);

/* Accepts connections started by the remote side, such as a paired controller reconnecting. */
void bluetooth_allow_connections(void);

/*
 * Scans Classic and then BLE for one address. Blocks until the device is seen or
 * both scans end (about 10 s at most). The radio is no longer scanning on return.
 */
bool bluetooth_find(const esp_bd_addr_t address, bluetooth_device_t *found);
