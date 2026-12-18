#pragma once

#include "esp_err.h"

/*
 * app_state.h — Explicit finite state machine for Cutty Sark
 *
 * States:
 *   BOOT → WIFI_SETUP or IDLE
 *   IDLE → RSS_CHECK → DOWNLOAD → VALIDATE → PROMOTE → IDLE
 *   IDLE → QR_DISPLAY → IDLE
 *   IDLE → PREPARE_PLAYBACK → PLAYING → STOPPING/ERROR/BACKUP_PLAYBACK → RESTORE_SERVICES → IDLE
 */

typedef enum {
    APP_STATE_BOOT = 0,
    APP_STATE_WIFI_SETUP,
    APP_STATE_IDLE,
    APP_STATE_RSS_CHECK,
    APP_STATE_DOWNLOAD,
    APP_STATE_VALIDATE,
    APP_STATE_PROMOTE,
    APP_STATE_QR_DISPLAY,
    APP_STATE_PREPARE_PLAYBACK,
    APP_STATE_PLAYING,
    APP_STATE_STOPPING,
    APP_STATE_ERROR,
    APP_STATE_BACKUP_PLAYBACK,
    APP_STATE_RESTORE_SERVICES,
} app_state_t;

typedef enum {
    APP_EVENT_NONE = 0,
    APP_EVENT_BUTTON_SHORT,          /* <1.5s press while idle → play */
    APP_EVENT_BUTTON_MEDIUM,         /* 1.5–5s hold → QR */
    APP_EVENT_BUTTON_LONG,           /* 5–8s hold → manual update */
    APP_EVENT_BUTTON_XLONG,          /* 8+s hold → Wi-Fi setup */
    APP_EVENT_BUTTON_STOP,           /* press during playback → stop */
    APP_EVENT_RSS_DUE,               /* scheduled RSS interval elapsed */
    APP_EVENT_DOWNLOAD_COMPLETE,
    APP_EVENT_DOWNLOAD_FAILED,
    APP_EVENT_PLAYBACK_COMPLETE,
    APP_EVENT_PLAYBACK_ERROR,
    APP_EVENT_WIFI_CONNECTED,
    APP_EVENT_WIFI_DISCONNECTED,
    APP_EVENT_NTP_SYNCED,
    APP_EVENT_SD_MOUNTED,
    APP_EVENT_SD_FAILED,
    APP_EVENT_WEB_PLAY_REQUEST,
    APP_EVENT_WEB_UPDATE_REQUEST,
    APP_EVENT_WEB_BACKUP_PLAY_REQUEST,
    APP_EVENT_TIMEOUT,
} app_event_t;

/* Get current state. */
app_state_t app_state_get(void);

/* Post an event to the state machine. Returns ESP_OK if handled. */
 esp_err_t app_state_post(app_event_t ev);

/* Initialise the state machine (called from app_main). */
 esp_err_t app_state_init(void);

/* Run the state machine event loop (blocking, called from main task). */
void app_state_run(void);

/* Request a state transition (internal use). */
 esp_err_t app_state_transition(app_state_t next);

/* Check if Wi-Fi and network services are currently active. */
bool app_state_network_active(void);

/* Check if playback is currently active. */
bool app_state_playback_active(void);
