#pragma once

#include <stdbool.h>
#include "esp_bt_defs.h"

/* Called from the HID event task */
typedef struct {
    void (*opened)(void);       /* the controller is connected */
    void (*open_failed)(void);
    void (*closed)(void);       /* the controller disconnected */
} hid_link_events_t;

/* Starts the HID host. Only `address` is accepted; its input goes to the input module. */
void hid_link_init(const esp_bd_addr_t address, const hid_link_events_t *events);

/* Starts connecting; the result arrives as an event. Returns false if it could not start. */
bool hid_link_connect(void);
