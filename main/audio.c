#include "app.h"
#include "driver/i2s_std.h"
#include "esp_audio_dec_default.h"
#include "esp_audio_simple_dec.h"
#include "esp_audio_simple_dec_default.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "hardware_pins.h"
#include "impl/esp_m4a_dec.h"
#include "mp4.h"
#include <stdlib.h>
#include <string.h>
Metrics metrics;
static bool ready;
bool codec_init(void) {
  if (esp_audio_dec_register_default() != ESP_AUDIO_ERR_OK)
    return false;
  if (esp_audio_simple_dec_register_default() != ESP_AUDIO_ERR_OK)
    return false;
  esp_m4a_dec_cfg_t opts = {.aac_plus_enable = true};
  esp_audio_simple_dec_cfg_t cfg = {.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_M4A,
                                    .dec_cfg = &opts,
                                    .cfg_size = sizeof(opts)};
  esp_audio_simple_dec_handle_t handle = NULL;
  ready = esp_audio_simple_dec_open(&cfg, &handle) == ESP_AUDIO_ERR_OK;
  if (handle)
    esp_audio_simple_dec_close(handle);
  return ready;
}
// DMA demand estimate. Some descriptors may contain startup/tail padding.
static volatile uint32_t completed;
static uint32_t produced;
static bool active_tx;
static bool dma_sent(i2s_chan_handle_t h, i2s_event_data_t *event, void *ctx) {
  completed += (uint32_t)event->size / 4;
  return false;
}
static bool start_tx(i2s_chan_handle_t *tx, int hz) {
  i2s_chan_config_t chan =
      I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.dma_desc_num = 8;
  chan.dma_frame_num = 256;
  chan.auto_clear = true;
  i2s_std_config_t std = {.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(hz),
                          .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                              I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
                          .gpio_cfg = {.mclk = I2S_GPIO_UNUSED,
                                       .bclk = AMP_BCLK,
                                       .ws = AMP_LRCLK,
                                       .dout = AMP_DIN,
                                       .din = I2S_GPIO_UNUSED}};
  completed = 0;
  produced = 0;
  active_tx = false;
  i2s_event_callbacks_t callbacks = {.on_sent = dma_sent};
  return i2s_new_channel(&chan, tx, NULL) == ESP_OK &&
         i2s_channel_init_std_mode(*tx, &std) == ESP_OK &&
         i2s_channel_register_event_callback(*tx, &callbacks, NULL) == ESP_OK;
}
static bool render_pcm(i2s_chan_handle_t tx, const int16_t *pcm, int frames,
                       int channels) {
  int16_t stereo[512];
  while (frames > 0 && !stop_audio) {
    int n = frames > 256 ? 256 : frames;
    for (int i = 0; i < n; i++, pcm += channels) {
      int32_t v = pcm[0];
      if (channels == 2)
        v = (v + pcm[1]) / 2;
      stereo[2 * i] = stereo[2 * i + 1] = (int16_t)v;
    }
    size_t sent = 0;
    if (!active_tx) {
      if (i2s_channel_preload_data(tx, stereo, 4 * n, &sent) != ESP_OK)
        return false;
      produced += sent / 4;
      if (produced >= 2048 || sent < 4 * n) {
        if (i2s_channel_enable(tx) != ESP_OK)
          return false;
        active_tx = true;
      }
    }
    size_t rest = 4 * n - sent;
    if (rest) {
      uint32_t played = completed;
      if (played > produced) {
        metrics.starved_frames += played - produced;
        produced = played;
      }
      uint32_t queued = produced - played;
      if (queued < metrics.min_queue_frames)
        metrics.min_queue_frames = queued;
      size_t written = 0;
      int64_t write_deadline = ms() + 1000;
      while (written < rest && !stop_audio) {
        size_t part = 0;
        esp_err_t rc = i2s_channel_write(tx, (char *)stereo + sent + written,
                                         rest - written, &part, 10);
        written += part;
        produced += part / 4;
        if (rc != ESP_OK && rc != ESP_ERR_TIMEOUT)
          return false;
        if (rc == ESP_ERR_TIMEOUT) {
          metrics.write_timeouts++;
          if (ms() > write_deadline)
            return false;
        }
        esp_task_wdt_reset();
      }
    }
    frames -= n;
    metrics.frames += n;
  }
  return true;
}
bool play_file(const char *path, bool probe) {
  if (!ready || !path)
    return false;
  FILE *f = fopen(path, "rb");
  if (!f)
    return false;
  bool ok = false, got_pcm = false;
  esp_audio_simple_dec_handle_t dec = NULL;
  i2s_chan_handle_t tx = NULL;
  uint8_t *buf = NULL, *pcm = NULL;
  int rate = 0, channels = 0;
  unsigned probe_frames = 0;
  bool watched = esp_task_wdt_add(NULL) == ESP_OK;
  int64_t yield_at = ms();

  if (!probe) {
    memset(&metrics, 0, sizeof(metrics));
    metrics.min_queue_frames = 2048;
  }
  uint32_t duration = 0;
  if (!mp4_info(f, &duration) || fseek(f, 0, SEEK_END))
    goto done;
  long remaining = ftell(f);
  rewind(f);
  esp_m4a_dec_cfg_t m4a = {.aac_plus_enable = true};
  esp_audio_simple_dec_cfg_t config = {.dec_type =
                                           ESP_AUDIO_SIMPLE_DEC_TYPE_M4A,
                                       .dec_cfg = &m4a,
                                       .cfg_size = sizeof(m4a)};
  buf = malloc(4096);
  pcm = malloc(16384);
  if (!buf || !pcm ||
      esp_audio_simple_dec_open(&config, &dec) != ESP_AUDIO_ERR_OK)
    goto done;
  while (remaining > 0) {
    if (probe ? (mode != BOOT && action != NONE) : stop_audio)
      goto done;
    size_t n = remaining > 4096 ? 4096 : (size_t)remaining;
    int64_t us = esp_timer_get_time();
    if (fread(buf, 1, n, f) != n)
      goto done;
    uint32_t read_us = esp_timer_get_time() - us;
    if (!probe && read_us > metrics.max_read_us)
      metrics.max_read_us = read_us;
    remaining -= n;
    esp_audio_simple_dec_raw_t raw = {
        .buffer = buf, .len = n, .eos = remaining == 0};
    unsigned stalled = 0;
    while (raw.len) {
      if (probe ? (mode != BOOT && action != NONE) : stop_audio)
        goto done;
      esp_audio_simple_dec_out_t out = {.buffer = pcm, .len = 16384};
      raw.consumed = 0;
      us = esp_timer_get_time();
      int err = esp_audio_simple_dec_process(dec, &raw, &out);
      if (!probe)
        metrics.decode_us += esp_timer_get_time() - us;
      if (err != ESP_AUDIO_ERR_OK || raw.consumed > raw.len ||
          out.decoded_size > 16384)
        goto done;
      if (watched)
        esp_task_wdt_reset();
      if (ms() - yield_at >= 10) {
        vTaskDelay(1);
        yield_at = ms();
      }
      if (raw.consumed)
        stalled = 0;
      else if (!out.decoded_size || ++stalled > 16)
        goto done;
      raw.buffer += raw.consumed;
      raw.len -= raw.consumed;
      if (!out.decoded_size)
        continue;
      if (!got_pcm) {
        esp_audio_simple_dec_info_t info = {0};
        if (esp_audio_simple_dec_get_info(dec, &info) != ESP_AUDIO_ERR_OK ||
            info.bits_per_sample != 16 || info.channel < 1 ||
            info.channel > 2 || info.sample_rate < 8000 ||
            info.sample_rate > 96000)
          goto done;
        rate = info.sample_rate;
        channels = info.channel;
        got_pcm = true;
        if (!probe && !start_tx(&tx, rate))
          goto done;
        if (!probe)
          metrics.first_ms = (uint32_t)ms() - requested_at;
      }
      if (out.decoded_size % (2 * channels))
        goto done;
      if (probe) {
        if (++probe_frames >= 8) {
          ok = true;
          goto done;
        }
        continue;
      }
      if (out.decoded_size > metrics.peak_pcm)
        metrics.peak_pcm = out.decoded_size;
      if (!render_pcm(tx, (int16_t *)pcm, out.decoded_size / (2 * channels),
                      channels))
        goto done;
      draw(false);
    }
    if (!got_pcm)
      vTaskDelay(1);
  }
  ok = got_pcm &&
       (probe || !duration || metrics.frames * 1000 / rate + 1000 >= duration);
  // Let the final eight descriptors drain. Poll stop while draining.
  if (tx && ok) {
    if (!active_tx) {
      if (i2s_channel_enable(tx) != ESP_OK) {
        ok = false;
        goto done;
      }
      active_tx = true;
    }
    int64_t until = ms() + 2048000 / rate + 2;
    while (!stop_audio && ms() < until)
      vTaskDelay(pdMS_TO_TICKS(2));
  }
done:
  if (watched)
    esp_task_wdt_delete(NULL);
  if (tx) {
    if (active_tx)
      i2s_channel_disable(tx);
    i2s_del_channel(tx);
  }
  if (dec)
    esp_audio_simple_dec_close(dec);
  free(pcm);
  free(buf);
  fclose(f);
  if (!probe) {
    note("rate=%d channels=%d starved_est=%lu write_timeouts=%lu pcm_peak=%lu",
         rate, channels, (unsigned long)metrics.starved_frames,
         (unsigned long)metrics.write_timeouts,
         (unsigned long)metrics.peak_pcm);
    metrics.min_heap = esp_get_minimum_free_heap_size();
    note("audio %s frames=%llu decoder_us=%llu sd_max_us=%lu first_pcm_ms=%lu "
         "heap_min=%lu",
         stop_audio ? "stop"
         : ok       ? "end"
                    : "error",
         (unsigned long long)metrics.frames,
         (unsigned long long)metrics.decode_us,
         (unsigned long)metrics.max_read_us, (unsigned long)metrics.first_ms,
         (unsigned long)metrics.min_heap);
  }
  return ok;
}
