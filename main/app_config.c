#include "app_config.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>
#include <stdlib.h>

#define NVS_NAMESPACE   "cutty_sark"
#define KEY_CONFIG_BLOB "config"

#define CONFIG_VERSION_CURRENT  2

static const char *TAG = "app_config";

void app_config_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(app_config_t));
    strncpy(cfg->rss_url, "https://feeds.bbcsoundsrss.media/ShippingForecast.rss",
            CONFIG_RSS_URL_MAX_LEN - 1);
    cfg->rss_interval_hours = 3;
    cfg->wifi_ssid[0] = '\0';
    cfg->wifi_password[0] = '\0';
    strncpy(cfg->hostname, "cs", CONFIG_HOSTNAME_MAX_LEN - 1);
    strncpy(cfg->timezone, "CET-1CEST,M3.5.0/2,M10.5.0/3", CONFIG_TIMEZONE_MAX_LEN - 1);
    cfg->oled_brightness = 96;
    cfg->ntp_enabled = true;
    cfg->config_version = CONFIG_VERSION_CURRENT;
}

bool app_config_validate(const app_config_t *cfg)
{
    if (cfg->config_version != CONFIG_VERSION_CURRENT) return false;
    if (cfg->rss_interval_hours < 1 || cfg->rss_interval_hours > 168) return false;
    if (cfg->oled_brightness > 255) return false;
    if (cfg->rss_url[0] == '\0') return false;

    /* Validate RSS URL starts with https:// */
    if (strncmp(cfg->rss_url, "https://", 8) != 0) return false;
    if (strlen(cfg->rss_url) > CONFIG_RSS_URL_MAX_LEN - 1) return false;

    /* Validate Wi-Fi password length if set */
    size_t pass_len = strlen(cfg->wifi_password);
    if (pass_len > 0 && (pass_len < 8 || pass_len > 63)) return false;

    /* Validate timezone is one of the supported values */
    const char *valid_tz[] = {
        "CET-1CEST,M3.5.0/2,M10.5.0/3",
        "UTC0",
        "GMT0BST,M3.5.0/1,M10.5.0/2",
    };
    bool tz_ok = false;
    for (int i = 0; i < 3; i++) {
        if (strcmp(cfg->timezone, valid_tz[i]) == 0) {
            tz_ok = true;
            break;
        }
    }
    if (!tz_ok) return false;

    /* Ensure strings are null-terminated */
    if (!memchr(cfg->wifi_ssid, 0, sizeof(cfg->wifi_ssid))) return false;
    if (!memchr(cfg->wifi_password, 0, sizeof(cfg->wifi_password))) return false;
    if (!memchr(cfg->rss_url, 0, sizeof(cfg->rss_url))) return false;
    if (!memchr(cfg->hostname, 0, sizeof(cfg->hostname))) return false;
    if (!memchr(cfg->timezone, 0, sizeof(cfg->timezone))) return false;

    return true;
}

esp_err_t app_config_load(app_config_t *cfg)
{
    esp_err_t err;
    nvs_handle_t handle;

    err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        app_config_defaults(cfg);
        return ESP_OK;
    }

    size_t sz = sizeof(app_config_t);
    err = nvs_get_blob(handle, KEY_CONFIG_BLOB, cfg, &sz);
    nvs_close(handle);

    if (err != ESP_OK || sz != sizeof(app_config_t) || !app_config_validate(cfg)) {
        app_config_defaults(cfg);
        return app_config_save(cfg);
    }

    return ESP_OK;
}

esp_err_t app_config_save(const app_config_t *cfg)
{
    if (!app_config_validate(cfg)) return ESP_ERR_INVALID_ARG;

    esp_err_t err;
    nvs_handle_t handle;

    err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    err = nvs_set_blob(handle, KEY_CONFIG_BLOB, cfg, sizeof(app_config_t));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}
