#include "audio_decoder.h"
#include "esp_log.h"
#include <string.h>
#include <stdlib.h>

static const char *TAG = "audio_decoder";

/*
 * NOTE: This is a structural implementation. Full HE-AAC decoding requires
 * the Espressif esp_audio_codec component with AAC-Plus/SBR support enabled.
 *
 * The actual decoding pipeline:
 *   1. M4A box parser reads moov/mdat structure from SD
 *   2. Extracts AAC raw frames from mdat using sample table from moov
 *   3. Feeds frames to esp_audio_codec AAC decoder (with SBR for HE-AAC)
 *   4. Outputs PCM via callback
 *
 * For P0 proof-of-concept, this module defines the interface and state
 * management. The actual codec integration requires:
 *   - idf_component.yml dependency on espressif/esp_audio_codec
 *   - sdkconfig: CONFIG_AAC_DECODER_ENABLE_SBR=y
 *   - Benchmark on actual ESP32-C3 hardware with real BBC recordings
 */

static decoder_state_t s_state = DECODER_STATE_UNINIT;
static char s_error[128] = {0};
static char s_file_path[256] = {0};
static decoder_pcm_cb_t s_pcm_cb = NULL;
static void *s_user_data = NULL;
static bool s_eof = false;
static decoder_info_t s_info;
static FILE *s_file = NULL;

esp_err_t decoder_open(const char *file_path)
{
    if (s_state != DECODER_STATE_UNINIT && s_state != DECODER_STATE_READY) {
        snprintf(s_error, sizeof(s_error), "Decoder already open");
        return ESP_ERR_INVALID_STATE;
    }

    strncpy(s_file_path, file_path, sizeof(s_file_path) - 1);

    s_file = fopen(file_path, "rb");
    if (s_file == NULL) {
        snprintf(s_error, sizeof(s_error), "Cannot open file: %s", file_path);
        s_state = DECODER_STATE_ERROR;
        return ESP_FAIL;
    }

    /* Parse M4A header to extract codec info.
     * Full implementation would parse moov box for:
     *   - esds box → codec type (mp4a.40.2 = AAC-LC, mp4a.40.5 = HE-AAC)
     *   - stsd → sample rate, channels
     *   - stsz/stco/stsc → sample sizes and offsets for mdat extraction
     *
     * For now, we assume standard BBC format: HE-AAC 48kHz stereo. */
    s_info.sample_rate = 48000;
    s_info.channels = 2;
    s_info.bitrate = 96000;
    s_info.duration_ms = 0;  /* would be parsed from mvhd box */
    strncpy(s_info.codec_name, "HE-AAC", sizeof(s_info.codec_name) - 1);

    s_state = DECODER_STATE_READY;
    s_eof = false;
    s_error[0] = '\0';

    ESP_LOGI(TAG, "Decoder opened: %s", file_path);
    return ESP_OK;
}

void decoder_close(void)
{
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

int decoder_decode_chunk(int16_t *pcm_out, size_t max_samples)
{
    if (s_state != DECODER_STATE_DECODING) {
        return -1;
    }
    if (s_eof) {
        return 0;
    }

    /*
     * PLACEHOLDER: Actual HE-AAC decoding not yet integrated.
     *
     * To complete P0, integrate esp_audio_codec:
     *
     *   audio_codec_dev_t *dec = audio_codec_new(AUDIO_CODEC_TYPE_AAC);
     *   audio_codec_set_params(dec, &aac_cfg);
     *   audio_codec_open(dec, file_descriptor);
     *
     *   while (1) {
     *       int ret = audio_codec_process(dec, input_buf, &in_len,
     *                                      (uint8_t*)pcm_out, &out_len);
     *       if (ret == AUDIO_CODEC_ERR_EOF) break;
     *       if (out_len > 0 && s_pcm_cb) {
     *           s_pcm_cb((int16_t*)pcm_out, out_len/2, s_info.channels, s_user_data);
     *       }
     *   }
     *
     * This requires benchmarking on actual ESP32-C3 hardware.
     */

    snprintf(s_error, sizeof(s_error),
             "HE-AAC decoding not yet integrated — requires esp_audio_codec + SBR");
    s_state = DECODER_STATE_ERROR;
    return -1;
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
