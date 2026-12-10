#include "esp_err.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "bluetooth.h"
#include "drive.h"
#include "power.h"
#include "steering.h"

bool power_woke_from_timer(void)
{
    return esp_sleep_get_wakeup_causes() & (1u << ESP_SLEEP_WAKEUP_TIMER);
}

void power_sleep(uint32_t seconds)
{
    /* Floating H-bridge inputs could start the motor */
    drive_prepare_sleep();
    steering_prepare_sleep();
    gpio_deep_sleep_hold_en();

    bluetooth_shutdown();
    ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000));
    esp_deep_sleep_start();
}
