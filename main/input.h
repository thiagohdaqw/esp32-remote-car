#pragma once

#include <stddef.h>
#include <stdint.h>
#include "gamepad.h"

/* Forgets the previous input; `type` says how to decode what comes next. */
void input_reset(gamepad_type_t type);

/* Decodes a report from the controller, saves it. In debug mode, prints what changed. */
void input_report(const char *usage, uint8_t report_id, const uint8_t *data, size_t len);

/* Latest input. Safe from any task. */
gamepad_state_t input_get(void);
