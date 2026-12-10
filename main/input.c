#include "app_log.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "input.h"

#define REPORT_MAX_LEN   64
#define REPORT_SLOTS     4

static const char *TAG = "input";

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static gamepad_state_t s_gamepad;  /* guarded by s_lock */
static gamepad_type_t s_type;

/* Last value of the reports we cannot decode, which are printed as raw bytes */
static struct {
    bool used;
    uint8_t id;
    uint16_t len;
    uint8_t data[REPORT_MAX_LEN];
} s_reports[REPORT_SLOTS];

static void save_gamepad(const gamepad_state_t *gamepad)
{
    taskENTER_CRITICAL(&s_lock);
    s_gamepad = *gamepad;
    taskEXIT_CRITICAL(&s_lock);
}

gamepad_state_t input_get(void)
{
    taskENTER_CRITICAL(&s_lock);
    gamepad_state_t gamepad = s_gamepad;
    taskEXIT_CRITICAL(&s_lock);
    return gamepad;
}

void input_reset(gamepad_type_t type)
{
    s_type = type;
    memset(s_reports, 0, sizeof(s_reports));
    save_gamepad(&(gamepad_state_t){0});
}

static bool report_changed(uint8_t id, const uint8_t *data, uint16_t len)
{
    if (len > REPORT_MAX_LEN) {
        len = REPORT_MAX_LEN;
    }
    for (int i = 0; i < REPORT_SLOTS; i++) {
        if (s_reports[i].used && s_reports[i].id != id) {
            continue;
        }
        if (s_reports[i].used && s_reports[i].len == len && memcmp(s_reports[i].data, data, len) == 0) {
            return false;
        }
        s_reports[i].used = true;
        s_reports[i].id = id;
        s_reports[i].len = len;
        memcpy(s_reports[i].data, data, len);
        return true;
    }
    return true;  /* more report ids than slots: print everything */
}

void input_report(const char *usage, uint8_t report_id, const uint8_t *data, size_t len)
{
    gamepad_state_t state = s_gamepad;  /* only this task writes it */

    if (gamepad_parse(s_type, report_id, data, len, &state)) {
        if (!gamepad_equal(&state, &s_gamepad)) {
            save_gamepad(&state);
            if (APP_DEBUG) {
                char text[GAMEPAD_TEXT_LEN];
                gamepad_format(&state, text, sizeof(text));
                ESP_LOGD(TAG, "%s", text);
            }
        }
        return;
    }
    if (APP_DEBUG && report_changed(report_id, data, len)) {
        ESP_LOGD(TAG, "Unknown %s report %u:", usage, report_id);
        ESP_LOG_BUFFER_HEX_LEVEL(TAG, data, len, ESP_LOG_DEBUG);
    }
}
