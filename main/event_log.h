#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * event_log.h — Rotating diagnostic log files on microSD
 *
 * Two rotating plain-text log files (~64 KB each, 128 KB total):
 *   /logs/log0.txt, /logs/log1.txt
 *
 * Logs only significant events: boot/reset, SD mount, Wi-Fi, NTP, RSS,
 * download/validation, promotion/recovery, playback start/end/stop,
 * decoder errors, backup fallback, heap/underrun summaries.
 *
 * During playback: queues 16–32 short events in a fixed RAM ring buffer.
 * Never writes logs to SD during playback. Flushes after playback.
 * If ring is full, counts dropped records.
 */

#define LOG_MAX_LINE_LEN    128
#define LOG_RING_SIZE       32
#define LOG_FILE_MAX_SIZE   (64 * 1024)

typedef enum {
    LOG_LEVEL_DEBUG = 0,
    LOG_LEVEL_INFO,
    LOG_LEVEL_WARN,
    LOG_LEVEL_ERROR,
} log_level_t;

/* Initialise event log system. Creates log directory and rotates if needed. */
 esp_err_t event_log_init(void);

/* Log an event. During playback, queues to RAM ring instead of writing to SD. */
void event_log_write(log_level_t level, const char *tag, const char *fmt, ...);

/* Flush queued ring buffer events to SD (call after playback ends). */
void event_log_flush(void);

/* Check if currently in playback mode (ring buffer mode). */
void event_log_set_playback_mode(bool playing);

/* Get number of dropped log records (ring buffer was full). */
uint32_t event_log_get_dropped_count(void);

/* Reset dropped count. */
void event_log_reset_dropped_count(void);

/* Rotate logs: log0 → log1, new log0. */
void event_log_rotate(void);

/* Clear all logs. */
void event_log_clear(void);

/* Download logs via web interface — get current log content. */
 esp_err_t event_log_read(char *buffer, size_t buffer_size, size_t *out_len);

/* Deinitialise. */
void event_log_deinit(void);
