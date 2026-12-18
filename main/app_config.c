#include "app_config.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>
#include <stdlib.h>

#define NVS_NAMESPACE   "cutty_sark"
#define KEY_RSS_URL     "rss_url"
#define KEY_RSS_INTERVAL "rss_int"
#define KEY_WIFI_SSID   "wifi_ssid"
#define KEY_WIFI_PASS   "wifi_pass"
#define KEY_HOSTNAME    "hostname"
#define KEY_TIMEZONE    "timezone"
#define KEY_OLED_BRIGHT "oled_bright"
#define KEY_NTP_ENABLED "ntp_en"
#define KEY_VERSION     "cfg_ver"

#define CONFIG_VERSION_CURRENT  1

static const char *TAG = "app_config";

void app_config_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(app_config_t));
    strncpy(cfg->rss_url, "https://feeds.bbcsoundsrss.media/ShippingForecast.rss",
            CONFIG_RSS_URL_MAX_LEN - 1);
    cfg->rss_interval_hours = 3;
    cfg->wifi_ssid[0] = '\0';
    cfg->wifi_password[0] = '\0';
    strncpy(cfg->hostname, "cuttysark", CONFIG_HOSTNAME_MAX_LEN - 1);
    strncpy(cfg->timezone, "CET-1CEST,M3.5.0,M10.5.0/3", CONFIG_TIMEZONE_MAX_LEN - 1);
    cfg->oled_brightness = 128;
    cfg->ntp_enabled = true;
    cfg->config_version = CONFIG_VERSION_CURRENT;
}

bool app_config_validate(const app_config_t *cfg)
{
    if (cfg->config_version != CONFIG_VERSION_CURRENT) return false;
    if (cfg->rss_interval_hours == 0 || cfg->rss_interval_hours > 168) return false;
    if (cfg->oled_brightness > 255) return false;
    if (cfg->rss_url[0] == '\0') return false;
    return true;
}

esp_err_t app_config_load(app_config_t *cfg)
{
    esp_err_t err;
    nvs_handle_t handle;

    err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        app_config_defaults(cfg);
        return app_config_save(cfg);
    }
    if (err != ESP_OK) return err;

    size_t sz;
    uint32_t u32;
    uint8_t u8;

    sz = CONFIG_RSS_URL_MAX_LEN;
    err = nvs_get_str(handle, KEY_RSS_URL, cfg->rss_url, &sz);
    if (err != ESP_OK) { nvs_close(handle); app_config_defaults(cfg); return ESP_OK; }

    err = nvs_get_u32(handle, KEY_RSS_INTERVAL, &u32);
    cfg->rss_interval_hours = (err == ESP_OK) ? u32 : 3;

    sz = CONFIG_WIFI_SSID_MAX_LEN;
    err = nvs_get_str(handle, KEY_WIFI_SSID, cfg->wifi_ssid, &sz);
    if (err != ESP_OK) cfg->wifi_ssid[0] = '\0';

    sz = CONFIG_WIFI_PASSWORD_MAX_LEN;
    err = nvs_get_str(handle, KEY_WIFI_PASS, cfg->wifi_password, &sz);
    if (err != ESP_OK) cfg->wifi_password[0] = '\0';

    sz = CONFIG_HOSTNAME_MAX_LEN;
    err = nvs_get_str(handle, KEY_HOSTNAME, cfg->hostname, &sz);
    if (err != ESP_OK) strncpy(cfg->hostname, "cuttysark", CONFIG_HOSTNAME_MAX_LEN - 1);

    sz = CONFIG_TIMEZONE_MAX_LEN;
    err = nvs_get_str(handle, KEY_TIMEZONE, cfg->timezone, &sz);
    if (err != ESP_OK) strncpy(cfg->timezone, "CET-1CEST,M3.5.0,M10.5.0/3", CONFIG_TIMEZONE_MAX_LEN - 1);

    err = nvs_get_u8(handle, KEY_OLED_BRIGHT, &u8);
    cfg->oled_brightness = (err == ESP_OK) ? u8 : 128;

    err = nvs_get_u8(handle, KEY_NTP_ENABLED, &u8);
    cfg->ntp_enabled = (err == ESP_OK) ? (u8 != 0) : true;

    uint16_t ver = 0;
    err = nvs_get_u16(handle, KEY_VERSION, &ver);
    cfg->config_version = (err == ESP_OK) ? ver : 0;

    nvs_close(handle);

    if (!app_config_validate(cfg)) {
        app_config_defaults(cfg);
    }
    return ESP_OK;
}

esp_err_t app_config_save(const app_config_t *cfg)
{
    esp_err_t err;
    nvs_handle_t handle;

    err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    nvs_set_str(handle, KEY_RSS_URL, cfg->rss_url);
    nvs_set_u32(handle, KEY_RSS_INTERVAL, cfg->rss_interval_hours);
    nvs_set_str(handle, KEY_WIFI_SSID, cfg->wifi_ssid);
    nvs_set_str(handle, KEY_WIFI_PASS, cfg->wifi_password);
    nvs_set_str(handle, KEY_HOSTNAME, cfg->hostname);
    nvs_set_str(handle, KEY_TIMEZONE, cfg->timezone);
    nvs_set_u8(handle, KEY_OLED_BRIGHT, cfg->oled_brightness);
    nvs_set_u8(handle, KEY_NTP_ENABLED, cfg->ntp_enabled ? 1 : 0);
    nvs_set_u16(handle, KEY_VERSION, cfg->config_version);

    err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}
