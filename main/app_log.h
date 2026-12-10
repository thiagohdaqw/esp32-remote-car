#pragma once

/*
 * ESP-IDF logging for this app. Include before any other header: the level of
 * a file is fixed by the first inclusion of esp_log.h. Debug mode turns on the
 * app's ESP_LOGD messages without enabling those of ESP-IDF itself.
 */
#include "sdkconfig.h"
#ifdef CONFIG_APP_DEBUG
#define LOG_LOCAL_LEVEL ESP_LOG_DEBUG
#endif
#include "esp_log.h"

#ifdef CONFIG_APP_DEBUG
#define APP_DEBUG 1
#else
#define APP_DEBUG 0
#endif
