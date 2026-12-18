#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>

/*
 * recording_manager.h — Recording lifecycle management
 *
 * Maintains:
 *   - one current validated recording (/audio/current.m4a)
 *   - one known-good backup (/audio/backup.m4a)
 *   - a temporary incoming download (/audio/incoming.m4a)
 *
 * Transactional promotion with power-loss recovery:
 *   1. Download to incoming.m4a
 *   2. Validate (HTTP success, completeness, M4A structure, initial decode)
 *   3. Promote: current → backup, incoming → current
 *   4. On startup, recover incomplete promotions
 *
 * FAT32 renames are not atomic across power loss — use staged metadata.
 */

typedef struct {
    char episode_id[64];
    char title[128];
    char pub_date[32];
    uint64_t file_size;
    uint32_t duration_ms;
    char local_path[64];
    bool validated;
} recording_meta_t;

/* Initialise recording manager. Recovers incomplete transactions on boot. */
 esp_err_t recording_manager_init(void);

/* Get metadata for the current recording. */
 esp_err_t recording_manager_get_current(recording_meta_t *meta);

/* Get metadata for the backup recording. */
 esp_err_t recording_manager_get_backup(recording_meta_t *meta);

/* Check if a valid current recording exists. */
bool recording_manager_has_current(void);

/* Check if a valid backup recording exists. */
bool recording_manager_has_backup(void);

/* Stage a new recording: move incoming.m4a to current, old current to backup.
 * Uses staged metadata for power-loss recovery. */
 esp_err_t recording_manager_promote(const recording_meta_t *new_meta);

/* Mark the current recording as invalid (corrupt). Triggers backup fallback. */
void recording_manager_mark_current_invalid(void);

/* Recover from incomplete promotion on startup.
 * Called automatically by recording_manager_init(). */
 void recording_manager_recover(void);

/* Get the path to the current recording file. */
const char *recording_manager_current_path(void);

/* Get the path to the backup recording file. */
const char *recording_manager_backup_path(void);

/* Get the path for incoming downloads. */
const char *recording_manager_incoming_path(void);

/* Check SD space before download. Returns free bytes, or 0 on error. */
uint64_t recording_manager_free_space(void);
