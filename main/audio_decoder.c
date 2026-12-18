#include "audio_decoder.h"
#include "mp4.h"
#include "esp_log.h"
#include "esp_audio_dec_default.h"
#include "esp_audio_simple_dec.h"
#include "esp_audio_simple_dec_default.h"
#include "impl/esp_m4a_dec.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdlib.h>

static const char *TAG = "audio_decoder";

/*
 * Real HE-AAC (AAC-Plus) decoding using Espressif's esp_audio_codec.
 *
 * Pipeline:
 *   1. MP4 box parser validates M4A structure (moov before mdat)
 *   2. esp_audio_simple_dec with M4A type and AAC-Plus/SBR enabled
 *   3. Incremental file reads (4KB chunks) — never loads whole file into RAM
 *   4. PCM output delivered via callback or pull mode
 */

static decoder_state_t s_state = DECODER_STATE_UNINIT;
static char s_error[128] = {0};
static char s_file_path[256] = {0};
static decoder_pcm_cb_t s_pcm_cb = NULL;
static void *s_user_data = NULL;
static bool s_eof = false;
static decoder_info_t s_info;
static FILE *s_file = NULL;

static bool s_codec_registered = false;
static esp_audio_simple_dec_handle_t s_decoder = NULL;
static uint8_t *s_input_buf = NULL;
static uint8_t *s_pcm_buf = NULL;

#define INPUT_BUF_SIZE  4096
#define PCM_BUF_SIZE    16384

static esp_err_t ensure_codec_registered(void)
{
    if (s_codec_registered) return ESP_OK;

    if (esp_audio_dec_register_default() != ESP_AUDIO_ERR_OK) {
        snprintf(s_error, sizeof(s_error), "Failed to register default audio codecs");
        return ESP_FAIL;
    }
    if (esp_audio_simple_dec_register_default() != ESP_AUDIO_ERR_OK) {
        snprintf(s_error, sizeof(s_error), "Failed to register simple decoders");
        return ESP_FAIL;
    }

    s_codec_registered = true;
    return ESP_OK;
}

esp_err_t decoder_open(const char *file_path)
{
    if (s_state != DECODER_STATE_UNINIT && s_state != DECODER_STATE_READY) {
        snprintf(s_error, sizeof(s_error), "Decoder already open");
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = ensure_codec_registered();
    if (err != ESP_OK) {
        s_state = DECODER_STATE_ERROR;
        return err;
    }

    strncpy(s_file_path, file_path, sizeof(s_file_path) - 1);

    s_file = fopen(file_path, "rb");
    if (s_file == NULL) {
        snprintf(s_error, sizeof(s_error), "Cannot open file: %s", file_path);
        s_state = DECODER_STATE_ERROR;
        return ESP_FAIL;
    }

    /* Validate M4A structure and extract duration */
    uint32_t duration_ms = 0;
    if (!mp4_info(s_file, &duration_ms)) {
        snprintf(s_error, sizeof(s_error), "Invalid M4A structure: %s", file_path);
        fclose(s_file);
        s_file = NULL;
        s_state = DECODER_STATE_ERROR;
        return ESP_FAIL;
    }
    rewind(s_file);

    /* Open the simple decoder with M4A type and AAC-Plus enabled */
    esp_m4a_dec_cfg_t m4a_cfg = {.aac_plus_enable = true};
    esp_audio_simple_dec_cfg_t dec_cfg = {
        .dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_M4A,
        .dec_cfg = &m4a_cfg,
        .cfg_size = sizeof(m4a_cfg),
    };

    if (esp_audio_simple_dec_open(&dec_cfg, &s_decoder) != ESP_AUDIO_ERR_OK) {
        snprintf(s_error, sizeof(s_error), "Failed to open M4A decoder");
        fclose(s_file);
        s_file = NULL;
        s_state = DECODER_STATE_ERROR;
        return ESP_FAIL;
    }

    /* Allocate I/O buffers */
    s_input_buf = malloc(INPUT_BUF_SIZE);
    s_pcm_buf = malloc(PCM_BUF_SIZE);
    if (!s_input_buf || !s_pcm_buf) {
        snprintf(s_error, sizeof(s_error), "Failed to allocate decoder buffers");
        if (s_decoder) esp_audio_simple_dec_close(s_decoder);
        s_decoder = NULL;
        free(s_input_buf);
        free(s_pcm_buf);
        s_input_buf = s_pcm_buf = NULL;
        fclose(s_file);
        s_file = NULL;
        s_state = DECODER_STATE_ERROR;
        return ESP_ERR_NO_MEM;
    }

    /* Get stream info */
    esp_audio_simple_dec_info_t info = {0};
    if (esp_audio_simple_dec_get_info(s_decoder, &info) == ESP_AUDIO_ERR_OK) {
        s_info.sample_rate = info.sample_rate;
        s_info.channels = info.channel;
        s_info.bitrate = 0;  /* not directly available */
        s_info.duration_ms = duration_ms;
        snprintf(s_info.codec_name, sizeof(s_info.codec_name), "HE-AAC/%s",
                 info.channel == 2 ? "stereo" : "mono");
    } else {
        /* Fallback defaults for BBC format */
        s_info.sample_rate = 48000;
        s_info.channels = 2;
        s_info.bitrate = 96000;
        s_info.duration_ms = duration_ms;
        strncpy(s_info.codec_name, "HE-AAC", sizeof(s_info.codec_name) - 1);
    }

    s_state = DECODER_STATE_READY;
    s_eof = false;
    s_error[0] = '\0';

    ESP_LOGI(TAG, "Decoder opened: %s (%d Hz, %d ch, %u ms)",
             file_path, s_info.sample_rate, s_info.channels, duration_ms);
    return ESP_OK;
}

void decoder_close(void)
{
    if (s_decoder) {
        esp_audio_simple_dec_close(s_decoder);
        s_decoder = NULL;
    }
    free(s_input_buf);
    free(s_pcm_buf);
    s_input_buf = s_pcm_buf = NULL;
    if (s_file) {
        fclose(s_file);
        s_file = NULL;
    }
    s_state = DECODER_STATE_UNINIT;
    s_eof = false;
    ESP_LOGI(TAG, "Decoder closed");
}

esp_err_t decoder_start(decoder_pcm_cb_t pcm_cb, void *user_data)
{
    if (s_state != DECODER_STATE_READY) {
        snprintf(s_error, sizeof(s_error), "Decoder not ready (state=%d)", s_state);
        return ESP_ERR_INVALID_STATE;
    }

    s_pcm_cb = pcm_cb;
    s_user_data = user_data;
    s_state = DECODER_STATE_DECODING;
    s_eof = false;

    ESP_LOGI(TAG, "Decoder started");
    return ESP_OK;
}

void decoder_stop(void)
{
    if (s_state == DECODER_STATE_DECODING) {
        s_state = DECODER_STATE_READY;
        ESP_LOGI(TAG, "Decoder stopped");
    }
}

/* Internal: decode the entire file, feeding PCM to callback.
 * Returns 0 on success (EOF), -1 on error. */
static int decode_all(void)
{
    if (fseek(s_file, 0, SEEK_END) != 0) return -1;
    long remaining = ftell(s_file);
    rewind(s_file);

    bool got_pcm = false;

    while (remaining > 0 && s_state == DECODER_STATE_DECODING) {
        size_t n = remaining > INPUT_BUF_SIZE ? INPUT_BUF_SIZE : (size_t)remaining;
        if (fread(s_input_buf, 1, n, s_file) != n) {
            snprintf(s_error, sizeof(s_error), "File read error");
            return -1;
        }
        remaining -= n;

        esp_audio_simple_dec_raw_t raw = {
            .buffer = s_input_buf,
            .len = n,
            .eos = (remaining == 0),
        };

        while (raw.len > 0 && s_state == DECODER_STATE_DECODING) {
            esp_audio_simple_dec_out_t out = {
                .buffer = s_pcm_buf,
                .len = PCM_BUF_SIZE,
            };
            raw.consumed = 0;

            int err = esp_audio_simple_dec_process(s_decoder, &raw, &out);
            if (err != ESP_AUDIO_ERR_OK || raw.consumed > raw.len ||
                out.decoded_size > PCM_BUF_SIZE) {
                snprintf(s_error, sizeof(s_error), "Decoder process error: %d", err);
                return -1;
            }

            raw.buffer += raw.consumed;
            raw.len -= raw.consumed;

            if (out.decoded_size == 0) {
                /* No output yet — decoder needs more input */
                if (raw.consumed == 0) {
                    /* Stalled: no progress */
                    static int stall_count = 0;
                    if (++stall_count > 16) {
                        snprintf(s_error, sizeof(s_error), "Decoder stalled");
                        return -1;
                    }
                }
                continue;
            }
            stall_count = 0;

            if (!got_pcm) {
                /* First PCM — update info from actual decoder output */
                esp_audio_simple_dec_info_t info = {0};
                if (esp_audio_simple_dec_get_info(s_decoder, &info) == ESP_AUDIO_ERR_OK) {
                    s_info.sample_rate = info.sample_rate;
                    s_info.channels = info.channel;
                }
                got_pcm = true;
            }

            if (out.decoded_size % (2 * s_info.channels) != 0) {
                snprintf(s_error, sizeof(s_error), "Misaligned PCM output");
                return -1;
            }

            size_t num_samples = out.decoded_size / sizeof(int16_t);
            if (s_pcm_cb) {
                s_pcm_cb((int16_t *)s_pcm_buf, num_samples / s_info.channels,
                         s_info.channels, s_user_data);
            }

            /* Yield to watchdog and other tasks periodically */
            vTaskDelay(1);
        }
    }

    if (!got_pcm) {
        snprintf(s_error, sizeof(s_error), "No PCM decoded from file");
        return -1;
    }

    s_eof = true;
    s_state = DECODER_STATE_READY;
    return 0;
}

int decoder_decode_chunk(int16_t *pcm_out, size_t max_samples)
{
    if (s_state != DECODER_STATE_DECODING) {
        return -1;
    }
    if (s_eof) {
        return 0;
    }

    /* Pull mode: decode entire file in one go, buffering is handled
     * by the callback. This is a simplified interface — the push mode
     * (decoder_start with callback) is the primary usage. */
    snprintf(s_error, sizeof(s_error),
             "Pull mode not supported — use push mode with callback");
    s_state = DECODER_STATE_ERROR;
    return -1;
}

/* Start decoding in the background (push mode with callback).
 * This function blocks until decoding completes or is stopped. */
esp_err_t decoder_run(void)
{
    if (s_state != DECODER_STATE_DECODING) {
        return ESP_ERR_INVALID_STATE;
    }
    return (decode_all() == 0) ? ESP_OK : ESP_FAIL;
}

decoder_state_t decoder_get_state(void)
{
    return s_state;
}

esp_err_t decoder_get_info(decoder_info_t *info)
{
    if (s_state == DECODER_STATE_UNINIT) return ESP_ERR_INVALID_STATE;
    memcpy(info, &s_info, sizeof(decoder_info_t));
    return ESP_OK;
}

bool decoder_is_eof(void)
{
    return s_eof;
}

const char *decoder_get_error(void)
{
    return s_error;
}
