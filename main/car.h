#pragma once

/*
 * Sets up the motors, stopped, and starts the task that updates them
 * from the controller, or else the phone, 30 times per second. RT drives forward, LT backward, and the
 * right stick's horizontal axis steers.
 */
void car_start(void);
