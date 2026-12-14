/*
 * HID connection to the controller.
 */

#include "app_log.h"
#include <stdio.h>
#include <string.h>
#include "esp_hidh.h"
#include "bluetooth.h"
#include "hid_link.h"
#include "input.h"
#include "rumble.h"

static const char *TAG = "hid_link";

static esp_bd_addr_t s_preferred;
static bool s_accept_other;
static hid_link_events_t s_events;
static esp_hidh_dev_t *s_dev;  /* the connected controller */

static void on_open(esp_hidh_dev_t *dev)
{
    const uint8_t *address = esp_hidh_dev_bda_get(dev);
    gamepad_type_t type = gamepad_identify(esp_hidh_dev_vendor_id_get(dev), esp_hidh_dev_product_id_get(dev));
    bool preferred = address && memcmp(address, s_preferred, sizeof(s_preferred)) == 0;

    if (s_dev != NULL || !(preferred || (s_accept_other && type != GAMEPAD_TYPE_UNKNOWN))) {
        ESP_LOGW(TAG, "Rejecting a device (%04x:%04x): not the controller or not a supported model",
                 esp_hidh_dev_vendor_id_get(dev), esp_hidh_dev_product_id_get(dev));
        if (address && type == GAMEPAD_TYPE_UNKNOWN) {
            bluetooth_ignore(address);
        }
        esp_hidh_dev_close(dev);
        s_events.open_failed();
        return;
    }
    if (type == GAMEPAD_TYPE_UNKNOWN) {
        ESP_LOGW(TAG, "Unsupported controller model: its input cannot be decoded");
    }
    const char *name = esp_hidh_dev_name_get(dev);
    ESP_LOGD(TAG, "Connected to %s", name ? name : "(unknown)");
    if (APP_DEBUG) {
        esp_hidh_dev_dump(dev, stdout);
    }
    input_reset(type);  /* before anyone can read it as connected */
    s_dev = dev;
    s_events.opened();
    rumble_play(dev, type);
}

static void hidh_cb(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_hidh_event_data_t *param = event_data;

    switch ((esp_hidh_event_t)id) {
    case ESP_HIDH_OPEN_EVENT:
        if (param->open.status != ESP_OK) {
            ESP_LOGW(TAG, "Connection failed: %s", esp_err_to_name(param->open.status));
            s_events.open_failed();
        } else {
            on_open(param->open.dev);
        }
        break;
    case ESP_HIDH_INPUT_EVENT:
        if (param->input.dev == s_dev) {
            input_report(esp_hid_usage_str(param->input.usage), param->input.report_id,
                         param->input.data, param->input.length);
        }
        break;
    case ESP_HIDH_BATTERY_EVENT:
        ESP_LOGD(TAG, "Battery: %d%%", param->battery.level);
        break;
    case ESP_HIDH_CLOSE_EVENT:
        if (param->close.dev != NULL && param->close.dev == s_dev) {
            s_dev = NULL;
            s_events.closed();
        }
        break;
    default:
        break;
    }
}

void hid_link_init(const esp_bd_addr_t preferred, bool accept_other, const hid_link_events_t *events)
{
    memcpy(s_preferred, preferred, sizeof(s_preferred));
    s_accept_other = accept_other;
    s_events = *events;

    rumble_init();

    esp_hidh_config_t config = {
        .callback = hidh_cb,
        .event_stack_size = 4096,
    };
    ESP_ERROR_CHECK(esp_hidh_init(&config));
}

bool hid_link_connect(const esp_bd_addr_t address)
{
    esp_bd_addr_t target;
    memcpy(target, address, sizeof(target));
    return esp_hidh_dev_open(target, ESP_HID_TRANSPORT_BT, 0) != NULL;
}
