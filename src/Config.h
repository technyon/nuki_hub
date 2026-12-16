#pragma once

#include "sdkconfig.h"

#define NUKI_HUB_VERSION "10.02"
#define NUKI_HUB_VERSION_INT (uint32_t)1002
#define NUKI_HUB_BUILD "unknownbuildnr"
#define NUKI_HUB_DATE "2026-11-03"

#define GITHUB_LATEST_RELEASE_URL (char*)"https://github.com/technyon/nuki_hub/releases/latest"
#define GITHUB_OTA_MANIFEST_URL (char*)"https://raw.githubusercontent.com/technyon/nuki_hub/binary/ota/manifest.json"

#if defined(NUKI_TARGET_P4_C5)
#if defined(CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
#define NUKI_HUB_HW (char*)"ESP32-P4 (C5)"
#else
#define NUKI_HUB_HW (char*)"ESP32-P4 v3 (C5)"
#endif
#define BOOT_BUTTON_GPIO (gpio_num_t)35
#elif defined(CONFIG_IDF_TARGET_ESP32P4)
#if defined(CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
#define NUKI_HUB_HW (char*)"ESP32-P4 (C6)"
#else
#define NUKI_HUB_HW (char*)"ESP32-P4 v3 (C6)"
#endif
#define BOOT_BUTTON_GPIO (gpio_num_t)35
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#define NUKI_HUB_HW (char*)"ESP32-C3"
#define BOOT_BUTTON_GPIO (gpio_num_t)9
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
#if defined(CONFIG_SPIRAM_MODE_OCT)
#define NUKI_HUB_HW (char*)"ESP32-S3 (Octal PSRAM)"
#define BOOT_BUTTON_GPIO (gpio_num_t)0
#elif defined(CONFIG_SPIRAM)
#define NUKI_HUB_HW (char*)"ESP32-S3"
#define BOOT_BUTTON_GPIO (gpio_num_t)0
#else
#define NUKI_HUB_HW (char*)"ESP32-S3 (No PSRAM)"
#define BOOT_BUTTON_GPIO (gpio_num_t)0
#endif
#elif defined(CONFIG_IDF_TARGET_ESP32S31)
#define NUKI_HUB_HW (char*)"ESP32-S31"
#define BOOT_BUTTON_GPIO (gpio_num_t)61
#elif defined(CONFIG_IDF_TARGET_ESP32C5)
#define NUKI_HUB_HW (char*)"ESP32-C5"
#define BOOT_BUTTON_GPIO (gpio_num_t)28
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
#define NUKI_HUB_HW (char*)"ESP32-C6"
#define BOOT_BUTTON_GPIO (gpio_num_t)9
#elif defined(CONFIG_IDF_TARGET_ESP32C61)
#define NUKI_HUB_HW (char*)"ESP32-C61"
#define BOOT_BUTTON_GPIO (gpio_num_t)9
#elif defined(CONFIG_IDF_TARGET_ESP32H2)
#define NUKI_HUB_HW (char*)"ESP32-H2"
#define BOOT_BUTTON_GPIO (gpio_num_t)9
#else
#if defined(CONFIG_FREERTOS_UNICORE)
#define NUKI_HUB_HW (char*)"ESP32-SOLO1"
#define BOOT_BUTTON_GPIO (gpio_num_t)0
#elif defined(NUKI_TARGET_GL_S10)
#define NUKI_HUB_HW (char*)"ESP32-GL-S10"
#define BOOT_BUTTON_GPIO (gpio_num_t)0
#elif defined(CONFIG_SPIRAM)
#define NUKI_HUB_HW (char*)"ESP32"
#define BOOT_BUTTON_GPIO (gpio_num_t)0
#else
#define NUKI_HUB_HW (char*)"ESP32 (No PSRAM)"
#define BOOT_BUTTON_GPIO (gpio_num_t)0
#endif
#endif

#ifndef NUKI_HUB_UPDATER
#define MQTT_QOS_LEVEL 1
#define GPIO_DEBOUNCE_TIME 200
#define CHAR_BUFFER_SIZE 4096
#define NUKI_TASK_SIZE 8192
#define MAX_AUTHLOG 5
#define MAX_KEYPAD 10
#define NUKI_COMMAND_QUEUE_SIZE 10
#define NUKI_COMMAND_MAX_LENGTH 512
#define MAX_TIMECONTROL 10
#define MAX_AUTH 10
#endif

#define NETWORK_TASK_SIZE 12288
#define HTTPD_TASK_SIZE 8192

#ifndef CHUNK_SIZE
#define CHUNK_SIZE 1400
#endif
