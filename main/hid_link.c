/*
 * HID connection to the controller.
 */

#include "app_log.h"
#include <stdio.h>
#include <string.h>
#include "esp_hidh.h"
#include "hid_link.h"
#include "input.h"

static const char *TAG = "hid_link";

static esp_bd_addr_t s_address;
static hid_link_events_t s_events;

static bool is_our_controller(esp_hidh_dev_t *dev)
{
    const uint8_t *address = dev ? esp_hidh_dev_bda_get(dev) : NULL;
    return address && memcmp(address, s_address, sizeof(s_address)) == 0;
}

static void hidh_cb(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_hidh_event_data_t *param = event_data;

    switch ((esp_hidh_event_t)id) {
    case ESP_HIDH_OPEN_EVENT:
        if (param->open.status != ESP_OK) {
            ESP_LOGW(TAG, "Connection failed: %s", esp_err_to_name(param->open.status));
            s_events.open_failed();
        } else if (!is_our_controller(param->open.dev)) {
            ESP_LOGW(TAG, "Rejecting a device that is not the controller");
            esp_hidh_dev_close(param->open.dev);
        } else {
            const char *name = esp_hidh_dev_name_get(param->open.dev);
            ESP_LOGD(TAG, "Connected to %s", name ? name : "(unknown)");
            if (APP_DEBUG) {
                esp_hidh_dev_dump(param->open.dev, stdout);
            }
            gamepad_type_t type = gamepad_identify(esp_hidh_dev_vendor_id_get(param->open.dev),
                                                   esp_hidh_dev_product_id_get(param->open.dev));
            if (type == GAMEPAD_TYPE_UNKNOWN) {
                ESP_LOGW(TAG, "Unsupported controller model: its input cannot be decoded");
            }
            input_reset(type);  /* before anyone can read it as connected */
            s_events.opened();
        }
        break;
    case ESP_HIDH_INPUT_EVENT:
        if (is_our_controller(param->input.dev)) {
            input_report(esp_hid_usage_str(param->input.usage), param->input.report_id,
                         param->input.data, param->input.length);
        }
        break;
    case ESP_HIDH_BATTERY_EVENT:
        ESP_LOGD(TAG, "Battery: %d%%", param->battery.level);
        break;
    case ESP_HIDH_CLOSE_EVENT:
        if (is_our_controller(param->close.dev)) {
            s_events.closed();
        }
        break;
    default:
        break;
    }
}

void hid_link_init(const esp_bd_addr_t address, const hid_link_events_t *events)
{
    memcpy(s_address, address, sizeof(s_address));
    s_events = *events;

    esp_hidh_config_t config = {
        .callback = hidh_cb,
        .event_stack_size = 4096,
    };
    ESP_ERROR_CHECK(esp_hidh_init(&config));
}

bool hid_link_connect(void)
{
    return esp_hidh_dev_open(s_address, ESP_HID_TRANSPORT_BT, 0) != NULL;
}
