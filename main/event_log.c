#include "event_log.h"
#include "sd_storage.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <time.h>

static const char *TAG = "event_log";

typedef struct {
    char line[LOG_MAX_LINE_LEN];
} log_ring_entry_t;

static log_ring_entry_t s_ring[LOG_RING_SIZE];
static int s_ring_head = 0;
static int s_ring_count = 0;
static bool s_playback_mode = false;
static uint32_t s_dropped_count = 0;
static bool s_initialised = false;
static FILE *s_current_log = NULL;
static char s_current_log_path[64] = SD_PATH_LOG0;

static const char *level_str(log_level_t level)
{
    switch (level) {
        case LOG_LEVEL_DEBUG: return "DEBUG";
        case LOG_LEVEL_INFO:  return "INFO";
        case LOG_LEVEL_WARN:  return "WARN";
        case LOG_LEVEL_ERROR: return "ERROR";
        default:              return "?";
    }
}

static void get_timestamp(char *buf, size_t size)
{
    time_t now = time(NULL);
    struct tm tm_info;
    localtime_r(&now, &tm_info);
    snprintf(buf, size, "%04d-%02d-%02d %02d:%02d:%02d",
             tm_info.tm_year + 1900, tm_info.tm_mon + 1, tm_info.tm_mday,
             tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec);
}

static void write_to_sd(const char *line)
{
    if (!s_initialised || !sd_storage_is_mounted()) return;

    /* Check if current log file is full, rotate if needed */
    long size = sd_storage_file_size(s_current_log_path);
    if (size >= LOG_FILE_MAX_SIZE) {
        event_log_rotate();
    }

    if (!s_current_log) {
        s_current_log = (FILE *)sd_storage_fopen_write(s_current_log_path);
        if (!s_current_log) return;
    }

    /* Append mode: seek to end */
    fseek(s_current_log, 0, SEEK_END);
    fprintf(s_current_log, "%s\n", line);
    fflush(s_current_log);
}

esp_err_t event_log_init(void)
{
    if (s_initialised) return ESP_OK;

    /* Ensure logs directory exists */
    sd_storage_mkdir_p(SD_PATH_LOGS_DIR);

    /* Determine which log file to write to (smaller one) */
    long size0 = sd_storage_file_size(SD_PATH_LOG0);
    long size1 = sd_storage_file_size(SD_PATH_LOG1);

    if (size0 < 0 && size1 < 0) {
        strncpy(s_current_log_path, SD_PATH_LOG0, sizeof(s_current_log_path) - 1);
    } else if (size0 < 0 || (size1 >= 0 && size1 < size0)) {
        strncpy(s_current_log_path, SD_PATH_LOG1, sizeof(s_current_log_path) - 1);
    } else {
        strncpy(s_current_log_path, SD_PATH_LOG0, sizeof(s_current_log_path) - 1);
    }

    s_initialised = true;
    event_log_write(LOG_LEVEL_INFO, TAG, "Event log initialised");
    return ESP_OK;
}

void event_log_write(log_level_t level, const char *tag, const char *fmt, ...)
{
    if (!s_initialised) return;

    char timestamp[32];
    get_timestamp(timestamp, sizeof(timestamp));

    char message[96];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    char line[LOG_MAX_LINE_LEN];
    snprintf(line, sizeof(line), "%s [%s] %s: %s",
             timestamp, level_str(level), tag, message);

    if (s_playback_mode) {
        /* Queue to RAM ring buffer — never write to SD during playback */
        if (s_ring_count < LOG_RING_SIZE) {
            strncpy(s_ring[s_ring_head].line, line, LOG_MAX_LINE_LEN - 1);
            s_ring_head = (s_ring_head + 1) % LOG_RING_SIZE;
            s_ring_count++;
        } else {
            /* Ring full — overwrite oldest, count dropped */
            strncpy(s_ring[s_ring_head].line, line, LOG_MAX_LINE_LEN - 1);
            s_ring_head = (s_ring_head + 1) % LOG_RING_SIZE;
            s_dropped_count++;
        }
    } else {
        write_to_sd(line);
    }
}

void event_log_flush(void)
{
    if (!s_playback_mode || s_ring_count == 0) return;

    ESP_LOGI(TAG, "Flushing %d queued log events to SD", s_ring_count);

    int idx = (s_ring_head - s_ring_count + LOG_RING_SIZE) % LOG_RING_SIZE;
    for (int i = 0; i < s_ring_count; i++) {
        write_to_sd(s_ring[idx].line);
        idx = (idx + 1) % LOG_RING_SIZE;
    }

    s_ring_head = 0;
    s_ring_count = 0;
}

void event_log_set_playback_mode(bool playing)
{
    if (playing && !s_playback_mode) {
        ESP_LOGI(TAG, "Entering playback log mode (ring buffer)");
    } else if (!playing && s_playback_mode) {
        ESP_LOGI(TAG, "Exiting playback log mode, flushing ring buffer");
        event_log_flush();
    }
    s_playback_mode = playing;
}

uint32_t event_log_get_dropped_count(void)
{
    return s_dropped_count;
}

void event_log_reset_dropped_count(void)
{
    s_dropped_count = 0;
}

void event_log_rotate(void)
{
    if (!sd_storage_is_mounted()) return;

    if (s_current_log) {
        fclose(s_current_log);
        s_current_log = NULL;
    }

    /* Rotate: log0 → log1, then start fresh log0 */
    sd_storage_remove(SD_PATH_LOG1);
    sd_storage_rename(SD_PATH_LOG0, SD_PATH_LOG1);
    strncpy(s_current_log_path, SD_PATH_LOG0, sizeof(s_current_log_path) - 1);

    ESP_LOGI(TAG, "Logs rotated");
}

void event_log_clear(void)
{
    if (s_current_log) {
        fclose(s_current_log);
        s_current_log = NULL;
    }
    sd_storage_remove(SD_PATH_LOG0);
    sd_storage_remove(SD_PATH_LOG1);
    ESP_LOGI(TAG, "Logs cleared");
}

esp_err_t event_log_read(char *buffer, size_t buffer_size, size_t *out_len)
{
    if (!sd_storage_is_mounted()) return ESP_ERR_INVALID_STATE;

    size_t total = 0;
    const char *paths[] = {SD_PATH_LOG0, SD_PATH_LOG1};

    for (int i = 0; i < 2; i++) {
        FILE *f = (FILE *)sd_storage_fopen_read(paths[i]);
        if (!f) continue;

        size_t remaining = buffer_size - total - 1;
        size_t read = fread(buffer + total, 1, remaining, f);
        total += read;
        fclose(f);

        if (total >= buffer_size - 1) break;
    }

    buffer[total] = '\0';
    if (out_len) *out_len = total;
    return ESP_OK;
}

void event_log_deinit(void)
{
    if (s_current_log) {
        fclose(s_current_log);
        s_current_log = NULL;
    }
    s_initialised = false;
}
