#pragma once
#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#define ROOT "/sd"
#define FEED "https://feeds.bbcsoundsrss.media/ShippingForecast.rss"
typedef enum {
  BOOT,
  SETUP,
  IDLE,
  CHECK,
  DOWNLOAD,
  VALIDATE,
  PROMOTE,
  QR,
  PREPARE,
  PLAYING,
  BACKUP,
  STOPPING,
  RESTORE,
  ERROR_STATE,
  UPDATED
} Mode;
typedef enum {
  NONE,
  PLAY,
  PLAY_BACKUP,
  UPDATE,
  SHOW_QR,
  PROVISION,
  APPLY,
  SYNC,
  REBOOT,
  CLEAR_LOG
} Action;
typedef struct {
  char ssid[33], pass[65], feed[512], tz[80];
  int hours, light;
} Config;
#include "records.h"
typedef struct {
  uint64_t frames, decode_us;
  uint32_t max_read_us, first_ms, write_timeouts, min_heap, peak_pcm,
      starved_frames, min_queue_frames;
} Metrics;
extern SemaphoreHandle_t log_file_mutex;
extern Config cfg;
extern Catalog catalog;
extern Metrics metrics;
extern nvs_handle_t nv;
extern atomic_int mode, action;
extern _Atomic uint32_t requested_at;
extern atomic_bool stop_audio, connected;
extern bool sd_ok;
extern char admin_key[33], setup_name[32];
extern _Atomic uint32_t last_check, last_update, last_sync;
static inline int64_t ms(void) { return esp_timer_get_time() / 1000; }
bool exclusive(void);
bool request(Action a);
void note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void flush_logs(void);
bool mount_card(void);
uint64_t sd_free(void);
const char *slot_path(int n);
bool inspect_mp4(FILE *fp);
void recover_catalog(void);
bool publish(Record *r);
bool playable_record(Record r);
bool play_file(const char *path, bool probe);
bool codec_init(void);
void display_init(void);
void draw(bool force);
void services_init(void);
bool services_start(bool setup);
bool services_stop(void);
void services_tick(void);
void sync_clock(void);
void web_start(void);
void web_stop(void);
bool update_feed(bool manual);
bool https_url(const char *s);
void load_config(void);
bool save_config(const Config *c);
extern atomic_bool settings_pending;
bool current_failed(void);
void mark_good(void);
void catalog_snapshot(Catalog *dest);
