#include "audio_output.h"
#include "hardware_pins.h"
#include "esp_log.h"
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "audio_output";

#define I2S_DMA_BUF_COUNT   6
#define I2S_DMA_BUF_LEN     512     /* samples per buffer */

static i2s_chan_handle_t s_tx_chan = NULL;
static bool s_initialised = false;
static bool s_running = false;
static bool s_muted = false;
static uint32_t s_underrun_count = 0;
static audio_output_config_t s_config;

/* Silence buffer for mute */
static uint8_t s_silence_buf[I2S_DMA_BUF_LEN * 4];

esp_err_t audio_output_init(const audio_output_config_t *cfg)
{
    if (s_initialised) return ESP_OK;

    memcpy(&s_config, cfg, sizeof(audio_output_config_t));

    /* Configure I2S standard mode */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_PORT_NUM, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = I2S_DMA_BUF_COUNT;
    chan_cfg.dma_frame_num = I2S_DMA_BUF_LEN;

    esp_err_t err = i2s_new_channel(&chan_cfg, &s_tx_chan, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create I2S channel: %s", esp_err_to_name(err));
        return err;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(cfg->sample_rate),
        .slot_cfg = I2S_STD_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_I2S_BCLK,
            .ws = PIN_I2S_LRC,
            .dout = PIN_I2S_DIN,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    /* Adjust slot config based on channel count */
    if (cfg->channels == 1) {
        std_cfg.slot_cfg.slot_mode = I2S_SLOT_MODE_MONO;
    }

    err = i2s_channel_init_std_mode(s_tx_chan, &std_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to init I2S std mode: %s", esp_err_to_name(err));
        i2s_del_channel(s_tx_chan);
        s_tx_chan = NULL;
        return err;
    }

    memset(s_silence_buf, 0, sizeof(s_silence_buf));
    s_initialised = true;

    ESP_LOGI(TAG, "I2S output initialised: %d Hz, %d ch, %d bit",
             cfg->sample_rate, cfg->channels, cfg->bits_per_sample);
    return ESP_OK;
}

void audio_output_deinit(void)
{
    if (s_tx_chan) {
        if (s_running) {
            i2s_channel_stop(s_tx_chan);
        }
        i2s_del_channel(s_tx_chan);
        s_tx_chan = NULL;
    }
    s_initialised = false;
    s_running = false;
}

esp_err_t audio_output_start(void)
{
    if (!s_initialised || s_tx_chan == NULL) return ESP_ERR_INVALID_STATE;
    if (s_running) return ESP_OK;

    esp_err_t err = i2s_channel_start(s_tx_chan);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start I2S: %s", esp_err_to_name(err));
        return err;
    }

    s_running = true;
    s_muted = false;
    ESP_LOGI(TAG, "I2S output started");
    return ESP_OK;
}

void audio_output_stop(void)
{
    if (!s_running || s_tx_chan == NULL) return;

    /* Drain remaining DMA buffers by writing silence briefly, then stop */
    i2s_channel_stop(s_tx_chan);
    s_running = false;
    ESP_LOGI(TAG, "I2S output stopped");
}

esp_err_t audio_output_write(const uint8_t *data, size_t len, int timeout_ms)
{
    if (!s_running || s_tx_chan == NULL) return ESP_ERR_INVALID_STATE;

    if (s_muted) {
        /* Write silence instead */
        size_t remaining = len;
        while (remaining > 0) {
            size_t chunk = (remaining > sizeof(s_silence_buf)) ? sizeof(s_silence_buf) : remaining;
            size_t written = 0;
            esp_err_t err = i2s_channel_write(s_tx_chan, s_silence_buf, chunk,
                                               &written, timeout_ms / portTICK_PERIOD_MS);
            if (err != ESP_OK) return err;
            remaining -= written;
        }
        return ESP_OK;
    }

    size_t written = 0;
    esp_err_t err = i2s_channel_write(s_tx_chan, data, len, &written,
                                       timeout_ms / portTICK_PERIOD_MS);
    if (err != ESP_OK) {
        if (err == ESP_ERR_TIMEOUT) {
            s_underrun_count++;
        }
        return err;
    }
    return ESP_OK;
}

size_t audio_output_buffered_bytes(void)
{
    if (!s_running || s_tx_chan == NULL) return 0;

    size_t bytes_in_fifo = 0;
    i2s_channel_get_fmt_rate_chan(s_tx_chan, NULL, NULL);  /* placeholder */
    /* Note: ESP-IDF doesn't directly expose DMA buffer occupancy.
     * We track it approximately via write timing. */
    return bytes_in_fifo;
}

bool audio_output_is_running(void)
{
    return s_running;
}

void audio_output_set_muted(bool muted)
{
    s_muted = muted;
}

uint32_t audio_output_get_underrun_count(void)
{
    return s_underrun_count;
}

void audio_output_reset_underrun_count(void)
{
    s_underrun_count = 0;
}
