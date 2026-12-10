#include "nvs_flash.h"
#include "bluetooth.h"
#include "car.h"
#include "controller.h"

void app_main(void)
{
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
