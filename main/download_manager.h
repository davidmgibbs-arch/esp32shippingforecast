#pragma once

#include "esp_err.h"
#include "rss_client.h"
#include <stdbool.h>

/*
 * download_manager.h — Managed download pipeline
 *
 * Coordinates: RSS check → compare episode ID → download incoming.m4a →
 * validate → promote to current (with backup preservation).
 *
 * Handles retries/backoff, tracks rejected episode IDs to prevent
 * endless repeat downloads, and supports power-loss recovery.
 */

typedef enum {
    DL_STATE_IDLE = 0,
    DL_STATE_CHECKING_RSS,
    DL_STATE_DOWNLOADING,
    DL_STATE_VALIDATING,
    DL_STATE_PROMOTING,
    DL_STATE_COMPLETE,
    DL_STATE_ERROR,
} download_state_t;

typedef struct {
    download_state_t state;
    char current_episode_id[RSS_EID_MAX_LEN];
    char new_episode_id[RSS_EID_MAX_LEN];
    int retry_count;
    uint64_t bytes_downloaded;
    uint64_t total_bytes;
    char error_msg[128];
} download_status_t;

/* Initialise the download manager. */
 esp_err_t download_manager_init(void);

/* Start a download cycle (RSS check → download → validate → promote).
 * Runs asynchronously; poll download_manager_get_status() for progress. */
 esp_err_t download_manager_start(const char *rss_url);

/* Cancel an ongoing download (only if not playing). */
void download_manager_cancel(void);

/* Get current download status. */
void download_manager_get_status(download_status_t *status);

/* Check if a download is in progress. */
bool download_manager_is_busy(void);

/* Mark an episode ID as rejected (corrupt/unplayable) to prevent
 * endless repeat downloads. */
void download_manager_reject_episode(const char *episode_id);

/* Check if an episode ID was previously rejected. */
bool download_manager_was_rejected(const char *episode_id);

/* Clear the rejected episode list (allows manual retry). */
void download_manager_clear_rejected(void);
