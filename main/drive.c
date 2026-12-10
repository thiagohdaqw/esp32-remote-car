#include <stdlib.h>
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "drive.h"

#define MODE      LEDC_LOW_SPEED_MODE
#define TIMER     LEDC_TIMER_0
#define CHANNEL   LEDC_CHANNEL_0
#define DUTY_RES  LEDC_TIMER_10_BIT
#define DUTY_MAX  (1 << 10)

/* Maps a speed of 1..100 onto the duty range where the motor actually turns */
static int duty_for(int speed)
{
    if (speed == 0) {
        return 0;
    }
    int percent_x100 = CONFIG_CAR_DRIVE_MIN_DUTY * 100 + abs(speed) * (100 - CONFIG_CAR_DRIVE_MIN_DUTY);

    return percent_x100 * DUTY_MAX / 10000;
}

static void set_duty(int duty)
{
    ESP_ERROR_CHECK(ledc_set_duty(MODE, CHANNEL, duty));
    ESP_ERROR_CHECK(ledc_update_duty(MODE, CHANNEL));
}

void drive_init(void)
{
    gpio_config_t pins = {
        .pin_bit_mask = (1ULL << CONFIG_CAR_DRIVE_FORWARD_GPIO) | (1ULL << CONFIG_CAR_DRIVE_REVERSE_GPIO),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&pins));
    ESP_ERROR_CHECK(gpio_set_level(CONFIG_CAR_DRIVE_FORWARD_GPIO, 0));
    ESP_ERROR_CHECK(gpio_set_level(CONFIG_CAR_DRIVE_REVERSE_GPIO, 0));

    ledc_timer_config_t timer = {
        .speed_mode = MODE,
        .timer_num = TIMER,
        .duty_resolution = DUTY_RES,
        .freq_hz = CONFIG_CAR_DRIVE_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t channel = {
        .speed_mode = MODE,
        .channel = CHANNEL,
        .timer_sel = TIMER,
        .gpio_num = CONFIG_CAR_DRIVE_PWM_GPIO,
        .duty = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));

    /* Release a hold left by drive_prepare_sleep(), now that the pins are set low */
    ESP_ERROR_CHECK(gpio_hold_dis(CONFIG_CAR_DRIVE_PWM_GPIO));
    ESP_ERROR_CHECK(gpio_hold_dis(CONFIG_CAR_DRIVE_FORWARD_GPIO));
    ESP_ERROR_CHECK(gpio_hold_dis(CONFIG_CAR_DRIVE_REVERSE_GPIO));
}

void drive_set(int speed)
{
    static int direction;  /* 1 forward, -1 reverse, 0 stopped */
    int next = (speed > 0) - (speed < 0);

    if (speed > 100 || speed < -100) {
        speed = next * 100;
    }
    if (next != direction) {
        /* Cut the power before changing direction */
        set_duty(0);
        ESP_ERROR_CHECK(gpio_set_level(CONFIG_CAR_DRIVE_FORWARD_GPIO, next > 0));
        ESP_ERROR_CHECK(gpio_set_level(CONFIG_CAR_DRIVE_REVERSE_GPIO, next < 0));
        direction = next;
    }
    set_duty(duty_for(speed));
}

void drive_prepare_sleep(void)
{
    ESP_ERROR_CHECK(ledc_stop(MODE, CHANNEL, 0));
    ESP_ERROR_CHECK(gpio_set_level(CONFIG_CAR_DRIVE_FORWARD_GPIO, 0));
    ESP_ERROR_CHECK(gpio_set_level(CONFIG_CAR_DRIVE_REVERSE_GPIO, 0));
    ESP_ERROR_CHECK(gpio_hold_en(CONFIG_CAR_DRIVE_PWM_GPIO));
    ESP_ERROR_CHECK(gpio_hold_en(CONFIG_CAR_DRIVE_FORWARD_GPIO));
    ESP_ERROR_CHECK(gpio_hold_en(CONFIG_CAR_DRIVE_REVERSE_GPIO));
}
