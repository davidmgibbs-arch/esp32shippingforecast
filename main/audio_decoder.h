#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * audio_decoder.h — M4A / HE-AAC (AAC-Plus) decoder interface
 *
 * Uses Espressif esp_audio_codec for AAC/HE-AAC decoding.
 * The decoder reads from a bounded M4A parser that feeds incremental
 * file reads from microSD. Never loads whole recordings into RAM.
 *
 * Requirements:
 *   - M4A container with moov before mdat
 *   - HE-AAC (AAC-Plus with SBR) support enabled
 *   - Typical: 48 kHz stereo, ~96 kbps
 */

typedef enum {
    DECODER_STATE_UNINIT = 0,
    DECODER_STATE_READY,
    DECODER_STATE_DECODING,
    DECODER_STATE_ERROR,
    DECODER_STATE_EOF,
} decoder_state_t;

typedef struct {
    int sample_rate;
    int channels;
    int bitrate;
    uint64_t duration_ms;
    char codec_name[32];
} decoder_info_t;

typedef void (*decoder_pcm_cb_t)(const int16_t *pcm, size_t num_samples,
                                  int channels, void *user_data);

/* Open an M4A file for decoding. file_path is on microSD (FATFS). */
 esp_err_t decoder_open(const char *file_path);

/* Close the decoder and free resources. */
void decoder_close(void);

/* Start decoding. PCM output is delivered via the callback. */
 esp_err_t decoder_start(decoder_pcm_cb_t pcm_cb, void *user_data);

/* Stop decoding. */
void decoder_stop(void);

/* Pull-decode mode: decode next chunk into the provided buffer.
 * Returns number of PCM samples written, or 0 at EOF, or <0 on error. */
 int decoder_decode_chunk(int16_t *pcm_out, size_t max_samples);

/* Run decoding to completion (push mode with callback).
 * Blocks until EOF, error, or decoder_stop() is called.
 * Returns ESP_OK on successful completion, ESP_FAIL on error. */
 esp_err_t decoder_run(void);

/* Get decoder state. */
decoder_state_t decoder_get_state(void);

/* Get stream info (sample rate, channels, duration). */
 esp_err_t decoder_get_info(decoder_info_t *info);

/* Check if decoder reached end of file. */
bool decoder_is_eof(void);

/* Get decoder error string if in error state. */
const char *decoder_get_error(void);
