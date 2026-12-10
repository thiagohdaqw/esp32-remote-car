#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Whether this boot is the end of a power_sleep(). */
bool power_woke_from_timer(void);

/*
 * Deep sleep, with the motor pins held low. Does not return: the chip restarts
 * when it wakes, keeping only RTC memory.
 */
void power_sleep(uint32_t seconds) __attribute__((noreturn));
