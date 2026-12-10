#pragma once

/* Drive motor on an H-bridge. Starts stopped. */
void drive_init(void);

/* -100 (full reverse) .. 0 (stop) .. 100 (full forward) */
void drive_set(int speed);
