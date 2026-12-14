/*
 * Serial (SPP) connection from the phone app.
 */

#include "app_log.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_spp_api.h"
#include "bluetooth.h"
#include "phone_link.h"

/* The app repeats its command every 50 ms: stop if it goes quiet */
#define COMMAND_TIMEOUT  pdMS_TO_TICKS(500)
#define LINE_MAX_LEN     16

static const char *TAG = "phone_link";

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_handle;            /* 0 without a phone; guarded by s_lock */
static int s_drive, s_steer;         /* guarded by s_lock */
static TickType_t s_received;        /* guarded by s_lock */
static bool s_has_command;           /* guarded by s_lock */

static void (*s_changed)(void);
static char s_line[LINE_MAX_LEN];    /* only the Bluetooth task uses these two */
static size_t s_line_len;

static int clamp(int value)
{
    return value > 100 ? 100 : value < -100 ? -100 : value;
}

static void handle_line(const char *line)
{
    int drive, steer;
    if (sscanf(line, "%d,%d", &drive, &steer) != 2) {
        ESP_LOGW(TAG, "Bad command \"%s\"", line);
        return;
    }
    drive = clamp(drive);
    steer = clamp(steer);
    TickType_t now = xTaskGetTickCount();

    taskENTER_CRITICAL(&s_lock);
    bool changed = !s_has_command || drive != s_drive || steer != s_steer;
    s_drive = drive;
    s_steer = steer;
    s_received = now;
    s_has_command = true;
    taskEXIT_CRITICAL(&s_lock);

    /* The app repeats itself, so only what differs is worth printing */
    if (changed) {
        ESP_LOGD(TAG, "Drive %d, steer %d", drive, steer);
    }
}

/* Data arrives in pieces of any size, so lines are put together here */
static void handle_data(const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (data[i] == '\n') {
            if (s_line_len < sizeof(s_line)) {
                s_line[s_line_len] = '\0';
                handle_line(s_line);
            }
            s_line_len = 0;
        } else if (s_line_len < sizeof(s_line)) {
            s_line[s_line_len++] = data[i];  /* a line that fills it is dropped */
        }
    }
}

/* Takes `handle` as the phone's, unless there is one already */
static bool claim(uint32_t handle)
{
    taskENTER_CRITICAL(&s_lock);
    bool free = s_handle == 0;
    if (free) {
        s_handle = handle;
        s_has_command = false;
    }
    taskEXIT_CRITICAL(&s_lock);
    return free;
}

static bool release(uint32_t handle)
{
    taskENTER_CRITICAL(&s_lock);
    bool ours = s_handle == handle;
    if (ours) {
        s_handle = 0;
        s_has_command = false;
    }
    taskEXIT_CRITICAL(&s_lock);
    return ours;
}

static void spp_cb(esp_spp_cb_event_t event, esp_spp_cb_param_t *param)
{
    switch (event) {
    case ESP_SPP_INIT_EVT:
        if (param->init.status == ESP_SPP_SUCCESS) {
            esp_spp_start_srv(ESP_SPP_SEC_AUTHENTICATE, ESP_SPP_ROLE_SLAVE, 0, "car");
        } else {
            ESP_LOGE(TAG, "Serial port failed to start (status %d)", param->init.status);
        }
        break;
    case ESP_SPP_SRV_OPEN_EVT:
        if (!claim(param->srv_open.handle)) {
            esp_spp_disconnect(param->srv_open.handle);  /* one phone at a time */
            break;
        }
        ESP_LOGD(TAG, "Phone connected");
        s_line_len = 0;
        /* Hide from other phones while this one is connected */
        bluetooth_allow_connections(false);
        s_changed();
        break;
    case ESP_SPP_CLOSE_EVT:
        if (release(param->close.handle)) {
            ESP_LOGD(TAG, "Phone disconnected");
            bluetooth_allow_connections(true);
            s_changed();
        }
        break;
    case ESP_SPP_DATA_IND_EVT:
        if (param->data_ind.handle == s_handle) {
            handle_data(param->data_ind.data, param->data_ind.len);
        }
        break;
    default:
        break;
    }
}

bool phone_link_connected(void)
{
    taskENTER_CRITICAL(&s_lock);
    bool connected = s_handle != 0;
    taskEXIT_CRITICAL(&s_lock);
    return connected;
}

gamepad_state_t phone_link_get_gamepad(void)
{
    TickType_t now = xTaskGetTickCount();
    int drive = 0, steer = 0;

    taskENTER_CRITICAL(&s_lock);
    if (s_has_command && now - s_received < COMMAND_TIMEOUT) {
        drive = s_drive;
        steer = s_steer;
    } else {
        s_has_command = false;
    }
    taskEXIT_CRITICAL(&s_lock);

    return (gamepad_state_t){
        .rt = drive > 0 ? drive : 0,
        .lt = drive < 0 ? -drive : 0,
        .rx = steer,
    };
}

void phone_link_init(void (*changed)(void))
{
    s_changed = changed;
    ESP_ERROR_CHECK(esp_spp_register_callback(spp_cb));

    esp_spp_cfg_t cfg = {
        .mode = ESP_SPP_MODE_CB,
        .enable_l2cap_ertm = true,
    };
    ESP_ERROR_CHECK(esp_spp_enhanced_init(&cfg));
}
