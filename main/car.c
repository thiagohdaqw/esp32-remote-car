#include <stdlib.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "car.h"
#include "controller.h"
#include "drive.h"
#include "phone_link.h"
#include "steering.h"

#define UPDATE_HZ  30
#define MIN_SPEED  5  /* percent; ignores a trigger that does not rest at zero */

/* Most the speed may grow in one update, rounded up so it is never zero */
#if CONFIG_CAR_DRIVE_RAMP_MS > 0
#define RAMP_STEP  ((100 * 1000 + CONFIG_CAR_DRIVE_RAMP_MS * UPDATE_HZ - 1) / (CONFIG_CAR_DRIVE_RAMP_MS * UPDATE_HZ))
#else
#define RAMP_STEP  100
#endif

/* The next speed on the way from `speed` to `target` */
static int ramp(int speed, int target)
{
    if (speed * target < 0) {
        return 0;  /* reversing: stop first */
    }
    if (abs(target) <= abs(speed)) {
        return target;  /* slowing down is never delayed */
    }
    int next = abs(speed) + RAMP_STEP;
    if (next > abs(target)) {
        next = abs(target);
    }
    return target > 0 ? next : -next;
}

/*
 * Reports arrive far faster than the motors need, so they are sampled here and a
 * motor is only commanded when its value changes.
 */
static void update_motors(const gamepad_state_t *gamepad)
{
    static int speed, position;  /* what the motors were last told */

    /* Pressing both triggers cancels them out */
    int target = gamepad->rt - gamepad->lt;
    if (abs(target) < MIN_SPEED) {
        target = 0;
    }
    int new_speed = ramp(speed, target);
    if (new_speed != speed) {
        speed = new_speed;
        drive_set(speed);
    }
    if (gamepad->rx != position) {
        position = gamepad->rx;
        steering_set(position);
    }
}

/* The servo is powered from the first connection until low power. */
static void update_power(controller_state_t state, bool connected)
{
    static bool released = true;

    if (connected && released) {
        released = false;
        steering_set(0);
    } else if (state == CONTROLLER_LOW_POWER && !connected && !released) {
        released = true;
        steering_release();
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

        /* The controller has priority over the phone */
        controller_state_t state = controller_get_state();
        bool controller = state == CONTROLLER_CONNECTED;
        update_power(state, controller || phone_link_connected());
        gamepad_state_t gamepad = controller ? controller_get_gamepad() : phone_link_get_gamepad();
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
