#include "audio_player.h"
#include "audio_output.h"
#include "audio_decoder.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>

static const char *TAG = "audio_player";

#define PLAYER_TASK_STACK   8192
#define PLAYER_TASK_PRIORITY 20
#define PCM_CHUNK_SAMPLES   2048

static player_state_t s_state = PLAYER_STATE_IDLE;
static TaskHandle_t s_player_task = NULL;
static QueueHandle_t s_control_queue = NULL;
static player_event_cb_t s_event_cb = NULL;
static void *s_event_user_data = NULL;
static bool s_play_backup = false;

typedef enum {
    CTRL_PLAY_CURRENT,
    CTRL_PLAY_BACKUP,
    CTRL_STOP,
} player_ctrl_t;

/* PCM callback from decoder → I2S output */
static void pcm_output_cb(const int16_t *pcm, size_t num_samples,
                          int channels, void *user_data)
{
    if (s_state != PLAYER_STATE_PLAYING) return;

    size_t num_bytes = num_samples * channels * sizeof(int16_t);
    esp_err_t err = audio_output_write((const uint8_t *)pcm, num_bytes, 100);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "I2S write failed: %s", esp_err_to_name(err));
    }
}

static void set_state(player_state_t new_state)
{
    s_state = new_state;
    if (s_event_cb) {
        s_event_cb(new_state, s_event_user_data);
    }
}

static void player_task(void *arg)
{
    player_ctrl_t ctrl;
    const char *path;

    while (1) {
        if (xQueueReceive(s_control_queue, &ctrl, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if (ctrl == CTRL_STOP) {
            if (s_state == PLAYER_STATE_PLAYING || s_state == PLAYER_STATE_PREPARING) {
                decoder_stop();
                audio_output_stop();
                set_state(PLAYER_STATE_IDLE);
                ESP_LOGI(TAG, "Playback stopped by user");
            }
            continue;
        }

        path = (ctrl == CTRL_PLAY_BACKUP) ? "/audio/backup.m4a" : "/audio/current.m4a";
        s_play_backup = (ctrl == CTRL_PLAY_BACKUP);

        ESP_LOGI(TAG, "Preparing playback: %s", path);
        set_state(PLAYER_STATE_PREPARING);

        /* Step 1: Disable Wi-Fi and network services (handled by app_state) */
        /* Step 2: Open decoder */
        esp_err_t err = decoder_open(path);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Decoder open failed: %s", decoder_get_error());
            set_state(PLAYER_STATE_ERROR);
            continue;
        }

        /* Step 3: Configure I2S output */
        decoder_info_t info;
        decoder_get_info(&info);

        audio_output_config_t out_cfg = {
            .sample_rate = info.sample_rate,
            .channels = info.channels,
            .bits_per_sample = 16,
        };
        err = audio_output_init(&out_cfg);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2S init failed");
            decoder_close();
            set_state(PLAYER_STATE_ERROR);
            continue;
        }

        err = audio_output_start();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2S start failed");
            audio_output_deinit();
            decoder_close();
            set_state(PLAYER_STATE_ERROR);
            continue;
        }

        /* Step 4: Start decoding */
        err = decoder_start(pcm_output_cb, NULL);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Decoder start failed: %s", decoder_get_error());
            audio_output_stop();
            audio_output_deinit();
            decoder_close();
            set_state(PLAYER_STATE_ERROR);
            continue;
        }

        set_state(PLAYER_STATE_PLAYING);
        ESP_LOGI(TAG, "Playback started: %s", path);

        /* Step 5: Decode loop — pull chunks and feed I2S
         * In a full implementation, the decoder runs in its own task
         * or this loop calls decoder_decode_chunk() repeatedly. */
        static int16_t pcm_buf[PCM_CHUNK_SAMPLES * 2];  /* stereo */

        while (s_state == PLAYER_STATE_PLAYING) {
            int samples = decoder_decode_chunk(pcm_buf, PCM_CHUNK_SAMPLES * 2);
            if (samples < 0) {
                ESP_LOGE(TAG, "Decode error: %s", decoder_get_error());
                break;
            }
            if (samples == 0) {
                /* EOF */
                ESP_LOGI(TAG, "Playback complete");
                break;
            }
            /* PCM already fed via callback in push mode;
             * in pull mode we'd write here: */
            audio_output_write((uint8_t *)pcm_buf, samples * sizeof(int16_t), 100);
        }

        /* Cleanup */
        decoder_stop();
        decoder_close();
        audio_output_stop();
        audio_output_deinit();

        if (s_state == PLAYER_STATE_PLAYING) {
            set_state(PLAYER_STATE_IDLE);
        }
    }
}

esp_err_t player_init(void)
{
    s_control_queue = xQueueCreate(4, sizeof(player_ctrl_t));
    if (s_control_queue == NULL) return ESP_ERR_NO_MEM;

    BaseType_t created = xTaskCreate(player_task, "audio_player",
                                      PLAYER_TASK_STACK, NULL,
                                      PLAYER_TASK_PRIORITY, &s_player_task);
    if (created != pdPASS) return ESP_ERR_NO_MEM;

    ESP_LOGI(TAG, "Audio player initialised");
    return ESP_OK;
}

esp_err_t player_play_current(void)
{
    if (s_state == PLAYER_STATE_PLAYING || s_state == PLAYER_STATE_PREPARING) {
        return ESP_ERR_INVALID_STATE;
    }
    player_ctrl_t ctrl = CTRL_PLAY_CURRENT;
    if (xQueueSend(s_control_queue, &ctrl, 0) != pdTRUE) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

esp_err_t player_play_backup(void)
{
    if (s_state == PLAYER_STATE_PLAYING || s_state == PLAYER_STATE_PREPARING) {
        return ESP_ERR_INVALID_STATE;
    }
    player_ctrl_t ctrl = CTRL_PLAY_BACKUP;
    if (xQueueSend(s_control_queue, &ctrl, 0) != pdTRUE) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

void player_stop(void)
{
    player_ctrl_t ctrl = CTRL_STOP;
    xQueueSend(s_control_queue, &ctrl, 0);
}

player_state_t player_get_state(void)
{
    return s_state;
}

bool player_is_playing(void)
{
    return (s_state == PLAYER_STATE_PLAYING || s_state == PLAYER_STATE_PREPARING);
}

void player_set_event_callback(player_event_cb_t cb, void *user_data)
{
    s_event_cb = cb;
    s_event_user_data = user_data;
}

void player_deinit(void)
{
    if (s_player_task) {
        vTaskDelete(s_player_task);
        s_player_task = NULL;
    }
    if (s_control_queue) {
        vQueueDelete(s_control_queue);
        s_control_queue = NULL;
    }
}
