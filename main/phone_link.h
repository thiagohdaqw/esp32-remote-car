#pragma once

#include <stdbool.h>
#include "gamepad.h"

/*
 * Serial (SPP) server for the phone app. The phone finds the car, pairs and connects.
 * One command per line: "drive,steer\n", both -100..100, positive is forward and right.
 */

/* Call after bluetooth_init(). `changed` is called when a phone connects or leaves. */
void phone_link_init(void (*changed)(void));

/* Safe from any task. */
bool phone_link_connected(void);

/*
 * The phone's latest command as gamepad input; all zeros (stopped) without a phone
 * or when no command arrived recently. Safe from any task.
 */
gamepad_state_t phone_link_get_gamepad(void);
