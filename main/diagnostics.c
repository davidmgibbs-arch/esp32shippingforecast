#include "diagnostics.h"
#include "app_state.h"
#include "sd_storage.h"
#include "recording_manager.h"
#include "wifi_manager.h"
#include "time_manager.h"
#include "audio_output.h"
#include "event_log.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_chip_info.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "diagnostics";

static char s_chip_model[32] = {0};
static char s_fw_version[32] = "1.0.0";
static int64_t s_boot_time_us = 0;

esp_err_t diagnostics_init(void)
{
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    snprintf(s_chip_model, sizeof(s_chip_model), "ESP32-C3 (rev %d, %d cores)",
             chip_info.revision, chip_info.cores);

    s_boot_time_us = esp_timer_get_time();
    ESP_LOGI(TAG, "Diagnostics init: %s, FW %s", s_chip_model, s_fw_version);
    return ESP_OK;
}

esp_err_t diagnostics_take_snapshot(diagnostics_snapshot_t *snap)
{
    if (!snap) return ESP_ERR_INVALID_ARG;

    memset(snap, 0, sizeof(diagnostics_snapshot_t));

    strncpy(snap->chip_model, s_chip_model, sizeof(snap->chip_model) - 1);
    strncpy(snap->firmware_version, s_fw_version, sizeof(snap->firmware_version) - 1);

    snap->uptime_seconds = (esp_timer_get_time() - s_boot_time_us) / 1000000;
    snap->current_mode = app_state_get();

    snap->free_heap = esp_get_free_heap_size();
    snap->min_free_heap = esp_get_minimum_free_heap_size();

    sd_info_t sd_info;
    if (sd_storage_get_info(&sd_info) == ESP_OK) {
        snap->sd_mounted = true;
        snap->sd_total_bytes = sd_info.total_bytes;
        snap->sd_free_bytes = sd_info.free_bytes;
    } else {
        snap->sd_mounted = false;
    }

    snap->has_current_recording = recording_manager_has_current();
    snap->has_backup_recording = recording_manager_has_backup();

    snap->wifi_state = wifi_manager_get_state();
    wifi_manager_get_ip(snap->ip_address, sizeof(snap->ip_address));

    snap->time_valid = time_manager_is_valid();

    snap->dma_underruns = audio_output_get_underrun_count();
    snap->dropped_log_records = event_log_get_dropped_count();

    return ESP_OK;
}

esp_err_t diagnostics_format_text(char *buffer, size_t buffer_size)
{
    diagnostics_snapshot_t snap;
    diagnostics_take_snapshot(&snap);

    int len = snprintf(buffer, buffer_size,
        "=== Cutty Sark Diagnostics ===\n"
        "Chip:         %s\n"
        "Firmware:     %s\n"
        "Uptime:       %lu s\n"
        "Mode:         %d\n"
        "Free heap:    %lu bytes\n"
        "Min heap:     %lu bytes\n"
        "SD mounted:   %s\n"
        "SD total:     %llu bytes\n"
        "SD free:      %llu bytes\n"
        "Current rec:  %s\n"
        "Backup rec:   %s\n"
        "Wi-Fi state:  %d\n"
        "IP address:   %s\n"
        "Time valid:   %s\n"
        "DMA underruns: %lu\n"
        "Dropped logs: %lu\n",
        snap.chip_model,
        snap.firmware_version,
        (unsigned long)snap.uptime_seconds,
        snap.current_mode,
        (unsigned long)snap.free_heap,
        (unsigned long)snap.min_free_heap,
        snap.sd_mounted ? "yes" : "no",
        (unsigned long long)snap.sd_total_bytes,
        (unsigned long long)snap.sd_free_bytes,
        snap.has_current_recording ? "yes" : "no",
        snap.has_backup_recording ? "yes" : "no",
        snap.wifi_state,
        snap.ip_address,
        snap.time_valid ? "yes" : "no",
        (unsigned long)snap.dma_underruns,
        (unsigned long)snap.dropped_log_records
    );

    return (len > 0 && len < (int)buffer_size) ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

const char *diagnostics_get_chip_model(void)
{
    return s_chip_model;
}

const char *diagnostics_get_firmware_version(void)
{
    return s_fw_version;
}

void diagnostics_deinit(void)
{
}
