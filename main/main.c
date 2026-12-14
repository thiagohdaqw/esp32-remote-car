#include "app_log.h"
#include "nvs_flash.h"
#include "bluetooth.h"
#include "car.h"
#include "controller.h"

/* ESP_LOGD is also filtered at run time, per tag */
static void enable_debug_logs(void)
{
    static const char *const TAGS[] = {"bluetooth", "controller", "hid_link", "input", "phone_link", "rumble"};

    for (size_t i = 0; i < sizeof(TAGS) / sizeof(TAGS[0]); i++) {
        esp_log_level_set(TAGS[i], ESP_LOG_DEBUG);
    }
}

void app_main(void)
{
    if (APP_DEBUG) {
        enable_debug_logs();
    }

    car_start();  /* first, so the motors are in a known state */

    /* NVS stores the radio calibration data and the pairing keys */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    bluetooth_init();
    controller_start();
}
