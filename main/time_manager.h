#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>

/*
 * time_manager.h — SNTP time synchronisation and timezone handling
 *
 * Uses Europe/Vienna DST rules (CET/CEST).
 * Syncs via pool.ntp.org at boot and ~every 6 hours while idle.
 * Displays --:-- until valid time exists after power loss.
 * Internal clock continues advancing while Wi-Fi is off.
 */

typedef struct {
    int year;
    int month;
    int day;
    int hour;
    int minute;
    int second;
    bool valid;         /* true if time has been synced at least once */
} datetime_t;

/* Initialise time manager. */
 esp_err_t time_manager_init(const char *timezone_str);

/* Start SNTP synchronisation (non-blocking). */
 esp_err_t time_manager_start_sntp(void);

/* Stop SNTP synchronisation. */
void time_manager_stop_sntp(void);

/* Get current date/time. */
void time_manager_get_datetime(datetime_t *dt);

/* Get formatted HH:MM string for OLED clock.
 * Returns "--:--" if time is not yet valid. */
void time_manager_get_hhmm(char *out, size_t out_size);

/* Check if time is valid (synced at least once since boot). */
bool time_manager_is_valid(void);

/* Set timezone string (POSIX TZ format, e.g. "CET-1CEST,M3.5.0,M10.5.0/3"). */
 esp_err_t time_manager_set_timezone(const char *tz);

/* Force an immediate NTP sync. */
 esp_err_t time_manager_sync_now(void);

/* Deinitialise. */
void time_manager_deinit(void);
