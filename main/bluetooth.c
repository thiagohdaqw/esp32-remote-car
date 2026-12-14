/*
 * Bluetooth stack setup, pairing and scanning.
 */

#include "app_log.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "bluetooth.h"

#define INQUIRY_LEN         4   /* units of 1.28 s */
#define SCAN_TIMEOUT        pdMS_TO_TICKS(8000)

static const char *TAG = "bluetooth";

static SemaphoreHandle_t s_scan_event;
static esp_bd_addr_t s_target;
static volatile bool s_found;
static esp_bd_addr_t s_other;     /* first gamepad seen that is not s_target */
static volatile bool s_has_other;
static esp_bd_addr_t s_ignored;
static bool s_has_ignored;

static bool is_new_match(const uint8_t *address)
{
    return !s_found && memcmp(address, s_target, sizeof(esp_bd_addr_t)) == 0;
}

/* Whether the device describes itself as a joystick or gamepad */
static bool is_gamepad(const esp_bt_gap_cb_param_t *param)
{
    for (int i = 0; i < param->disc_res.num_prop; i++) {
        const esp_bt_gap_dev_prop_t *prop = &param->disc_res.prop[i];
        if (prop->type == ESP_BT_GAP_DEV_PROP_COD) {
            uint32_t cod = *(uint32_t *)prop->val;
            uint32_t kind = esp_bt_gap_get_cod_minor_dev(cod) & 0x0F;
            return esp_bt_gap_get_cod_major_dev(cod) == ESP_BT_COD_MAJOR_DEV_PERIPHERAL &&
                   (kind == 1 || kind == 2);
        }
    }
    return false;
}

static void classic_gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT:
        ESP_LOGD(TAG, "Seen " ESP_BD_ADDR_STR "%s", ESP_BD_ADDR_HEX(param->disc_res.bda),
                 is_gamepad(param) ? ", a gamepad" : "");
        if (is_new_match(param->disc_res.bda)) {
            s_found = true;
            esp_bt_gap_cancel_discovery();
        } else if (!s_has_other && is_gamepad(param) &&
                   !(s_has_ignored && memcmp(param->disc_res.bda, s_ignored, sizeof(s_ignored)) == 0)) {
            memcpy(s_other, param->disc_res.bda, sizeof(s_other));
            s_has_other = true;  /* keep searching: the preferred one may still answer */
        }
        break;
    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
        if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) {
            xSemaphoreGive(s_scan_event);
        }
        break;
    case ESP_BT_GAP_CFM_REQ_EVT:
        esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;
    case ESP_BT_GAP_PIN_REQ_EVT: {
        esp_bt_pin_code_t pin = "000000000000000";
        pin[15] = '0';
        esp_bt_gap_pin_reply(param->pin_req.bda, true, param->pin_req.min_16_digit ? 16 : 4, pin);
        break;
    }
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGD(TAG, "Pairing succeeded");
        } else {
            ESP_LOGW(TAG, "Pairing failed (status %d)", param->auth_cmpl.stat);
        }
        break;
    default:
        break;
    }
}

/* A game controller has no screen or keyboard to confirm with, so pair "just works" and bond. */
static void configure_pairing(void)
{
    esp_bt_io_cap_t bt_iocap = ESP_BT_IO_CAP_NONE;
    ESP_ERROR_CHECK(esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &bt_iocap, sizeof(bt_iocap)));
    esp_bt_pin_code_t pin = "0000";
    ESP_ERROR_CHECK(esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, pin));
}

void bluetooth_init(void)
{
    s_scan_event = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(s_scan_event ? ESP_OK : ESP_ERR_NO_MEM);

    /* Only Classic Bluetooth is used: give the BLE memory back */
    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT));

    esp_bluedroid_config_t bluedroid_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bluedroid_init_with_cfg(&bluedroid_cfg));
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_gap_register_callback(classic_gap_cb));
    configure_pairing();
    ESP_ERROR_CHECK(esp_bt_gap_set_device_name(CONFIG_CAR_BT_NAME));
}

void bluetooth_shutdown(void)
{
    /* Best effort: sleeping powers the radio down in any case */
    esp_bluedroid_disable();
    esp_bluedroid_deinit();
    esp_bt_controller_disable();
    esp_bt_controller_deinit();
}

void bluetooth_allow_connections(bool discoverable)
{
    ESP_ERROR_CHECK(esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE,
                                             discoverable ? ESP_BT_GENERAL_DISCOVERABLE
                                                          : ESP_BT_NON_DISCOVERABLE));
}

void bluetooth_ignore(const esp_bd_addr_t address)
{
    memcpy(s_ignored, address, sizeof(s_ignored));
    s_has_ignored = true;
}

bool bluetooth_find(const esp_bd_addr_t preferred, bool accept_other, esp_bd_addr_t found)
{
    memcpy(s_target, preferred, sizeof(s_target));
    s_found = false;
    s_has_other = false;

    xSemaphoreTake(s_scan_event, 0);  /* drop any stale event */
    esp_err_t err = esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, INQUIRY_LEN, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Inquiry failed: %s", esp_err_to_name(err));
        return false;
    }
    xSemaphoreTake(s_scan_event, SCAN_TIMEOUT);

    if (s_found) {
        memcpy(found, s_target, sizeof(s_target));
    } else if (accept_other && s_has_other) {
        memcpy(found, s_other, sizeof(s_other));
    } else {
        return false;
    }
    return true;
}
