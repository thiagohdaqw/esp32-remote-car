#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "steering.h"

/* Its own timer: the servo needs 50 Hz, unlike the drive motor */
#define MODE       LEDC_LOW_SPEED_MODE
#define TIMER      LEDC_TIMER_1
#define CHANNEL    LEDC_CHANNEL_1
#define DUTY_RES   LEDC_TIMER_16_BIT
#define DUTY_MAX   (1 << 16)
#define PWM_HZ     50
#define PERIOD_US  (1000000 / PWM_HZ)

static int duty_for(int position)
{
    int center = (CONFIG_CAR_STEERING_LEFT_US + CONFIG_CAR_STEERING_RIGHT_US) / 2;
    int pulse_us = center + position * (CONFIG_CAR_STEERING_RIGHT_US - CONFIG_CAR_STEERING_LEFT_US) / 200;

    return (int)((long long)pulse_us * DUTY_MAX / PERIOD_US);
}

void steering_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode = MODE,
        .timer_num = TIMER,
        .duty_resolution = DUTY_RES,
        .freq_hz = PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t channel = {
        .speed_mode = MODE,
        .channel = CHANNEL,
        .timer_sel = TIMER,
        .gpio_num = CONFIG_CAR_STEERING_GPIO,
        .duty = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
    ESP_ERROR_CHECK(gpio_hold_dis(CONFIG_CAR_STEERING_GPIO));
}

void steering_set(int position)
{
    if (position > 100) {
        position = 100;
    } else if (position < -100) {
        position = -100;
    }
    ESP_ERROR_CHECK(ledc_set_duty(MODE, CHANNEL, duty_for(position)));
    ESP_ERROR_CHECK(ledc_update_duty(MODE, CHANNEL));
}

void steering_release(void)
{
    ESP_ERROR_CHECK(ledc_stop(MODE, CHANNEL, 0));
}

void steering_prepare_sleep(void)
{
    steering_release();
    ESP_ERROR_CHECK(gpio_hold_en(CONFIG_CAR_STEERING_GPIO));
}
