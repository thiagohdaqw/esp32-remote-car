#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "car.h"
#include "controller.h"
#include "drive.h"
#include "steering.h"

#define UPDATE_HZ  30
#define MIN_SPEED  5  /* percent; ignores a trigger that does not rest at zero */

/*
 * Reports arrive far faster than the motors need, so they are sampled here and a
 * motor is only commanded when its value changes.
 */
static void update_motors(const gamepad_state_t *gamepad)
{
    static int speed, position;  /* what the motors were last told */

    /* Pressing both triggers cancels them out */
    int new_speed = gamepad->rt - gamepad->lt;
    if (abs(new_speed) < MIN_SPEED) {
        new_speed = 0;
    }
    if (new_speed != speed) {
        speed = new_speed;
        drive_set(speed);
    }
    if (gamepad->rx != position) {
        position = gamepad->rx;
        steering_set(position);
    }
}

/* In low power the servo is released; it is driven again when we leave that state. */
static void update_power(bool low_power)
{
    static bool released;

    if (low_power == released) {
        return;
    }
    released = low_power;
    if (low_power) {
        steering_release();
    } else {
        steering_set(0);
    }
}

static void car_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    unsigned int n = 0;

    while (true) {
        /* A tick may not divide 1/30 s, so vary the delay to average UPDATE_HZ */
        TickType_t period = (n + 1) * configTICK_RATE_HZ / UPDATE_HZ - n * configTICK_RATE_HZ / UPDATE_HZ;
        n = (n + 1) % UPDATE_HZ;
        vTaskDelayUntil(&wake, period);

        update_power(controller_get_state() == CONTROLLER_LOW_POWER);
        gamepad_state_t gamepad = controller_get_gamepad();
        update_motors(&gamepad);
    }
}

void car_start(void)
{
    drive_init();
    steering_init();

    BaseType_t created = xTaskCreate(car_task, "car", 3 * 1024, NULL, 5, NULL);
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
