idf_component_register(SRCS "main.c" "bluetooth.c" "controller.c" "gamepad.c"
                       PRIV_REQUIRES bt nvs_flash esp_hid esp_event
                       INCLUDE_DIRS ".")
