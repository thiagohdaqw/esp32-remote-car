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

#include "app_log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bluetooth.h"
#include "controller.h"
#include "hid_link.h"
#include "input.h"

#define SCAN_PERIOD      pdMS_TO_TICKS(10000)
#define LOW_POWER_AFTER  pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_AFTER_S * 1000)
#define BACKOFF_MIN      pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_SCAN_MIN_S * 1000)
#define BACKOFF_MAX      pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_SCAN_MAX_S * 1000)
#define CONNECT_TIMEOUT  pdMS_TO_TICKS(30000)
#ifdef CONFIG_CONTROLLER_ACCEPT_OTHERS
#define ACCEPT_OTHERS    true
#else
#define ACCEPT_OTHERS    false
#endif

static const char *TAG = "controller";

static esp_bd_addr_t s_address;  /* parsed from CONFIG_CONTROLLER_BT_ADDRESS */

static portMUX_TYPE s_state_lock = portMUX_INITIALIZER_UNLOCKED;
static controller_state_t s_state = CONTROLLER_WAITING_CONNECTION;
static TaskHandle_t s_task;
static TickType_t s_idle_since;  /* boot, or the last disconnection */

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
    ESP_LOGD(TAG, "State: %s", state_name(state));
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

controller_state_t controller_get_state(void)
{
    taskENTER_CRITICAL(&s_state_lock);
    controller_state_t state = s_state;
    taskEXIT_CRITICAL(&s_state_lock);
    return state;
}

gamepad_state_t controller_get_gamepad(void)
{
    gamepad_state_t gamepad = {0};

    if (controller_get_state() == CONTROLLER_CONNECTED) {
        gamepad = input_get();
    }
    return gamepad;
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

static void on_opened(void)
{
    set_state(CONTROLLER_CONNECTED);
}

static void on_open_failed(void)
{
    transition(CONTROLLER_CONNECTING, CONTROLLER_WAITING_CONNECTION);
}

static void on_closed(void)
{
    set_state(CONTROLLER_WAITING_CONNECTION);
}

/* `from` is the waiting state we are scanning in */
static void scan_and_connect(controller_state_t from)
{
    ESP_LOGD(TAG, "Looking for the controller " ESP_BD_ADDR_STR, ESP_BD_ADDR_HEX(s_address));
    esp_bd_addr_t found;
    if (!bluetooth_find(s_address, ACCEPT_OTHERS, found)) {
        ESP_LOGD(TAG, "Controller not found. Is it in pairing mode?");
        return;
    }
    /* It may have connected by itself while we were scanning */
    if (!transition(from, CONTROLLER_CONNECTING)) {
        return;
    }
    ESP_LOGD(TAG, "Found " ESP_BD_ADDR_STR ", pairing", ESP_BD_ADDR_HEX(found));

    if (!hid_link_connect(found)) {
        transition(CONTROLLER_CONNECTING, CONTROLLER_WAITING_CONNECTION);
    }
}

static void controller_task(void *arg)
{
    TickType_t last_scan = xTaskGetTickCount() - SCAN_PERIOD;
    TickType_t backoff = BACKOFF_MIN;  /* wait between scans in low power */

    ESP_LOGD(TAG, "State: %s", state_name(s_state));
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

    static const hid_link_events_t events = {
        .opened = on_opened,
        .open_failed = on_open_failed,
        .closed = on_closed,
    };
    hid_link_init(s_address, ACCEPT_OTHERS, &events);

    s_idle_since = xTaskGetTickCount();

    /* Create the task before accepting connections, as state changes notify it */
    BaseType_t created = xTaskCreate(controller_task, "controller", 6 * 1024, NULL, 2, &s_task);
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    bluetooth_allow_connections();
}
