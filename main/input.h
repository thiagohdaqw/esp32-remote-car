#pragma once

#include <stddef.h>
#include <stdint.h>
#include "gamepad.h"

/* Forgets the previous controller's input. */
void input_reset(void);

/* Decodes a report from the controller, saves it. In debug mode, prints what changed. */
void input_report(const char *usage, uint8_t report_id, const uint8_t *data, size_t len);

/* Latest input. Safe from any task. */
gamepad_state_t input_get(void);
