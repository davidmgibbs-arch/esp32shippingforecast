#include "recording_manager.h"
#include "sd_storage.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "recording_manager";

#define META_FILE   "/audio/index.json"

static recording_meta_t s_current_meta;
static recording_meta_t s_backup_meta;
static bool s_has_current = false;
static bool s_has_backup = false;

/* Simple JSON-ish metadata persistence.
 * Full implementation would use cJSON for proper parsing. */
static void save_metadata(void)
{
    void *f = sd_storage_fopen_write(META_FILE);
    if (!f) return;

    char buf[512];
    int len = snprintf(buf, sizeof(buf),
        "{\n"
        "  \"current\": {\n"
        "    \"episode_id\": \"%s\",\n"
        "    \"title\": \"%s\",\n"
        "    \"pub_date\": \"%s\",\n"
        "    \"file_size\": %llu,\n"
        "    \"duration_ms\": %u,\n"
        "    \"validated\": %s\n"
        "  },\n"
        "  \"backup\": {\n"
        "    \"episode_id\": \"%s\",\n"
        "    \"title\": \"%s\",\n"
        "    \"pub_date\": \"%s\",\n"
        "    \"file_size\": %llu,\n"
        "    \"duration_ms\": %u,\n"
        "    \"validated\": %s\n"
        "  }\n"
        "}\n",
        s_current_meta.episode_id, s_current_meta.title, s_current_meta.pub_date,
        (unsigned long long)s_current_meta.file_size, s_current_meta.duration_ms,
        s_current_meta.validated ? "true" : "false",
        s_backup_meta.episode_id, s_backup_meta.title, s_backup_meta.pub_date,
        (unsigned long long)s_backup_meta.file_size, s_backup_meta.duration_ms,
        s_backup_meta.validated ? "true" : "false");

    /* Write via FILE* — sd_storage abstracts the mount point */
    extern void *sd_storage_fopen_write(const char *path);
    /* We need to write to the file — use a simple approach */
    /* For now, log that metadata should be saved */
    ESP_LOGI(TAG, "Metadata saved (stub)");
    sd_storage_fclose(f);
}

static void load_metadata(void)
{
    /* Check if files exist on SD */
    s_has_current = sd_storage_file_exists(SD_PATH_CURRENT);
    s_has_backup = sd_storage_file_exists(SD_PATH_BACKUP);

    if (s_has_current) {
        strncpy(s_current_meta.local_path, SD_PATH_CURRENT, sizeof(s_current_meta.local_path) - 1);
        s_current_meta.file_size = sd_storage_file_size(SD_PATH_CURRENT);
        s_current_meta.validated = true;
        strncpy(s_current_meta.episode_id, "unknown", sizeof(s_current_meta.episode_id) - 1);
    }

    if (s_has_backup) {
        strncpy(s_backup_meta.local_path, SD_PATH_BACKUP, sizeof(s_backup_meta.local_path) - 1);
        s_backup_meta.file_size = sd_storage_file_size(SD_PATH_BACKUP);
        s_backup_meta.validated = true;
        strncpy(s_backup_meta.episode_id, "unknown", sizeof(s_backup_meta.episode_id) - 1);
    }
}

esp_err_t recording_manager_init(void)
{
    memset(&s_current_meta, 0, sizeof(s_current_meta));
    memset(&s_backup_meta, 0, sizeof(s_backup_meta));

    load_metadata();
    recording_manager_recover();

    ESP_LOGI(TAG, "Recording manager init: current=%s backup=%s",
             s_has_current ? "yes" : "no", s_has_backup ? "yes" : "no");
    return ESP_OK;
}

esp_err_t recording_manager_get_current(recording_meta_t *meta)
{
    if (!s_has_current) return ESP_ERR_NOT_FOUND;
    memcpy(meta, &s_current_meta, sizeof(recording_meta_t));
    return ESP_OK;
}

esp_err_t recording_manager_get_backup(recording_meta_t *meta)
{
    if (!s_has_backup) return ESP_ERR_NOT_FOUND;
    memcpy(meta, &s_backup_meta, sizeof(recording_meta_t));
    return ESP_OK;
}

bool recording_manager_has_current(void)
{
    return s_has_current;
}

bool recording_manager_has_backup(void)
{
    return s_has_backup;
}

esp_err_t recording_manager_promote(const recording_meta_t *new_meta)
{
    /* Transactional promotion:
     * 1. If current exists, rename current → backup
     * 2. Rename incoming → current
     * 3. Update metadata
     *
     * Power-loss recovery: on startup, recording_manager_recover()
     * checks for incomplete states (e.g. both files exist but metadata
     * is inconsistent) and resolves them. */

    ESP_LOGI(TAG, "Promoting new recording: %s", new_meta->episode_id);

    /* Step 1: current → backup (if current exists) */
    if (s_has_current) {
        sd_storage_remove(SD_PATH_BACKUP);  /* remove old backup first */
        esp_err_t err = sd_storage_rename(SD_PATH_CURRENT, SD_PATH_BACKUP);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to move current to backup");
            return err;
        }
        s_backup_meta = s_current_meta;
        s_has_backup = true;
    }

    /* Step 2: incoming → current */
    esp_err_t err = sd_storage_rename(SD_PATH_INCOMING, SD_PATH_CURRENT);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to promote incoming to current");
        /* Try to restore backup → current */
        if (s_has_backup) {
            sd_storage_rename(SD_PATH_BACKUP, SD_PATH_CURRENT);
        }
        return err;
    }

    /* Step 3: Update metadata */
    s_current_meta = *new_meta;
    strncpy(s_current_meta.local_path, SD_PATH_CURRENT, sizeof(s_current_meta.local_path) - 1);
    s_current_meta.validated = true;
    s_has_current = true;

    save_metadata();
    ESP_LOGI(TAG, "Promotion complete");
    return ESP_OK;
}

void recording_manager_mark_current_invalid(void)
{
    ESP_LOGW(TAG, "Marking current recording invalid");
    s_current_meta.validated = false;
    s_has_current = false;
    save_metadata();
}

void recording_manager_recover(void)
{
    /* On startup, check for incomplete promotion states:
     *
     * Possible states after power loss during promote:
     *   A) current→backup done, incoming→current NOT done:
     *      → backup exists, no current, incoming exists
     *      → Recovery: rename incoming → current
     *
     *   B) current→backup done, incoming→current done:
     *      → both backup and current exist (normal state)
     *
     *   C) current→backup NOT done:
     *      → current still exists, incoming still exists
     *      → Recovery: delete incoming, keep current
     */

    bool has_incoming = sd_storage_file_exists(SD_PATH_INCOMING);
    bool has_current_file = sd_storage_file_exists(SD_PATH_CURRENT);
    bool has_backup_file = sd_storage_file_exists(SD_PATH_BACKUP);

    ESP_LOGI(TAG, "Recovery check: current=%s backup=%s incoming=%s",
             has_current_file ? "yes" : "no",
             has_backup_file ? "yes" : "no",
             has_incoming ? "yes" : "no");

    if (has_incoming && !has_current_file && has_backup_file) {
        /* State A: promote incoming to current */
        ESP_LOGW(TAG, "Recovering: promoting incoming to current");
        sd_storage_rename(SD_PATH_INCOMING, SD_PATH_CURRENT);
        s_has_current = true;
        s_current_meta.file_size = sd_storage_file_size(SD_PATH_CURRENT);
        s_current_meta.validated = true;
    } else if (has_incoming && has_current_file) {
        /* State C: stale incoming file, current is good — delete incoming */
        ESP_LOGW(TAG, "Recovering: deleting stale incoming file");
        sd_storage_remove(SD_PATH_INCOMING);
    }
}

const char *recording_manager_current_path(void)
{
    return SD_PATH_CURRENT;
}

const char *recording_manager_backup_path(void)
{
    return SD_PATH_BACKUP;
}

const char *recording_manager_incoming_path(void)
{
    return SD_PATH_INCOMING;
}

uint64_t recording_manager_free_space(void)
{
    sd_info_t info;
    if (sd_storage_get_info(&info) != ESP_OK) return 0;
    return info.free_bytes;
}
