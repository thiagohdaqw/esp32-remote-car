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
 * While a phone is connected there is no searching and no low power.
 */

#include "app_log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_attr.h"
#include "bluetooth.h"
#include "controller.h"
#include "hid_link.h"
#include "input.h"
#include "phone_link.h"
#include "power.h"

#define SCAN_PERIOD      pdMS_TO_TICKS(10000)
#define LOW_POWER_AFTER  pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_AFTER_S * 1000)
#define BACKOFF_MIN      pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_SCAN_MIN_S * 1000)
#define BACKOFF_MAX      pdMS_TO_TICKS(CONFIG_CONTROLLER_LOW_POWER_SCAN_MAX_S * 1000)
#define CONNECT_TIMEOUT  pdMS_TO_TICKS(30000)
#define AWAKE_TIME       pdMS_TO_TICKS(CONFIG_CONTROLLER_AWAKE_S * 1000)
#ifdef CONFIG_CONTROLLER_DEEP_SLEEP
#define DEEP_SLEEP       true
#else
#define DEEP_SLEEP       false
#endif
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

/* Length of the last deep sleep, kept through it; 0 when not in a sleep cycle */
static RTC_DATA_ATTR uint32_t s_sleep_s;
static bool s_search_after_wake;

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

/* A phone connected or left: either way the car is in use */
static void on_phone_changed(void)
{
    TickType_t now = xTaskGetTickCount();

    taskENTER_CRITICAL(&s_state_lock);
    s_idle_since = now;
    taskEXIT_CRITICAL(&s_state_lock);
    xTaskNotifyGive(s_task);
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

/* One step of the LowPower state when it sleeps: search once, listen a while, sleep. */
static void sleep_cycle(void)
{
    static TickType_t awake_until;

    if (s_search_after_wake) {
        s_search_after_wake = false;
        awake_until = xTaskGetTickCount() + AWAKE_TIME;
        scan_and_connect(CONTROLLER_LOW_POWER);
        return;
    }
    int32_t left = (int32_t)(awake_until - xTaskGetTickCount());
    if (left > 0) {
        ulTaskNotifyTake(pdTRUE, left);
        return;
    }
    uint32_t next = s_sleep_s ? s_sleep_s * 2 : CONFIG_CONTROLLER_LOW_POWER_SCAN_MIN_S;
    s_sleep_s = next < CONFIG_CONTROLLER_LOW_POWER_SCAN_MAX_S ? next : CONFIG_CONTROLLER_LOW_POWER_SCAN_MAX_S;
    ESP_LOGD(TAG, "Sleeping for %u s", (unsigned)s_sleep_s);
    power_sleep(s_sleep_s);
}

static void controller_task(void *arg)
{
    TickType_t last_scan = xTaskGetTickCount() - SCAN_PERIOD;
    TickType_t backoff = BACKOFF_MIN;  /* wait between scans in low power */

    ESP_LOGD(TAG, "State: %s", state_name(s_state));
    while (true) {
        controller_state_t state = controller_get_state();

        /* Searching would stall the phone's commands, and sleeping would drop it */
        if (phone_link_connected() &&
            (state == CONTROLLER_WAITING_CONNECTION || state == CONTROLLER_LOW_POWER)) {
            backoff = BACKOFF_MIN;
            s_sleep_s = 0;
            s_search_after_wake = false;
            transition(CONTROLLER_LOW_POWER, CONTROLLER_WAITING_CONNECTION);
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }

        switch (state) {
        case CONTROLLER_WAITING_CONNECTION:
        case CONTROLLER_LOW_POWER: {
            /* After a wake, a failed connection returns to low power at once */
            if (state == CONTROLLER_WAITING_CONNECTION &&
                (s_sleep_s != 0 || xTaskGetTickCount() - s_idle_since >= LOW_POWER_AFTER)) {
                transition(CONTROLLER_WAITING_CONNECTION, CONTROLLER_LOW_POWER);
                break;
            }
            if (DEEP_SLEEP && state == CONTROLLER_LOW_POWER) {
                sleep_cycle();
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
            s_sleep_s = 0;
            s_search_after_wake = false;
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
    if (DEEP_SLEEP && s_sleep_s != 0 && power_woke_from_timer()) {
        s_state = CONTROLLER_LOW_POWER;
        s_search_after_wake = true;
    } else {
        s_sleep_s = 0;
    }

    /* Create the task before accepting connections, as state changes notify it */
    BaseType_t created = xTaskCreate(controller_task, "controller", 6 * 1024, NULL, 2, &s_task);
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    bluetooth_allow_connections(true);
    phone_link_init(on_phone_changed);
}
