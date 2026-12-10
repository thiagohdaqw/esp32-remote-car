/*
 * Bluetooth stack setup, pairing and scanning.
 */

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_gap_ble_api.h"
#include "bluetooth.h"

#define CLASSIC_INQUIRY_LEN 4   /* units of 1.28 s */
#define BLE_SCAN_SECONDS    4
#define SCAN_TIMEOUT        pdMS_TO_TICKS(8000)

static const char *TAG = "bluetooth";

static SemaphoreHandle_t s_scan_event;
static esp_bd_addr_t s_target;
static bluetooth_device_t s_device;
static volatile bool s_found;

static esp_ble_scan_params_t s_ble_scan_params = {
    .scan_type          = BLE_SCAN_TYPE_ACTIVE,
    .own_addr_type      = BLE_ADDR_TYPE_PUBLIC,
    .scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL,
    .scan_interval      = ESP_BLE_GAP_SCAN_ITVL_MS(50),
    .scan_window        = ESP_BLE_GAP_SCAN_WIN_MS(30),
    .scan_duplicate     = BLE_SCAN_DUPLICATE_ENABLE,
};

static bool is_new_match(const uint8_t *address)
{
    return !s_found && memcmp(address, s_target, sizeof(esp_bd_addr_t)) == 0;
}

static void classic_gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT:
        if (is_new_match(param->disc_res.bda)) {
            s_device.transport = ESP_HID_TRANSPORT_BT;
            s_found = true;
            esp_bt_gap_cancel_discovery();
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
        ESP_LOGI(TAG, "Classic pairing %s (status %d)",
                 param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS ? "succeeded" : "failed",
                 param->auth_cmpl.stat);
        break;
    default:
        break;
    }
}

static void ble_gap_cb(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT:
        xSemaphoreGive(s_scan_event);
        break;
    case ESP_GAP_BLE_SCAN_START_COMPLETE_EVT:
        if (param->scan_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
            ESP_LOGW(TAG, "BLE scan failed to start (status %d)", param->scan_start_cmpl.status);
            xSemaphoreGive(s_scan_event);
        }
        break;
    case ESP_GAP_BLE_SCAN_RESULT_EVT:
        if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_CMPL_EVT) {
            xSemaphoreGive(s_scan_event);
        } else if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT &&
                   is_new_match(param->scan_rst.bda)) {
            s_device.transport = ESP_HID_TRANSPORT_BLE;
            s_device.ble_addr_type = param->scan_rst.ble_addr_type;
            s_found = true;
            esp_ble_gap_stop_scanning();
        }
        break;
    case ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT:
        xSemaphoreGive(s_scan_event);
        break;
    case ESP_GAP_BLE_SEC_REQ_EVT:
        esp_ble_gap_security_rsp(param->ble_security.ble_req.bd_addr, true);
        break;
    case ESP_GAP_BLE_AUTH_CMPL_EVT:
        if (param->ble_security.auth_cmpl.success) {
            ESP_LOGI(TAG, "BLE pairing succeeded");
        } else {
            ESP_LOGW(TAG, "BLE pairing failed (reason 0x%x)", param->ble_security.auth_cmpl.fail_reason);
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

    esp_ble_auth_req_t auth_req = ESP_LE_AUTH_REQ_SC_BOND;
    esp_ble_io_cap_t ble_iocap = ESP_IO_CAP_NONE;
    uint8_t keys = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    uint8_t key_size = 16;
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth_req, sizeof(auth_req)));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &ble_iocap, sizeof(ble_iocap)));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &keys, sizeof(keys)));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &keys, sizeof(keys)));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_MAX_KEY_SIZE, &key_size, sizeof(key_size)));
}

void bluetooth_init(void)
{
    s_scan_event = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(s_scan_event ? ESP_OK : ESP_ERR_NO_MEM);

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BTDM));

    esp_bluedroid_config_t bluedroid_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bluedroid_init_with_cfg(&bluedroid_cfg));
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_gap_register_callback(classic_gap_cb));
    ESP_ERROR_CHECK(esp_ble_gap_register_callback(ble_gap_cb));
    configure_pairing();
}

void bluetooth_allow_connections(void)
{
    ESP_ERROR_CHECK(esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_NON_DISCOVERABLE));
}

/* Waits for the next scan event from a GAP callback. */
static bool wait_scan_event(void)
{
    return xSemaphoreTake(s_scan_event, SCAN_TIMEOUT) == pdTRUE;
}

static void scan_classic(void)
{
    xSemaphoreTake(s_scan_event, 0);  /* drop any stale event */
    esp_err_t err = esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, CLASSIC_INQUIRY_LEN, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Classic inquiry failed: %s", esp_err_to_name(err));
        return;
    }
    wait_scan_event();
}

static void scan_ble(void)
{
    xSemaphoreTake(s_scan_event, 0);
    esp_err_t err = esp_ble_gap_set_scan_params(&s_ble_scan_params);
    if (err == ESP_OK && wait_scan_event()) {
        err = esp_ble_gap_start_scanning(BLE_SCAN_SECONDS);
        if (err == ESP_OK) {
            wait_scan_event();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "BLE scan failed: %s", esp_err_to_name(err));
    }
}

bool bluetooth_find(const esp_bd_addr_t address, bluetooth_device_t *found)
{
    memcpy(s_target, address, sizeof(s_target));
    s_found = false;

    scan_classic();
    if (!s_found) {
        scan_ble();
    }

    if (s_found) {
        *found = s_device;
    }
    return s_found;
}
