#include "time_manager.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <sys/time.h>

static const char *TAG = "time_manager";

static bool s_time_valid = false;
static char s_timezone[64] = "CET-1CEST,M3.5.0,M10.5.0/3";
static bool s_sntp_running = false;

static void sntp_sync_notifier(struct timeval *tv)
{
    ESP_LOGI(TAG, "SNTP time synchronized");
    s_time_valid = true;
}

esp_err_t time_manager_init(const char *timezone_str)
{
    if (timezone_str && timezone_str[0]) {
        strncpy(s_timezone, timezone_str, sizeof(s_timezone) - 1);
    }
    setenv("TZ", s_timezone, 1);
    tzset();

    ESP_LOGI(TAG, "Time manager init, TZ=%s", s_timezone);
    return ESP_OK;
}

esp_err_t time_manager_start_sntp(void)
{
    if (s_sntp_running) return ESP_OK;

    esp_sntp_config_t config = ESP_SNTP_DEFAULT_CONFIG();
    config.server_name = "pool.ntp.org";
    config.start = true;
    config.sync_cb = sntp_sync_notifier;

    esp_err_t err = esp_sntp_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SNTP init failed: %s", esp_err_to_name(err));
        return err;
    }

    s_sntp_running = true;
    ESP_LOGI(TAG, "SNTP started (pool.ntp.org)");
    return ESP_OK;
}

void time_manager_stop_sntp(void)
{
    if (s_sntp_running) {
        esp_sntp_stop();
        s_sntp_running = false;
        ESP_LOGI(TAG, "SNTP stopped");
    }
}

void time_manager_get_datetime(datetime_t *dt)
{
    time_t now;
    struct tm timeinfo;

    time(&now);
    localtime_r(&now, &timeinfo);

    dt->year = timeinfo.tm_year + 1900;
    dt->month = timeinfo.tm_mon + 1;
    dt->day = timeinfo.tm_mday;
    dt->hour = timeinfo.tm_hour;
    dt->minute = timeinfo.tm_min;
    dt->second = timeinfo.tm_sec;

    /* Consider time valid if year > 2024 (i.e. not default epoch) */
    dt->valid = s_time_valid && (dt->year > 2024);
}

void time_manager_get_hhmm(char *out, size_t out_size)
{
    datetime_t dt;
    time_manager_get_datetime(&dt);

    if (!dt.valid) {
        strncpy(out, "--:--", out_size - 1);
        out[out_size - 1] = '\0';
        return;
    }

    snprintf(out, out_size, "%02d:%02d", dt.hour, dt.minute);
}

bool time_manager_is_valid(void)
{
    datetime_t dt;
    time_manager_get_datetime(&dt);
    return dt.valid;
}

esp_err_t time_manager_set_timezone(const char *tz)
{
    if (!tz || !tz[0]) return ESP_ERR_INVALID_ARG;
    strncpy(s_timezone, tz, sizeof(s_timezone) - 1);
    setenv("TZ", s_timezone, 1);
    tzset();
    ESP_LOGI(TAG, "Timezone set to: %s", s_timezone);
    return ESP_OK;
}

esp_err_t time_manager_sync_now(void)
{
    if (!s_sntp_running) {
        esp_err_t err = time_manager_start_sntp();
        if (err != ESP_OK) return err;
    }
    /* Force resync */
    esp_sntp_restart();
    return ESP_OK;
}

void time_manager_deinit(void)
{
    time_manager_stop_sntp();
}
