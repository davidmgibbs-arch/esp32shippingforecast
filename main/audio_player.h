#pragma once

#include "esp_err.h"
#include <stdbool.h>

/*
 * audio_player.h — High-level audio playback controller
 *
 * Orchestrates the full playback pipeline:
 *   microSD → M4A parser → HE-AAC decoder → PCM buffer → I2S DMA → MAX98357A
 *
 * Exclusive mode: during playback, Wi-Fi and all nonessential tasks are disabled.
 * Supports current recording playback and automatic backup fallback on failure.
 */

typedef enum {
    PLAYER_STATE_IDLE = 0,
    PLAYER_STATE_PREPARING,
    PLAYER_STATE_PLAYING,
    PLAYER_STATE_STOPPING,
    PLAYER_STATE_ERROR,
} player_state_t;

typedef void (*player_event_cb_t)(player_state_t new_state, void *user_data);

/* Initialise the audio player subsystem. */
 esp_err_t player_init(void);

/* Play the current recording from microSD (/audio/current.m4a).
 * Returns immediately; playback runs in a dedicated task. */
 esp_err_t player_play_current(void);

/* Play the backup recording (/audio/backup.m4a). */
 esp_err_t player_play_backup(void);

/* Stop playback immediately (debounced button press during playback). */
void player_stop(void);

/* Get current player state. */
player_state_t player_get_state(void);

/* Check if playback is active. */
bool player_is_playing(void);

/* Register a callback for player state changes. */
void player_set_event_callback(player_event_cb_t cb, void *user_data);

/* Deinitialise. */
void player_deinit(void);
