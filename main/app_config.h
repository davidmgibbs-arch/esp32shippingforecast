#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/*
 * app_config.h — Persistent configuration stored in NVS
 */

#define CONFIG_RSS_URL_MAX_LEN          256
#define CONFIG_WIFI_SSID_MAX_LEN        32
#define CONFIG_WIFI_PASSWORD_MAX_LEN    64
#define CONFIG_HOSTNAME_MAX_LEN         32
#define CONFIG_TIMEZONE_MAX_LEN         64

typedef struct {
    char rss_url[CONFIG_RSS_URL_MAX_LEN];
    uint32_t rss_interval_hours;        /* default 3 */
    char wifi_ssid[CONFIG_WIFI_SSID_MAX_LEN];
    char wifi_password[CONFIG_WIFI_PASSWORD_MAX_LEN];
    char hostname[CONFIG_HOSTNAME_MAX_LEN];
    char timezone[CONFIG_TIMEZONE_MAX_LEN];  /* e.g. "CET-1CEST,M3.5.0,M10.5.0/3" */
    uint8_t oled_brightness;            /* 0-255, default 128 */
    bool ntp_enabled;
    uint16_t config_version;
} app_config_t;

/* Load config from NVS. Returns ESP_OK on success. */
 esp_err_t app_config_load(app_config_t *cfg);

/* Save config to NVS. */
 esp_err_t app_config_save(const app_config_t *cfg);

/* Fill cfg with factory defaults. */
void app_config_defaults(app_config_t *cfg);

/* Validate a config struct. Returns true if valid. */
bool app_config_validate(const app_config_t *cfg);
