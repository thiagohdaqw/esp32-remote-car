/*
 * Game controller state machine:
 *
 *   WaitingConnection --found--> Connecting --opened--> Connected
 *       |  ^                          |                     |
 *       |  +--------- failed ---------+---- disconnected ---+
 *       |
 *       +--nothing for a while--> LowPower --found--> Connecting
 *
 * A paired controller can also connect by itself from any of the waiting states.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_gattc_api.h"
#include "esp_hidh.h"
#include "esp_hidh_gattc.h"
#include "bluetooth.h"
#include "controller.h"

#define SCAN_PERIOD      pdMS_TO_TICKS(10000)
#define LOW_POWER_AFTER  pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_AFTER_S * 1000)
#define BACKOFF_MIN      pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_SCAN_MIN_S * 1000)
#define BACKOFF_MAX      pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_SCAN_MAX_S * 1000)
#define CONNECT_TIMEOUT  pdMS_TO_TICKS(30000)
#define REPORT_MAX_LEN   64
#define REPORT_SLOTS     4

static const char *TAG = "controller";

static esp_bd_addr_t s_address;  /* parsed from CONFIG_CONTROLLER_BT_ADDRESS */

static portMUX_TYPE s_state_lock = portMUX_INITIALIZER_UNLOCKED;
static controller_state_t s_state = CONTROLLER_WAITING_CONNECTION;
static TaskHandle_t s_task;
static TickType_t s_idle_since;  /* boot, or the last disconnection */

/* Latest controller input, guarded by s_state_lock */
static gamepad_state_t s_gamepad;

/* Same for reports we cannot decode, which are printed as raw bytes */
static struct {
    bool used;
    uint8_t id;
    uint16_t len;
    uint8_t data[REPORT_MAX_LEN];
} s_reports[REPORT_SLOTS];

static const char *state_name(controller_state_t state)
{
    switch (state) {
    case CONTROLLER_WAITING_CONNECTION: return "WaitingConnection";
    case CONTROLLER_CONNECTING:         return "Connecting";
    case CONTROLLER_CONNECTED:          return "Connected";
    case CONTROLLER_LOW_POWER:          return "LowPower";
    }
    return "?";
}

static void announce_state(controller_state_t state)
{
    printf("[state] %s\n", state_name(state));
    xTaskNotifyGive(s_task);
}

static void set_state(controller_state_t next)
{
    TickType_t now = xTaskGetTickCount();

    taskENTER_CRITICAL(&s_state_lock);
    bool changed = s_state != next;
    if (changed && s_state == CONTROLLER_CONNECTED) {
        s_idle_since = now;
    }
    s_state = next;
    taskEXIT_CRITICAL(&s_state_lock);

    if (changed) {
        announce_state(next);
    }
}

/* Changes state only if it is still `from`: events can arrive from another task at any time. */
static bool transition(controller_state_t from, controller_state_t to)
{
    taskENTER_CRITICAL(&s_state_lock);
    bool ok = s_state == from;
    if (ok) {
        s_state = to;
    }
    taskEXIT_CRITICAL(&s_state_lock);

    if (ok) {
        announce_state(to);
    }
    return ok;
}

gamepad_state_t controller_get_gamepad(void)
{
    gamepad_state_t gamepad = {0};

    taskENTER_CRITICAL(&s_state_lock);
    if (s_state == CONTROLLER_CONNECTED) {
        gamepad = s_gamepad;
    }
    taskEXIT_CRITICAL(&s_state_lock);
    return gamepad;
}

static void save_gamepad(const gamepad_state_t *gamepad)
{
    taskENTER_CRITICAL(&s_state_lock);
    s_gamepad = *gamepad;
    taskEXIT_CRITICAL(&s_state_lock);
}

controller_state_t controller_get_state(void)
{
    taskENTER_CRITICAL(&s_state_lock);
    controller_state_t state = s_state;
    taskEXIT_CRITICAL(&s_state_lock);
    return state;
}

static bool parse_address(const char *text, esp_bd_addr_t address)
{
    unsigned int b[6];
    int end = 0;

    if (sscanf(text, "%2x:%2x:%2x:%2x:%2x:%2x%n", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &end) != 6 ||
        text[end] != '\0') {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        address[i] = b[i];
    }
    return true;
}

static bool is_our_controller(esp_hidh_dev_t *dev)
{
    const uint8_t *address = dev ? esp_hidh_dev_bda_get(dev) : NULL;
    return address && memcmp(address, s_address, sizeof(s_address)) == 0;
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

static void print_input(const esp_hidh_event_data_t *param)
{
    gamepad_state_t state = s_gamepad;

    if (gamepad_parse(param->input.report_id, param->input.data, param->input.length, &state)) {
        if (!gamepad_equal(&state, &s_gamepad)) {
            save_gamepad(&state);
            gamepad_print(&state);
        }
        return;
    }
    if (!report_changed(param->input.report_id, param->input.data, param->input.length)) {
        return;
    }
    printf("[raw] %-8s id %3u:", esp_hid_usage_str(param->input.usage), param->input.report_id);
    for (int i = 0; i < param->input.length; i++) {
        printf(" %02x", param->input.data[i]);
    }
    printf("\n");
}

static void hidh_cb(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_hidh_event_data_t *param = event_data;

    switch ((esp_hidh_event_t)id) {
    case ESP_HIDH_OPEN_EVENT:
        if (param->open.status != ESP_OK) {
            ESP_LOGW(TAG, "Connection failed: %s", esp_err_to_name(param->open.status));
            transition(CONTROLLER_CONNECTING, CONTROLLER_WAITING_CONNECTION);
        } else if (!is_our_controller(param->open.dev)) {
            ESP_LOGW(TAG, "Rejecting a device that is not the controller");
            esp_hidh_dev_close(param->open.dev);
        } else {
            const char *name = esp_hidh_dev_name_get(param->open.dev);
            printf("Connected to %s\n", name ? name : "(unknown)");
            esp_hidh_dev_dump(param->open.dev, stdout);
            memset(s_reports, 0, sizeof(s_reports));
            save_gamepad(&(gamepad_state_t){0});
            set_state(CONTROLLER_CONNECTED);
        }
        break;
    case ESP_HIDH_INPUT_EVENT:
        if (is_our_controller(param->input.dev)) {
            print_input(param);
        }
        break;
    case ESP_HIDH_BATTERY_EVENT:
        printf("[battery] %d%%\n", param->battery.level);
        break;
    case ESP_HIDH_CLOSE_EVENT:
        if (is_our_controller(param->close.dev)) {
            set_state(CONTROLLER_WAITING_CONNECTION);
        }
        break;
    default:
        break;
    }
}

/* `from` is the waiting state we are scanning in */
static void scan_and_connect(controller_state_t from)
{
    bluetooth_device_t device;

    printf("Looking for the controller " ESP_BD_ADDR_STR "...\n", ESP_BD_ADDR_HEX(s_address));
    if (!bluetooth_find(s_address, &device)) {
        printf("Controller not found. Is it in pairing mode?\n");
        return;
    }
    /* It may have connected by itself while we were scanning */
    if (!transition(from, CONTROLLER_CONNECTING)) {
        return;
    }
    printf("Found it over %s, pairing...\n", device.transport == ESP_HID_TRANSPORT_BLE ? "BLE" : "Classic");

    /* Blocks for BLE; returns at once for Classic. The result arrives in hidh_cb. */
    if (esp_hidh_dev_open(s_address, device.transport, device.ble_addr_type) == NULL) {
        transition(CONTROLLER_CONNECTING, CONTROLLER_WAITING_CONNECTION);
    }
}

static void controller_task(void *arg)
{
    TickType_t last_scan = xTaskGetTickCount() - SCAN_PERIOD;
    TickType_t backoff = BACKOFF_MIN;  /* wait between scans in low power */

    printf("[state] %s\n", state_name(s_state));
    while (true) {
        controller_state_t state = controller_get_state();

        switch (state) {
        case CONTROLLER_WAITING_CONNECTION:
        case CONTROLLER_LOW_POWER: {
            if (state == CONTROLLER_WAITING_CONNECTION && xTaskGetTickCount() - s_idle_since >= LOW_POWER_AFTER) {
                transition(CONTROLLER_WAITING_CONNECTION, CONTROLLER_LOW_POWER);
                break;
            }
            TickType_t period = state == CONTROLLER_LOW_POWER ? backoff : SCAN_PERIOD;
            TickType_t elapsed = xTaskGetTickCount() - last_scan;
            if (elapsed < period) {
                ulTaskNotifyTake(pdTRUE, period - elapsed);
            } else {
                last_scan = xTaskGetTickCount();
                scan_and_connect(state);
                if (state == CONTROLLER_LOW_POWER) {
                    backoff = backoff * 2 < BACKOFF_MAX ? backoff * 2 : BACKOFF_MAX;
                }
            }
            break;
        }
        case CONTROLLER_CONNECTING:
            if (ulTaskNotifyTake(pdTRUE, CONNECT_TIMEOUT) == 0) {
                ESP_LOGW(TAG, "Connection timed out");
                transition(CONTROLLER_CONNECTING, CONTROLLER_WAITING_CONNECTION);
            }
            break;
        case CONTROLLER_CONNECTED:
            backoff = BACKOFF_MIN;
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            break;
        }
    }
}

void controller_start(void)
{
    if (!parse_address(CONFIG_CONTROLLER_BT_ADDRESS, s_address)) {
        ESP_LOGE(TAG, "Invalid controller address \"%s\", fix it with idf.py menuconfig",
                 CONFIG_CONTROLLER_BT_ADDRESS);
        abort();
    }

    ESP_ERROR_CHECK(esp_ble_gattc_register_callback(esp_hidh_gattc_event_handler));
    esp_hidh_config_t config = {
        .callback = hidh_cb,
        .event_stack_size = 4096,
    };
    ESP_ERROR_CHECK(esp_hidh_init(&config));

    s_idle_since = xTaskGetTickCount();

    /* Create the task before accepting connections, as state changes notify it */
    BaseType_t created = xTaskCreate(controller_task, "controller", 6 * 1024, NULL, 2, &s_task);
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    bluetooth_allow_connections();
}
