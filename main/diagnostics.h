#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * diagnostics.h — System diagnostics and resource measurements
 *
 * Collects: chip info, firmware version, uptime, mode, free/minimum heap,
 * SD mount/free space, recording metadata, RSS/download status, decoder
 * errors, underruns, Wi-Fi/IP, time sync status.
 */

typedef struct {
    char chip_model[32];
    char firmware_version[32];
    uint32_t uptime_seconds;
    int current_mode;           /* app_state_t */
    uint32_t free_heap;
    uint32_t min_free_heap;
    bool sd_mounted;
    uint64_t sd_total_bytes;
    uint64_t sd_free_bytes;
    bool has_current_recording;
    bool has_backup_recording;
    int wifi_state;
    char ip_address[16];
    bool time_valid;
    uint32_t decoder_errors;
    uint32_t dma_underruns;
    uint32_t dropped_log_records;
} diagnostics_snapshot_t;

/* Initialise diagnostics. */
 esp_err_t diagnostics_init(void);

/* Take a snapshot of current diagnostics. */
 esp_err_t diagnostics_take_snapshot(diagnostics_snapshot_t *snap);

/* Format diagnostics as text for web display or serial output. */
 esp_err_t diagnostics_format_text(char *buffer, size_t buffer_size);

/* Get chip model string. */
const char *diagnostics_get_chip_model(void);

/* Get firmware version string. */
const char *diagnostics_get_firmware_version(void);

/* Deinitialise. */
void diagnostics_deinit(void);
