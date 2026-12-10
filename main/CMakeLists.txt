idf_component_register(SRCS "main.c" "bluetooth.c" "controller.c" "gamepad.c" "car.c" "drive.c" "steering.c"
                       PRIV_REQUIRES bt nvs_flash esp_hid esp_event
                                     esp_driver_ledc esp_driver_gpio
                       INCLUDE_DIRS ".")
