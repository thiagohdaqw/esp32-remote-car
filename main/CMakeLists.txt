idf_component_register(SRCS "main.c" "bluetooth.c" "controller.c" "hid_link.c" "rumble.c" "input.c" "power.c" "gamepad.c" "car.c" "drive.c" "steering.c" "phone_link.c"
                       PRIV_REQUIRES bt nvs_flash esp_hid esp_event esp_rom
                                     esp_driver_ledc esp_driver_gpio
                       INCLUDE_DIRS ".")
