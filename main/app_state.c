#include "app_state.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "app_state";

/* Event queue for the state machine */
static QueueHandle_t s_event_queue = NULL;
static app_state_t s_current_state = APP_STATE_BOOT;
static SemaphoreHandle_t s_state_mutex = NULL;

/* Forward declarations for state handlers */
static void handle_boot(void);
static void handle_idle(app_event_t ev);
static void handle_playing(app_event_t ev);
static void handle_wifi_setup(app_event_t ev);
static void handle_qr_display(app_event_t ev);
static void handle_error(app_event_t ev);

app_state_t app_state_get(void)
{
    app_state_t s;
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    s = s_current_state;
    xSemaphoreGive(s_state_mutex);
    return s;
}

bool app_state_network_active(void)
{
    app_state_t s = app_state_get();
    return (s != APP_STATE_PLAYING && s != APP_STATE_PREPARE_PLAYBACK
            && s != APP_STATE_STOPPING && s != APP_STATE_BACKUP_PLAYBACK);
}

bool app_state_playback_active(void)
{
    app_state_t s = app_state_get();
    return (s == APP_STATE_PLAYING || s == APP_STATE_PREPARE_PLAYBACK
            || s == APP_STATE_BACKUP_PLAYBACK);
}

esp_err_t app_state_post(app_event_t ev)
{
    if (s_event_queue == NULL) return ESP_ERR_INVALID_STATE;
    if (xQueueSend(s_event_queue, &ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Event queue full, dropping event %d", ev);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t app_state_transition(app_state_t next)
{
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    ESP_LOGI(TAG, "State: %d → %d", s_current_state, next);
    s_current_state = next;
    xSemaphoreGive(s_state_mutex);
    return ESP_OK;
}

esp_err_t app_state_init(void)
{
    s_state_mutex = xSemaphoreCreateMutex();
    if (s_state_mutex == NULL) return ESP_ERR_NO_MEM;

    s_event_queue = xQueueCreate(16, sizeof(app_event_t));
    if (s_event_queue == NULL) return ESP_ERR_NO_MEM;

    s_current_state = APP_STATE_BOOT;
    return ESP_OK;
}

/* ---- State handlers ---- */

static void handle_boot(void)
{
    /* Boot sequence is driven by main.c during initialisation.
     * After init completes, main posts either WIFI_SETUP or IDLE. */
    ESP_LOGI(TAG, "BOOT state — awaiting init completion");
}

static void handle_idle(app_event_t ev)
{
    switch (ev) {
        case APP_EVENT_BUTTON_SHORT:
            app_state_transition(APP_STATE_PREPARE_PLAYBACK);
            break;
        case APP_EVENT_BUTTON_MEDIUM:
            app_state_transition(APP_STATE_QR_DISPLAY);
            break;
        case APP_EVENT_BUTTON_LONG:
            /* Manual RSS update */
            app_state_transition(APP_STATE_RSS_CHECK);
            break;
        case APP_EVENT_BUTTON_XLONG:
            app_state_transition(APP_STATE_WIFI_SETUP);
            break;
        case APP_EVENT_RSS_DUE:
            app_state_transition(APP_STATE_RSS_CHECK);
            break;
        case APP_EVENT_WEB_PLAY_REQUEST:
        case APP_EVENT_WEB_BACKUP_PLAY_REQUEST:
            app_state_transition(APP_STATE_PREPARE_PLAYBACK);
            break;
        case APP_EVENT_WEB_UPDATE_REQUEST:
            app_state_transition(APP_STATE_RSS_CHECK);
            break;
        default:
            break;
    }
}

static void handle_playing(app_event_t ev)
{
    switch (ev) {
        case APP_EVENT_BUTTON_STOP:
        case APP_EVENT_PLAYBACK_COMPLETE:
            app_state_transition(APP_STATE_STOPPING);
            break;
        case APP_EVENT_PLAYBACK_ERROR:
            app_state_transition(APP_STATE_ERROR);
            break;
        default:
            break;
    }
}

static void handle_wifi_setup(app_event_t ev)
{
    if (ev == APP_EVENT_WIFI_CONNECTED) {
        app_state_transition(APP_STATE_IDLE);
    }
}

static void handle_qr_display(app_event_t ev)
{
    if (ev == APP_EVENT_TIMEOUT || ev == APP_EVENT_BUTTON_SHORT) {
        app_state_transition(APP_STATE_IDLE);
    }
}

static void handle_error(app_event_t ev)
{
    if (ev == APP_EVENT_BUTTON_SHORT || ev == APP_EVENT_TIMEOUT) {
        app_state_transition(APP_STATE_IDLE);
    }
}

void app_state_run(void)
{
    app_event_t ev;

    while (1) {
        if (xQueueReceive(s_event_queue, &ev, portMAX_DELAY) == pdTRUE) {
            app_state_t state = app_state_get();

            switch (state) {
                case APP_STATE_BOOT:
                    handle_boot();
                    break;
                case APP_STATE_IDLE:
                    handle_idle(ev);
                    break;
                case APP_STATE_PLAYING:
                case APP_STATE_PREPARE_PLAYBACK:
                case APP_STATE_BACKUP_PLAYBACK:
                    handle_playing(ev);
                    break;
                case APP_STATE_WIFI_SETUP:
                    handle_wifi_setup(ev);
                    break;
                case APP_STATE_QR_DISPLAY:
                    handle_qr_display(ev);
                    break;
                case APP_STATE_ERROR:
                    handle_error(ev);
                    break;
                case APP_STATE_RSS_CHECK:
                case APP_STATE_DOWNLOAD:
                case APP_STATE_VALIDATE:
                case APP_STATE_PROMOTE:
                    /* Network states: handled by download manager task */
                    if (ev == APP_EVENT_BUTTON_SHORT || ev == APP_EVENT_BUTTON_STOP) {
                        /* Button can interrupt idle network work */
                        app_state_transition(APP_STATE_PREPARE_PLAYBACK);
                    }
                    break;
                case APP_STATE_STOPPING:
                case APP_STATE_RESTORE_SERVICES:
                    if (ev == APP_EVENT_PLAYBACK_COMPLETE || ev == APP_EVENT_TIMEOUT) {
                        app_state_transition(APP_STATE_IDLE);
                    }
                    break;
                default:
                    break;
            }
        }
    }
}
