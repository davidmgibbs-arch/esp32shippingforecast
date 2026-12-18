#include "app.h"
#include "bootloader_random.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "mdns.h"
#include <stdlib.h>
#include <string.h>
Config cfg;
nvs_handle_t nv;
char admin_key[33], setup_name[32];
atomic_bool connected;
_Atomic uint32_t last_check, last_update, last_sync;
static atomic_bool got_ip_event, synced;
static bool driver, started, ap_active, mdns_active, ntp;
static int64_t retry_at, ap_end;
static int backoff;
void load_config(void) {
  Config defaults = {.feed = FEED,
                     .tz = "CET-1CEST,M3.5.0/2,M10.5.0/3",
                     .hours = 3,
                     .light = 96};
  size_t n = sizeof(cfg);
  if (nvs_get_blob(nv, "config", &cfg, &n) != ESP_OK || n != sizeof(cfg))
    cfg = defaults;
  if (!memchr(cfg.ssid, 0, sizeof(cfg.ssid)) ||
      !memchr(cfg.pass, 0, sizeof(cfg.pass)) ||
      !memchr(cfg.feed, 0, sizeof(cfg.feed)) ||
      !memchr(cfg.tz, 0, sizeof(cfg.tz)) || cfg.hours < 1 || cfg.hours > 168 ||
      cfg.light < 0 || cfg.light > 255)
    cfg = defaults;
  if (!https_url(cfg.feed) || (strlen(cfg.pass) > 0 && strlen(cfg.pass) < 8) ||
      strlen(cfg.pass) > 63)
    cfg = defaults;
  setenv("TZ", cfg.tz, 1);
  tzset();
}
atomic_bool settings_pending;
bool save_config(const Config *c) {
  if (nvs_set_blob(nv, "config", c, sizeof(*c)) != ESP_OK ||
      nvs_commit(nv) != ESP_OK)
    return false;
  return true;
}
static void network_event(void *p, esp_event_base_t base, int32_t id,
                          void *data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    connected = true;
    got_ip_event = true;
  }
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED)
    connected = false;
}
static void on_sync(struct timeval *t) { synced = true; }
void sync_clock(void) {
  if (!connected)
    return;
  if (ntp)
    esp_sntp_stop();
  esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_set_time_sync_notification_cb(on_sync);
  esp_sntp_set_sync_interval(21600000);
  esp_sntp_init();
  ntp = true;
}
void services_init(void) {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  snprintf(setup_name, sizeof(setup_name), "CuttySark-Setup-%02X%02X", mac[4],
           mac[5]);
  size_t len = sizeof(admin_key);
  if (nvs_get_str(nv, "admin", admin_key, &len) != ESP_OK || len != 33) {
    uint8_t random[16];
    bootloader_random_enable();
    esp_fill_random(random, sizeof(random));
    bootloader_random_disable();
    for (int i = 0; i < 16; i++)
      snprintf(admin_key + 2 * i, 3, "%02x", random[i]);
    if (nvs_set_str(nv, "admin", admin_key) != ESP_OK ||
        nvs_commit(nv) != ESP_OK)
      admin_key[0] = 0;
  }
  // Physical USB console only. This line never enters application log files.
  if (*admin_key)
    printf("\nCutty Sark local access key (private USB console): %s\n",
           admin_key);
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  esp_netif_create_default_wifi_sta();
  esp_netif_create_default_wifi_ap();
  ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                             network_event, NULL));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                             network_event, NULL));
}
bool services_stop(void) {
  web_stop();
  if (mdns_active) {
    mdns_free();
    mdns_active = false;
  }
  if (ntp) {
    esp_sntp_stop();
    ntp = false;
  }
  if (started) {
    if (esp_wifi_stop() != ESP_OK)
      return false;
    started = false;
  }
  if (driver) {
    if (esp_wifi_deinit() != ESP_OK)
      return false;
    driver = false;
  }
  connected = false;
  got_ip_event = false;
  ap_active = false;
  return true;
}
bool services_start(bool setup) {
  if (!*admin_key || driver)
    return false;
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&init) != ESP_OK)
    return false;
  driver = true;
  wifi_config_t conf = {0};
  bool ap = setup || !*cfg.ssid;
  if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK)
    goto fail;
  if (ap) {
    strcpy((char *)conf.ap.ssid, setup_name);
    strcpy((char *)conf.ap.password, admin_key);
    conf.ap.authmode = WIFI_AUTH_WPA2_PSK;
    conf.ap.max_connection = 2;
    conf.ap.channel = 1;
  } else {
    memcpy(conf.sta.ssid, cfg.ssid, strlen(cfg.ssid));
    memcpy(conf.sta.password, cfg.pass, strlen(cfg.pass));
  }
  if (esp_wifi_set_mode(ap ? WIFI_MODE_AP : WIFI_MODE_STA) != ESP_OK ||
      esp_wifi_set_config(ap ? WIFI_IF_AP : WIFI_IF_STA, &conf) != ESP_OK ||
      esp_wifi_start() != ESP_OK)
    goto fail;
  started = true;
  ap_active = ap;
  backoff = 1;
  retry_at = 0;
  if (ap) {
    mode = SETUP;
    ap_end = ms() + 600000;
    web_start();
    note("setup AP active for ten minutes");
  }
  return true;
fail:
  services_stop();
  return false;
}
void services_tick(void) {
  if (ap_active && ms() >= ap_end) {
    services_stop();
    mode = IDLE;
    if (*cfg.ssid)
      services_start(false);
    return;
  }
  if (!driver || ap_active)
    return;
  if (atomic_exchange(&got_ip_event, false) && connected) {
    backoff = 1;
    sync_clock();
    web_start();
    if (!mdns_active && mdns_init() == ESP_OK) {
      mdns_active = true;
      mdns_hostname_set("cs");
      mdns_service_add("Cutty Sark", "_http", "_tcp", 80, NULL, 0);
    }
    esp_netif_ip_info_t ip;
    esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"), &ip);
    note("Wi-Fi address " IPSTR, IP2STR(&ip.ip));
  }
  if (!connected && ms() >= retry_at) {
    esp_wifi_connect();
    retry_at = ms() + backoff * 1000;
    backoff = backoff < 30 ? backoff * 2 : 60;
  }
  if (atomic_exchange(&synced, false)) {
    last_sync = time(NULL);
    note("clock synchronised");
  }
}
