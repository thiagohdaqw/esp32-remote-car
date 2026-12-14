/*
 * Vibration, with the output reports used by the Linux drivers (hid-microsoft,
 * hid-nintendo and hid-playstation). Lengths exclude the report id.
 */

#include "app_log.h"
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_rom_crc.h"
#include "rumble.h"

#define RUMBLE_MS          CONFIG_CONTROLLER_RUMBLE_MS
#define STRENGTH           50   /* percent */
#define SETTLE_TIME        pdMS_TO_TICKS(200)  /* between connecting and the first report */

#define XBOX_REPORT        0x03
#define XBOX_MAIN_MOTORS   0x03

#define SWITCH_SUBCOMMAND  0x01
#define SWITCH_RUMBLE      0x10
#define SWITCH_VIBRATION   0x48  /* subcommand: enable vibration */
/* A rumble fades unless repeated, but writing too often congests the link and loses packets */
#define SWITCH_PERIOD      pdMS_TO_TICKS(250)
#define SWITCH_STOPS       4  /* a lost stop would leave the controller shaking */

#define SONY_LEN           77
#define PS4_REPORT         0x11
#define PS5_REPORT         0x31
#define SONY_CRC_SEED      0xA2
#define SONY_STRENGTH      (STRENGTH * 255 / 100)

/* 320 Hz and 160 Hz, silent and at about half amplitude */
static const uint8_t SWITCH_OFF[4] = {0x00, 0x01, 0x40, 0x40};
static const uint8_t SWITCH_ON[4] = {0x00, 0x89, 0x40, 0x62};

static const char *TAG = "rumble";

typedef struct {
    esp_hidh_dev_t *dev;
    gamepad_type_t type;
} request_t;

static QueueHandle_t s_requests;
static uint8_t s_counter;  /* packet number, 4 bits */

static bool send(esp_hidh_dev_t *dev, uint8_t report_id, uint8_t *data, size_t len)
{
    /* Fails without harm if the controller is gone */
    esp_err_t ret = esp_hidh_dev_output_set(dev, 0, report_id, data, len);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Could not send report %u: %s", report_id, esp_err_to_name(ret));
    }
    return ret == ESP_OK;
}

/*
 * As in Linux: ask for the longest effect, repeated, and stop it ourselves.
 * Controllers do not all honour a shorter duration.
 */
static void play_xbox(esp_hidh_dev_t *dev)
{
    /* Motors, left and right trigger, strong, weak, duration, delay, repeats */
    uint8_t data[8] = {XBOX_MAIN_MOTORS, 0, 0, STRENGTH, STRENGTH, 0xFF, 0, 0xFF};

    ESP_LOG_BUFFER_HEX_LEVEL(TAG, data, sizeof(data), ESP_LOG_DEBUG);
    if (send(dev, XBOX_REPORT, data, sizeof(data))) {
        vTaskDelay(pdMS_TO_TICKS(RUMBLE_MS));
        data[3] = data[4] = 0;
        send(dev, XBOX_REPORT, data, sizeof(data));
        ESP_LOGD(TAG, "Stopped");
    }
}

/* Both motors, after the packet number */
static void switch_fill(uint8_t *data, const uint8_t motor[4])
{
    data[0] = s_counter;
    s_counter = (s_counter + 1) & 0x0F;
    memcpy(&data[1], motor, 4);
    memcpy(&data[5], motor, 4);
}

static void play_switch(esp_hidh_dev_t *dev)
{
    uint8_t enable[11];
    switch_fill(enable, SWITCH_OFF);
    enable[9] = SWITCH_VIBRATION;
    enable[10] = 1;
    if (!send(dev, SWITCH_SUBCOMMAND, enable, sizeof(enable))) {
        return;
    }
    vTaskDelay(SWITCH_PERIOD);

    uint8_t data[9];
    TickType_t start = xTaskGetTickCount();
    while (xTaskGetTickCount() - start < pdMS_TO_TICKS(RUMBLE_MS)) {
        switch_fill(data, SWITCH_ON);
        if (!send(dev, SWITCH_RUMBLE, data, sizeof(data))) {
            return;
        }
        vTaskDelay(SWITCH_PERIOD);
    }
    /* A write that the link drops is not reported here, so always repeat */
    for (int i = 0; i < SWITCH_STOPS; i++) {
        switch_fill(data, SWITCH_OFF);
        if (!send(dev, SWITCH_RUMBLE, data, sizeof(data))) {
            return;
        }
        vTaskDelay(SWITCH_PERIOD);
    }
    ESP_LOGD(TAG, "Stopped");
}

/* A PlayStation report ends with a CRC of the report id and everything before it */
static bool send_sony(esp_hidh_dev_t *dev, uint8_t report_id, uint8_t data[SONY_LEN])
{
    const uint8_t prefix[] = {SONY_CRC_SEED, report_id};
    uint32_t crc = esp_rom_crc32_le(0, prefix, sizeof(prefix));
    crc = esp_rom_crc32_le(crc, data, SONY_LEN - 4);

    for (int i = 0; i < 4; i++) {
        data[SONY_LEN - 4 + i] = crc >> (8 * i);
    }
    return send(dev, report_id, data, SONY_LEN);
}

static void play_ps4(esp_hidh_dev_t *dev)
{
    uint8_t data[SONY_LEN] = {
        [0] = 0xC0,  /* HID report with CRC */
        [2] = 0x01,  /* set the motors only, not the light bar */
        [5] = SONY_STRENGTH,
        [6] = SONY_STRENGTH,
    };
    if (send_sony(dev, PS4_REPORT, data)) {
        vTaskDelay(pdMS_TO_TICKS(RUMBLE_MS));
        data[5] = data[6] = 0;
        send_sony(dev, PS4_REPORT, data);
    }
}

static void play_ps5(esp_hidh_dev_t *dev)
{
    uint8_t data[SONY_LEN] = {
        [1] = 0x10,  /* fixed tag */
        [2] = 0x03,  /* set the motors */
        [4] = SONY_STRENGTH,
        [5] = SONY_STRENGTH,
    };
    if (send_sony(dev, PS5_REPORT, data)) {
        vTaskDelay(pdMS_TO_TICKS(RUMBLE_MS));
        data[0] = 0x10;  /* next sequence number, in the high half */
        data[4] = data[5] = 0;
        send_sony(dev, PS5_REPORT, data);
    }
}

static void rumble_task(void *arg)
{
    request_t request;

    while (true) {
        xQueueReceive(s_requests, &request, portMAX_DELAY);
        vTaskDelay(SETTLE_TIME);
        ESP_LOGD(TAG, "Shaking the controller for %d ms", RUMBLE_MS);

        switch (request.type) {
        case GAMEPAD_TYPE_XBOX:   play_xbox(request.dev);   break;
        case GAMEPAD_TYPE_SWITCH: play_switch(request.dev); break;
        case GAMEPAD_TYPE_PS4:    play_ps4(request.dev);    break;
        case GAMEPAD_TYPE_PS5:    play_ps5(request.dev);    break;
        case GAMEPAD_TYPE_UNKNOWN: break;
        }
    }
}

void rumble_init(void)
{
    s_requests = xQueueCreate(1, sizeof(request_t));
    ESP_ERROR_CHECK(s_requests != NULL ? ESP_OK : ESP_ERR_NO_MEM);

    BaseType_t created = xTaskCreate(rumble_task, "rumble", 3 * 1024, NULL, 2, NULL);
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

void rumble_play(esp_hidh_dev_t *dev, gamepad_type_t type)
{
    if (RUMBLE_MS > 0 && type != GAMEPAD_TYPE_UNKNOWN) {
        request_t request = {.dev = dev, .type = type};
        xQueueOverwrite(s_requests, &request);
    }
}
