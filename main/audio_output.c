#include "audio_output.h"
#include "hardware_pins.h"
#include "esp_log.h"
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "audio_output";

#define I2S_DMA_DESC_NUM    8
#define I2S_DMA_FRAME_NUM   256

static i2s_chan_handle_t s_tx_chan = NULL;
static bool s_initialised = false;
static bool s_running = false;
static bool s_muted = false;
static bool s_active_tx = false;
static uint32_t s_underrun_count = 0;
static audio_output_config_t s_config;

/* DMA tracking for underrun detection */
static volatile uint32_t s_dma_completed = 0;
static uint32_t s_dma_produced = 0;

/* Silence buffer for mute */
static uint8_t s_silence_buf[I2S_DMA_FRAME_NUM * 4];

/* I2S DMA sent callback — tracks completed frames for underrun detection */
static bool dma_sent_callback(i2s_chan_handle_t handle,
                               i2s_event_data_t *event, void *user_data)
{
    s_dma_completed += (uint32_t)event->size / 4;  /* 4 bytes per stereo frame */
    return false;  /* don't yield from ISR */
}

esp_err_t audio_output_init(const audio_output_config_t *cfg)
{
    if (s_initialised) return ESP_OK;

    memcpy(&s_config, cfg, sizeof(audio_output_config_t));

    /* Configure I2S channel */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = I2S_DMA_DESC_NUM;
    chan_cfg.dma_frame_num = I2S_DMA_FRAME_NUM;
    chan_cfg.auto_clear = true;

    esp_err_t err = i2s_new_channel(&chan_cfg, &s_tx_chan, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create I2S channel: %s", esp_err_to_name(err));
        return err;
    }

    /* Standard I2S config (Philips format) */
    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(cfg->sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_I2S_BCLK,
            .ws = PIN_I2S_LRC,
            .dout = PIN_I2S_DIN,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {0},
        },
    };

    err = i2s_channel_init_std_mode(s_tx_chan, &std_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to init I2S std mode: %s", esp_err_to_name(err));
        i2s_del_channel(s_tx_chan);
        s_tx_chan = NULL;
        return err;
    }

    /* Register DMA event callback for underrun tracking */
    i2s_event_callbacks_t callbacks = {
        .on_sent = dma_sent_callback,
    };
    i2s_channel_register_event_callback(s_tx_chan, &callbacks, NULL);

    memset(s_silence_buf, 0, sizeof(s_silence_buf));
    s_initialised = true;
    s_dma_completed = 0;
    s_dma_produced = 0;
    s_active_tx = false;

    ESP_LOGI(TAG, "I2S output initialised: %d Hz, %d ch, DMA %dx%d",
             cfg->sample_rate, cfg->channels, I2S_DMA_DESC_NUM, I2S_DMA_FRAME_NUM);
    return ESP_OK;
}

void audio_output_deinit(void)
{
    if (s_tx_chan) {
        if (s_active_tx) {
            i2s_channel_disable(s_tx_chan);
        }
        i2s_del_channel(s_tx_chan);
        s_tx_chan = NULL;
    }
    s_initialised = false;
    s_running = false;
    s_active_tx = false;
}

esp_err_t audio_output_start(void)
{
    if (!s_initialised || s_tx_chan == NULL) return ESP_ERR_INVALID_STATE;
    if (s_running) return ESP_OK;

    /* Preload DMA buffers before enabling */
    s_dma_completed = 0;
    s_dma_produced = 0;
    s_active_tx = false;

    s_running = true;
    s_muted = false;
    ESP_LOGI(TAG, "I2S output started (preload mode)");
    return ESP_OK;
}

void audio_output_stop(void)
{
    if (!s_running || s_tx_chan == NULL) return;

    if (s_active_tx) {
        i2s_channel_disable(s_tx_chan);
        s_active_tx = false;
    }
    s_running = false;
    ESP_LOGI(TAG, "I2S output stopped");
}

esp_err_t audio_output_write(const uint8_t *data, size_t len, int timeout_ms)
{
    if (!s_running || s_tx_chan == NULL) return ESP_ERR_INVALID_STATE;

    if (s_muted) {
        /* Write silence instead */
        const uint8_t *silence = s_silence_buf;
        size_t silence_len = sizeof(s_silence_buf);
        size_t remaining = len;
        while (remaining > 0) {
            size_t chunk = (remaining > silence_len) ? silence_len : remaining;
            size_t written = 0;
            if (!s_active_tx) {
                /* Preload first */
                if (i2s_channel_preload_data(s_tx_chan, silence, chunk, &written) != ESP_OK)
                    return ESP_FAIL;
                s_dma_produced += written / 4;
                if (s_dma_produced >= 2048 || written < chunk) {
                    if (i2s_channel_enable(s_tx_chan) != ESP_OK) return ESP_FAIL;
                    s_active_tx = true;
                }
            } else {
                if (i2s_channel_write(s_tx_chan, silence, chunk, &written,
                                      timeout_ms / portTICK_PERIOD_MS) != ESP_OK)
                    return ESP_FAIL;
                s_dma_produced += written / 4;
            }
            remaining -= written;
        }
        return ESP_OK;
    }

    size_t written_total = 0;
    const uint8_t *ptr = data;
    size_t remaining = len;

    while (remaining > 0) {
        size_t written = 0;

        if (!s_active_tx) {
            /* Preload DMA buffers before first enable */
            if (i2s_channel_preload_data(s_tx_chan, ptr, remaining, &written) != ESP_OK) {
                ESP_LOGE(TAG, "I2S preload failed");
                return ESP_FAIL;
            }
            s_dma_produced += written / 4;
            ptr += written;
            remaining -= written;
            written_total += written;

            /* Enable TX once enough data is buffered */
            if (s_dma_produced >= 2048 || written < remaining + written) {
                if (i2s_channel_enable(s_tx_chan) != ESP_OK) {
                    ESP_LOGE(TAG, "I2S enable failed");
                    return ESP_FAIL;
                }
                s_active_tx = true;
            }
        } else {
            esp_err_t err = i2s_channel_write(s_tx_chan, ptr, remaining, &written,
                                               timeout_ms / portTICK_PERIOD_MS);
            if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
                ESP_LOGE(TAG, "I2S write failed: %s", esp_err_to_name(err));
                return err;
            }
            if (err == ESP_ERR_TIMEOUT) {
                s_underrun_count++;
            }
            s_dma_produced += written / 4;
            ptr += written;
            remaining -= written;
            written_total += written;
        }

        /* Track queue depth for underrun estimation */
        uint32_t played = s_dma_completed;
        if (played > s_dma_produced) {
            /* DMA consumed more than produced — underrun */
            s_underrun_count += (played - s_dma_produced);
            s_dma_produced = played;
        }
    }

    return ESP_OK;
}

size_t audio_output_buffered_bytes(void)
{
    if (!s_running || s_tx_chan == NULL) return 0;
    if (s_dma_produced < s_dma_completed) return 0;
    return (s_dma_produced - s_dma_completed) * 4;  /* 4 bytes per stereo frame */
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
