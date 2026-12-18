#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "esp_task_wdt.h"

#include "app_config.h"
#include "app_state.h"
#include "button.h"
#include "oled.h"
#include "qr_display.h"
#include "audio_player.h"
#include "sd_storage.h"
#include "recording_manager.h"
#include "download_manager.h"
#include "wifi_manager.h"
#include "time_manager.h"
#include "web_server.h"
#include "diagnostics.h"
#include "event_log.h"

static const char *TAG = "cutty_sark";

/* Button poll task — runs every 10ms */
static void button_poll_task(void *arg)
{
    while (1) {
        button_poll();
        qr_display_update();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/* OLED clock update task — once per minute */
static void oled_clock_task(void *arg)
{
    char hhmm[8];
    while (1) {
        if (!oled_qr_active()) {
            time_manager_get_hhmm(hhmm, sizeof(hhmm));
            oled_draw_clock(hhmm);

            /* Update status icon based on state */
            app_state_t state = app_state_get();
            oled_icon_t icon = OLED_ICON_NONE;
            switch (state) {
                case APP_STATE_PLAYING:
                case APP_STATE_PREPARE_PLAYBACK:
                case APP_STATE_BACKUP_PLAYBACK:
                    icon = OLED_ICON_PLAY;
                    break;
                case APP_STATE_DOWNLOAD:
                    icon = OLED_ICON_DOWNLOAD;
                    break;
                case APP_STATE_RSS_CHECK:
                    icon = OLED_ICON_REFRESH;
                    break;
                case APP_STATE_ERROR:
                    icon = OLED_ICON_ERROR;
                    break;
                case APP_STATE_WIFI_SETUP:
                    icon = OLED_ICON_WIFI;
                    break;
                default:
                    icon = OLED_ICON_NONE;
                    break;
            }
            oled_draw_icon(icon);
        }
        vTaskDelay(pdMS_TO_TICKS(60000));  /* once per minute */
    }
}

/* Button gesture callback → post event to state machine */
static void button_gesture_handler(button_gesture_t gesture)
{
    app_event_t ev = APP_EVENT_NONE;
    app_state_t state = app_state_get();

    bool playing = app_state_playback_active();

    switch (gesture) {
        case BUTTON_GESTURE_SHORT:
            ev = playing ? APP_EVENT_BUTTON_STOP : APP_EVENT_BUTTON_SHORT;
            break;
        case BUTTON_GESTURE_MEDIUM:
            ev = APP_EVENT_BUTTON_MEDIUM;
            break;
        case BUTTON_GESTURE_LONG:
            ev = APP_EVENT_BUTTON_LONG;
            break;
        case BUTTON_GESTURE_XLONG:
            ev = APP_EVENT_BUTTON_XLONG;
            break;
        default:
            return;
    }

    ESP_LOGI(TAG, "Button gesture %d → event %d", gesture, ev);
    app_state_post(ev);
}

/* Player event callback */
static void player_event_handler(player_state_t new_state, void *user_data)
{
    switch (new_state) {
        case PLAYER_STATE_PLAYING:
            /* Enter exclusive playback mode: disable Wi-Fi, queue logs */
            ESP_LOGI(TAG, "Playback started — disabling Wi-Fi");
            wifi_manager_disable();
            web_server_stop();
            event_log_set_playback_mode(true);
            app_state_post(APP_EVENT_NONE);  /* state already transitioned */
            break;
        case PLAYER_STATE_IDLE:
            /* Playback ended — restore services */
            ESP_LOGI(TAG, "Playback ended — restoring services");
            event_log_set_playback_mode(false);
            wifi_manager_enable();
            web_server_start();
            app_state_post(APP_EVENT_PLAYBACK_COMPLETE);
            break;
        case PLAYER_STATE_ERROR:
            ESP_LOGE(TAG, "Playback error");
            event_log_set_playback_mode(false);
            wifi_manager_enable();
            web_server_start();
            app_state_post(APP_EVENT_PLAYBACK_ERROR);
            break;
        default:
            break;
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== Cutty Sark boot ===");
    ESP_LOGI(TAG, "Chip: %s", diagnostics_get_chip_model());

    /* Step 1: NVS */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    /* Step 2: Load config */
    static app_config_t config;
    app_config_load(&config);
    ESP_LOGI(TAG, "Config loaded: RSS=%s, interval=%lu h",
             config.rss_url, (unsigned long)config.rss_interval_hours);

    /* Step 3: Diagnostics */
    diagnostics_init();

    /* Step 4: Event log */
    event_log_init();
    event_log_write(LOG_LEVEL_INFO, TAG, "Boot sequence started");

    /* Step 5: State machine */
    ESP_ERROR_CHECK(app_state_init());

    /* Step 6: OLED */
    ESP_ERROR_CHECK(oled_init());
    oled_set_brightness(config.oled_brightness);
    oled_draw_clock("--:--");

    /* Step 7: Button */
    ESP_ERROR_CHECK(button_init());
    button_set_callback(button_gesture_handler);

    /* Step 8: SD card */
    err = sd_storage_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed — continuing without SD");
        event_log_write(LOG_LEVEL_ERROR, TAG, "SD mount failed");
        oled_draw_icon(OLED_ICON_ERROR);
    } else {
        event_log_write(LOG_LEVEL_INFO, TAG, "SD card mounted");
    }

    /* Step 9: Recording manager (recovers incomplete transactions) */
    if (sd_storage_is_mounted()) {
        ESP_ERROR_CHECK(recording_manager_init());
        if (recording_manager_has_current()) {
            event_log_write(LOG_LEVEL_INFO, TAG, "Current recording found");
        } else {
            event_log_write(LOG_LEVEL_WARN, TAG, "No current recording");
        }
    }

    /* Step 10: Audio player */
    ESP_ERROR_CHECK(player_init());
    player_set_event_callback(player_event_handler, NULL);

    /* Step 11: Download manager */
    ESP_ERROR_CHECK(download_manager_init());

    /* Step 12: Time manager */
    ESP_ERROR_CHECK(time_manager_init(config.timezone));

    /* Step 13: Wi-Fi */
    ESP_ERROR_CHECK(wifi_manager_init());

    /* Step 14: Web server */
    ESP_ERROR_CHECK(web_server_start());

    /* Step 15: Start background tasks */
    xTaskCreate(button_poll_task, "btn_poll", 2048, NULL, 10, NULL);
    xTaskCreate(oled_clock_task, "oled_clock", 2048, NULL, 5, NULL);

    /* Step 16: Connect Wi-Fi if credentials exist */
    if (config.wifi_ssid[0] != '\0') {
        event_log_write(LOG_LEVEL_INFO, TAG, "Connecting to Wi-Fi: %s", config.wifi_ssid);
        wifi_manager_connect(config.wifi_ssid, config.wifi_password);
    } else {
        ESP_LOGW(TAG, "No Wi-Fi credentials — starting setup AP");
        wifi_manager_start_setup_ap();
        app_state_transition(APP_STATE_WIFI_SETUP);
    }

    /* Step 17: Start SNTP (if Wi-Fi connects) */
    if (config.ntp_enabled) {
        time_manager_start_sntp();
    }

    /* Step 18: Start mDNS */
    wifi_manager_start_mdns(config.hostname);

    /* Step 19: Transition to IDLE (or stay in WIFI_SETUP) */
    if (config.wifi_ssid[0] != '\0') {
        app_state_transition(APP_STATE_IDLE);
    }

    event_log_write(LOG_LEVEL_INFO, TAG, "Boot sequence complete");
    ESP_LOGI(TAG, "=== Cutty Sark ready ===");

    /* Step 20: Run state machine event loop (blocking) */
    app_state_run();
}
