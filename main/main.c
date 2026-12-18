#include "app.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "hardware_pins.h"
#include "nvs_flash.h"
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
SemaphoreHandle_t log_file_mutex;
atomic_int mode = BOOT, action = NONE;
_Atomic uint32_t requested_at;
atomic_bool stop_audio;
static char logs[24][144];
static unsigned count, dropped;
bool exclusive(void) {
  int m = mode;
  return m == PREPARE || m == PLAYING || m == BACKUP || m == STOPPING ||
         m == RESTORE;
}
bool request(Action a) {
  if (exclusive())
    return false;
  int empty = NONE;
  if (a == PLAY || a == PLAY_BACKUP) {
    requested_at = (uint32_t)ms();
    atomic_store(&action, a);
    return true;
  }
  return atomic_compare_exchange_strong(&action, &empty, a);
}
void note(const char *fmt, ...) {
  if (count == 24) {
    dropped++;
    return;
  }
  char *line = logs[count++];
  int n = snprintf(line, 144, "%lldms ", (long long)ms());
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line + n, 144 - n, fmt, ap);
  va_end(ap);
}
void flush_logs(void) {
  if (!count && !dropped)
    return;
  xSemaphoreTake(log_file_mutex, portMAX_DELAY);
  struct stat st;
  const char *a = ROOT "/logs/log0.txt", *b = ROOT "/logs/log1.txt";
  if (sd_ok && !stat(a, &st) && st.st_size + 144 * count > 65536) {
    unlink(b);
    rename(a, b);
  }
  FILE *f = sd_ok ? fopen(a, "a") : NULL;
  for (unsigned i = 0; i < count; i++) {
    puts(logs[i]);
    if (f)
      fprintf(f, "%s\n", logs[i]);
  }
  if (dropped) {
    printf("dropped=%u\n", dropped);
    if (f)
      fprintf(f, "dropped=%u\n", dropped);
  }
  if (f)
    fclose(f);
  count = dropped = 0;
  xSemaphoreGive(log_file_mutex);
}
static void button(void *unused) {
  bool stable = true, sample = true, suppress = false;
  int64_t changed = ms(), pressed = 0;
  for (;;) {
    bool level = gpio_get_level(PLAY_KEY) != 0;
    int64_t now = ms();
    if (level != sample) {
      sample = level;
      changed = now;
    }
    if (stable != sample && now - changed >= 25) {
      stable = sample;
      if (!stable) {
        pressed = now;
        suppress = exclusive();
        if (suppress)
          stop_audio = true;
      } else if (!suppress) {
        int64_t elapsed = now - pressed;
        request(elapsed < 1500   ? PLAY
                : elapsed < 5000 ? SHOW_QR
                : elapsed < 8000 ? UPDATE
                                 : PROVISION);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
static bool bad_current;
static void persist_bad_current(void) {
  if (bad_current) {
    nvs_set_u32(nv, "badgen", catalog.gen);
    nvs_commit(nv);
  }
}
static void playback(bool backup) {
  bool setup = mode == SETUP || !*cfg.ssid;
  stop_audio = false;
  mode = PREPARE;
  int64_t began = ms();
  note("play requested");
  bool ok = false;
  if (services_stop() && sd_ok) {
    vTaskPrioritySet(NULL, 6);
    if (!backup && !stop_audio) {
      mode = PLAYING;
      draw(true);
      ok = playable_record(catalog.current) &&
           play_file(slot_path(catalog.current.slot), false);
      if (!ok && !stop_audio)
        bad_current = true;
    }
    if ((backup || !ok) && !stop_audio) {
      mode = BACKUP;
      draw(true);
      note("backup playback");
      ok = playable_record(catalog.backup) &&
           play_file(slot_path(catalog.backup.slot), false);
    }
  }
  vTaskPrioritySet(NULL, 1);
  bool error = !ok && !stop_audio;
  mode = STOPPING;
  note("session elapsed_ms=%lld", (long long)(ms() - began));
  mode = RESTORE;
  persist_bad_current();
  flush_logs();
  mode = IDLE;
#if !CONFIG_CUTTY_BENCH
  if (!services_start(setup))
    error = true;
#else
  (void)setup;
#endif
  if (error)
    mode = ERROR_STATE;
}
void mark_good(void) { bad_current = false; }
bool current_failed(void) { return bad_current; }
void app_main(void) {
  log_file_mutex = xSemaphoreCreateMutex();
  if (!log_file_mutex) {
    printf("Log mutex unavailable\n");
    return;
  }
  esp_err_t err = nvs_flash_init();
  if (err != ESP_OK || nvs_open("cutty", NVS_READWRITE, &nv) != ESP_OK) {
    printf("NVS unavailable; retaining flash. Inspect partition via USB.\n");
    return;
  }
  load_config();
  display_init();
  draw(true);
  gpio_config_t key = {.pin_bit_mask = 1ULL << PLAY_KEY,
                       .mode = GPIO_MODE_INPUT,
                       .pull_up_en = GPIO_PULLUP_ENABLE};
  gpio_config(&key);
  if (xTaskCreate(button, "button", 2304, NULL, 8, NULL) != pdPASS) {
    note("button task unavailable");
    flush_logs();
    return;
  }
  sd_ok = mount_card();
  bool codec = codec_init();
  note("boot reset=%d sd=%d codec=%d", esp_reset_reason(), sd_ok, codec);
  if (sd_ok)
    recover_catalog();
  uint32_t stored = 0;
  if (nvs_get_u32(nv, "badgen", &stored) == ESP_OK)
    bad_current = stored == catalog.gen;
  if (nvs_get_u32(nv, "checked", &stored) == ESP_OK)
    last_check = stored;
  if (nvs_get_u32(nv, "updated", &stored) == ESP_OK)
    last_update = stored;
  mode = IDLE;
#if !CONFIG_CUTTY_BENCH
  services_init();
  if (action != PLAY && action != PLAY_BACKUP && !services_start(false))
    mode = ERROR_STATE;
#else
  note("offline bench firmware: Wi-Fi disabled");
#endif
  int64_t due = 0, screen_until = 0;
  int backoff = 30;
  for (;;) {
    Action a = atomic_exchange(&action, NONE);
    if (a == NONE && settings_pending)
      a = APPLY;
    bool manual = a == UPDATE;
    if (a == PLAY || a == PLAY_BACKUP) {
      playback(a == PLAY_BACKUP);
      screen_until = ms() + 5000;
    }
    if (a == SHOW_QR) {
      mode = QR;
      screen_until = ms() + 30000;
    }
#if !CONFIG_CUTTY_BENCH
    if (a == PROVISION || a == APPLY) {
      if (services_stop()) {
        if (a == APPLY) {
          load_config();
          settings_pending = false;
        }
        mode = IDLE;
        if (!services_start(a == PROVISION))
          mode = ERROR_STATE;
      }
      due = 0;
    }
    if (a == SYNC)
      sync_clock();
#endif
    if (a == CLEAR_LOG) {
      xSemaphoreTake(log_file_mutex, portMAX_DELAY);
      unlink(ROOT "/logs/log0.txt");
      unlink(ROOT "/logs/log1.txt");
      count = dropped = 0;
      xSemaphoreGive(log_file_mutex);
    }
    if (a == REBOOT) {
      flush_logs();
      esp_restart();
    }
    services_tick();
    if ((mode == QR || mode == UPDATED || mode == ERROR_STATE) &&
        ms() >= screen_until)
      mode = IDLE;
    if (connected && sd_ok && action == NONE &&
        (manual || (ms() >= due && mode != QR))) {
      bool ok = update_feed(manual);
      if (action == NONE) {
        mode = ok ? UPDATED : ERROR_STATE;
        screen_until = ms() + (ok ? 1500 : 5000);
        due = ms() +
              (ok ? (int64_t)cfg.hours * 3600000 : (int64_t)backoff * 1000);
        backoff = ok ? 30 : (backoff >= 900 ? 1800 : backoff * 2);
        note("update %s", ok ? "complete" : "failed");
      } else {
        mode = IDLE;
        due = 0;
        note("update deferred");
      }
    }
    draw(false);
    flush_logs();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}
