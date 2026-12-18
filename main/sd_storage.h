#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * sd_storage.h — microSD card management via SPI + FATFS
 *
 * Suggested structure:
 *   /audio/current.m4a, /audio/backup.m4a, /audio/incoming.m4a, /audio/index.json
 *   /www/index.html, style.css, app.js, shipping-areas.png
 *   /logs/log0.txt, log1.txt
 */

#define SD_PATH_AUDIO_DIR       "/audio"
#define SD_PATH_CURRENT         "/audio/current.m4a"
#define SD_PATH_BACKUP          "/audio/backup.m4a"
#define SD_PATH_INCOMING        "/audio/incoming.m4a"
#define SD_PATH_INDEX_JSON      "/audio/index.json"
#define SD_PATH_WWW_DIR         "/www"
#define SD_PATH_LOGS_DIR        "/logs"
#define SD_PATH_LOG0            "/logs/log0.txt"
#define SD_PATH_LOG1            "/logs/log1.txt"

typedef struct {
    uint64_t total_bytes;
    uint64_t free_bytes;
    bool mounted;
} sd_info_t;

/* Initialise SPI bus and mount FATFS on microSD. */
 esp_err_t sd_storage_init(void);

/* Unmount FATFS and free SPI bus. */
void sd_storage_deinit(void);

/* Check if SD card is mounted. */
bool sd_storage_is_mounted(void);

/* Get SD card info (total/free space). */
 esp_err_t sd_storage_get_info(sd_info_t *info);

/* Ensure a directory exists (creates parent dirs as needed). */
 esp_err_t sd_storage_mkdir_p(const char *path);

/* Check if a file exists. */
bool sd_storage_file_exists(const char *path);

/* Get file size in bytes. Returns -1 if not found. */
long sd_storage_file_size(const char *path);

/* Rename a file (FAT32 rename is not atomic across power loss —
 * use recording_manager for transactional operations). */
 esp_err_t sd_storage_rename(const char *old_path, const char *new_path);

/* Delete a file. */
 esp_err_t sd_storage_remove(const char *path);

/* Open a file for reading. Returns FILE* or NULL. */
void *sd_storage_fopen_read(const char *path);

/* Open a file for writing (create/truncate). Returns FILE* or NULL. */
void *sd_storage_fopen_write(const char *path);

/* Close a file handle opened by sd_storage_fopen_*. */
void sd_storage_fclose(void *handle);
