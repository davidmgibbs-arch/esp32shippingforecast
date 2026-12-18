#include "download_manager.h"
#include "rss_client.h"
#include "recording_manager.h"
#include "sd_storage.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>

static const char *TAG = "download_manager";

#define DL_TASK_STACK       8192
#define DL_TASK_PRIORITY    5
#define MAX_RETRIES         3
#define MAX_REJECTED_IDS    16

static download_state_t s_state = DL_STATE_IDLE;
static TaskHandle_t s_dl_task = NULL;
static QueueHandle_t s_cmd_queue = NULL;
static char s_rss_url[RSS_URL_MAX_LEN] = {0};
static bool s_cancel_requested = false;

static char s_rejected_ids[MAX_REJECTED_IDS][RSS_EID_MAX_LEN];
static int s_rejected_count = 0;

static download_status_t s_status;

typedef enum {
    CMD_START,
    CMD_CANCEL,
} dl_cmd_t;

static void set_state(download_state_t new_state)
{
    s_state = new_state;
    s_status.state = new_state;
}

static void set_error(const char *msg)
{
    strncpy(s_status.error_msg, msg, sizeof(s_status.error_msg) - 1);
    set_state(DL_STATE_ERROR);
    ESP_LOGE(TAG, "Download error: %s", msg);
}

static void download_progress_cb(int received, int total, void *user_data)
{
    s_status.bytes_downloaded = received;
    s_status.total_bytes = total;
}

static void download_task(void *arg)
{
    dl_cmd_t cmd;

    while (1) {
        if (xQueueReceive(s_cmd_queue, &cmd, portMAX_DELAY) != pdTRUE) continue;

        if (cmd == CMD_CANCEL) {
            s_cancel_requested = true;
            continue;
        }

        if (cmd != CMD_START) continue;

        s_cancel_requested = false;
        memset(&s_status, 0, sizeof(s_status));
        strncpy(s_status.current_episode_id,
                recording_manager_has_current() ? "current" : "none",
                sizeof(s_status.current_episode_id) - 1);

        ESP_LOGI(TAG, "Starting download cycle for %s", s_rss_url);

        /* Step 1: Fetch RSS */
        set_state(DL_STATE_CHECKING_RSS);
        rss_item_t item;
        esp_err_t err = rss_client_fetch_latest(s_rss_url, &item, 15000);
        if (err != ESP_OK) {
            set_error("RSS fetch failed");
            continue;
        }

        strncpy(s_status.new_episode_id, item.episode_id, sizeof(s_status.new_episode_id) - 1);
        ESP_LOGI(TAG, "Latest episode: %s", item.episode_id);

        /* Check if already rejected */
        if (download_manager_was_rejected(item.episode_id)) {
            ESP_LOGW(TAG, "Episode %s was previously rejected, skipping", item.episode_id);
            set_state(DL_STATE_COMPLETE);
            continue;
        }

        /* Check if this is the same as current */
        recording_meta_t current_meta;
        if (recording_manager_get_current(&current_meta) == ESP_OK) {
            if (rss_client_episode_id_equal(current_meta.episode_id, item.episode_id)) {
                ESP_LOGI(TAG, "Already have latest episode");
                set_state(DL_STATE_COMPLETE);
                continue;
            }
        }

        /* Check free space */
        uint64_t free_bytes = recording_manager_free_space();
        if (item.enclosure_length > 0 && free_bytes < item.enclosure_length + 1024 * 1024) {
            set_error("Not enough SD space");
            continue;
        }

        /* Step 2: Download to incoming.m4a */
        set_state(DL_STATE_DOWNLOADING);
        bool downloaded = false;
        for (int attempt = 0; attempt < MAX_RETRIES && !downloaded; attempt++) {
            s_status.retry_count = attempt;
            ESP_LOGI(TAG, "Download attempt %d/%d", attempt + 1, MAX_RETRIES);

            err = rss_client_download(item.enclosure_url,
                                       recording_manager_incoming_path(),
                                       download_progress_cb, NULL, 120000);
            if (err == ESP_OK && !s_cancel_requested) {
                downloaded = true;
            } else if (s_cancel_requested) {
                ESP_LOGI(TAG, "Download cancelled");
                sd_storage_remove(recording_manager_incoming_path());
                set_state(DL_STATE_IDLE);
                break;
            } else {
                ESP_LOGW(TAG, "Download attempt %d failed", attempt + 1);
                vTaskDelay(pdMS_TO_TICKS(2000 * (attempt + 1)));  /* backoff */
            }
        }

        if (!downloaded) {
            if (!s_cancel_requested) set_error("Download failed after retries");
            continue;
        }

        /* Step 3: Validate */
        set_state(DL_STATE_VALIDATING);
        if (!rss_client_validate_m4a(recording_manager_incoming_path())) {
            ESP_LOGW(TAG, "Validation failed, rejecting episode %s", item.episode_id);
            download_manager_reject_episode(item.episode_id);
            sd_storage_remove(recording_manager_incoming_path());
            set_error("Downloaded file failed validation");
            continue;
        }

        /* Step 4: Promote */
        set_state(DL_STATE_PROMOTING);
        recording_meta_t new_meta = {
            .validated = true,
            .file_size = item.enclosure_length,
        };
        strncpy(new_meta.episode_id, item.episode_id, sizeof(new_meta.episode_id) - 1);
        strncpy(new_meta.title, item.title, sizeof(new_meta.title) - 1);
        strncpy(new_meta.pub_date, item.pub_date, sizeof(new_meta.pub_date) - 1);
        new_meta.duration_ms = 0;  /* would be parsed from M4A */

        err = recording_manager_promote(&new_meta);
        if (err != ESP_OK) {
            set_error("Promotion failed");
            continue;
        }

        set_state(DL_STATE_COMPLETE);
        ESP_LOGI(TAG, "Download cycle complete: %s", item.episode_id);
    }
}

esp_err_t download_manager_init(void)
{
    s_cmd_queue = xQueueCreate(4, sizeof(dl_cmd_t));
    if (!s_cmd_queue) return ESP_ERR_NO_MEM;

    BaseType_t created = xTaskCreate(download_task, "dl_manager",
                                      DL_TASK_STACK, NULL,
                                      DL_TASK_PRIORITY, &s_dl_task);
    if (created != pdPASS) return ESP_ERR_NO_MEM;

    set_state(DL_STATE_IDLE);
    ESP_LOGI(TAG, "Download manager initialised");
    return ESP_OK;
}

esp_err_t download_manager_start(const char *rss_url)
{
    if (s_state != DL_STATE_IDLE && s_state != DL_STATE_COMPLETE && s_state != DL_STATE_ERROR) {
        return ESP_ERR_INVALID_STATE;
    }

    strncpy(s_rss_url, rss_url, sizeof(s_rss_url) - 1);
    dl_cmd_t cmd = CMD_START;
    if (xQueueSend(s_cmd_queue, &cmd, 0) != pdTRUE) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

void download_manager_cancel(void)
{
    dl_cmd_t cmd = CMD_CANCEL;
    xQueueSend(s_cmd_queue, &cmd, 0);
}

void download_manager_get_status(download_status_t *status)
{
    memcpy(status, &s_status, sizeof(download_status_t));
}

bool download_manager_is_busy(void)
{
    return (s_state == DL_STATE_CHECKING_RSS || s_state == DL_STATE_DOWNLOADING
            || s_state == DL_STATE_VALIDATING || s_state == DL_STATE_PROMOTING);
}

void download_manager_reject_episode(const char *episode_id)
{
    if (s_rejected_count >= MAX_REJECTED_IDS) {
        /* Shift out oldest */
        memmove(s_rejected_ids[0], s_rejected_ids[1],
                (MAX_REJECTED_IDS - 1) * RSS_EID_MAX_LEN);
        s_rejected_count = MAX_REJECTED_IDS - 1;
    }
    strncpy(s_rejected_ids[s_rejected_count], episode_id, RSS_EID_MAX_LEN - 1);
    s_rejected_count++;
    ESP_LOGI(TAG, "Rejected episode ID: %s (%d total)", episode_id, s_rejected_count);
}

bool download_manager_was_rejected(const char *episode_id)
{
    for (int i = 0; i < s_rejected_count; i++) {
        if (strcmp(s_rejected_ids[i], episode_id) == 0) return true;
    }
    return false;
}

void download_manager_clear_rejected(void)
{
    s_rejected_count = 0;
    ESP_LOGI(TAG, "Rejected episode list cleared");
}
