#pragma once

/* Drive motor on an H-bridge. Starts stopped. */
void drive_init(void);

/* -100 (full reverse) .. 0 (stop) .. 100 (full forward) */
void drive_set(int speed);

/* Stops and holds the pins low through deep sleep, until the next drive_init(). */
void drive_prepare_sleep(void);
