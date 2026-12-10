#pragma once

/* Steering servo. Starts centered. */
void steering_init(void);

/* -100 (full left) .. 0 (center) .. 100 (full right) */
void steering_set(int position);

/* Stops the signal so the servo draws no holding current, until the next steering_set(). */
void steering_release(void);
