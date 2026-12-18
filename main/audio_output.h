#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * audio_output.h — I2S output driver for MAX98357A amplifier
 *
 * Configures I2S peripheral (standard mode) on ESP32-C3:
 *   BCLK → GPIO0, LRC (WS) → GPIO1, DIN (DATA) → GPIO2
 *
 * Supports 48 kHz stereo input, downmixed to mono if needed.
 * Uses I2S DMA with bounded buffers.
 */

typedef struct {
    int sample_rate;        /* e.g. 48000 */
    int channels;           /* 1 or 2 */
    int bits_per_sample;    /* 16 or 32 */
} audio_output_config_t;

/* Initialise I2S peripheral with the given config. */
 esp_err_t audio_output_init(const audio_output_config_t *cfg);

/* Deinitialise I2S. */
void audio_output_deinit(void);

/* Start I2S output (enable DMA). */
 esp_err_t audio_output_start(void);

/* Stop I2S output cleanly (drain DMA, mute amplifier). */
void audio_output_stop(void);

/* Write PCM samples to I2S DMA buffer. Blocks if buffer is full.
 * data: interleaved PCM samples.
 * len: number of bytes to write.
 * timeout_ms: maximum time to wait for space in DMA buffer. */
 esp_err_t audio_output_write(const uint8_t *data, size_t len, int timeout_ms);

/* Get the number of bytes currently queued in the DMA buffer. */
size_t audio_output_buffered_bytes(void);

/* Check if I2S is running. */
bool audio_output_is_running(void);

/* Mute/unmute the amplifier (MAX98357A has no mute pin — achieved by
 * stopping I2S clock or sending silence). */
void audio_output_set_muted(bool muted);

/* Get underrun count (DMA buffer underruns detected). */
uint32_t audio_output_get_underrun_count(void);

/* Reset underrun counter. */
void audio_output_reset_underrun_count(void);
