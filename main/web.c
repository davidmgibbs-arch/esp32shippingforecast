#include "app.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_system.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
static httpd_handle_t server;
static const char *names[] = {"Boot",
                              "Wi-Fi setup",
                              "Idle",
                              "Checking RSS",
                              "Downloading",
                              "Validating",
                              "Promoting",
                              "QR code",
                              "Preparing playback",
                              "Playing",
                              "Playing backup",
                              "Stopping",
                              "Restoring Wi-Fi",
                              "Error",
                              "Checked"};
static esp_err_t fail(httpd_req_t *r, const char *status, const char *msg) {
  httpd_resp_set_status(r, status);
  return httpd_resp_sendstr(r, msg);
}
static bool auth(httpd_req_t *r) {
  char buf[33];
  if (!*admin_key ||
      httpd_req_get_hdr_value_str(r, "X-Device-Key", buf, sizeof(buf)) !=
          ESP_OK ||
      strlen(buf) != 32)
    return false;
  unsigned diff = 0;
  for (int i = 0; i < 32; i++)
    diff |= buf[i] ^ admin_key[i];
  return !diff;
}
static void add_record(cJSON *obj, const char *key, Record *rec) {
  cJSON *r = cJSON_AddObjectToObject(obj, key);
  if (!r)
    return;
  cJSON_AddStringToObject(r, "title", rec->title);
  cJSON_AddStringToObject(r, "date", rec->date);
  cJSON_AddNumberToObject(r, "durationMs", rec->duration_ms);
  cJSON_AddNumberToObject(r, "bytes", rec->size);
  cJSON_AddBoolToObject(r, "available", playable_record(*rec));
}
static esp_err_t status(httpd_req_t *r) {
  cJSON *j = cJSON_CreateObject();
  if (!j)
    return ESP_ERR_NO_MEM;
  Catalog snap;
  catalog_snapshot(&snap);
  add_record(j, "current", &snap.current);
  add_record(j, "backup", &snap.backup);
  cJSON_AddStringToObject(j, "mode", names[atomic_load(&mode)]);
  cJSON_AddStringToObject(j, "firmware", esp_app_get_description()->version);
  cJSON_AddStringToObject(j, "chip", "ESP32-C3");
  cJSON_AddNumberToObject(j, "uptimeSeconds", ms() / 1000);
  cJSON_AddNumberToObject(j, "heapBytes", esp_get_free_heap_size());
  cJSON_AddNumberToObject(j, "minimumHeapBytes",
                          esp_get_minimum_free_heap_size());
  cJSON_AddBoolToObject(j, "sdMounted", sd_ok);
  cJSON_AddNumberToObject(j, "sdFreeBytes", sd_free());
  cJSON_AddBoolToObject(j, "wifiConnected", connected);
  esp_netif_ip_info_t ip = {0};
  esp_netif_t *net = esp_netif_get_handle_from_ifkey(connected ? "WIFI_STA_DEF"
                                                               : "WIFI_AP_DEF");
  char addr[20];
  if (net && esp_netif_get_ip_info(net, &ip) == ESP_OK) {
    snprintf(addr, sizeof(addr), IPSTR, IP2STR(&ip.ip));
    cJSON_AddStringToObject(j, "address", addr);
  }
  cJSON_AddNumberToObject(j, "lastCheck", last_check);
  cJSON_AddNumberToObject(j, "lastUpdate", last_update);
  cJSON_AddNumberToObject(j, "lastTimeSync", last_sync);
  cJSON_AddStringToObject(j, "feed", cfg.feed);
  cJSON_AddNumberToObject(j, "hours", cfg.hours);
  cJSON_AddNumberToObject(j, "brightness", cfg.light);
  cJSON_AddStringToObject(j, "timezone", cfg.tz);
  cJSON_AddNumberToObject(j, "lastDecoderMicroseconds", metrics.decode_us);
  cJSON_AddNumberToObject(j, "lastFrames", metrics.frames);
  cJSON_AddNumberToObject(j, "peakPcmBlockBytes", metrics.peak_pcm);
  cJSON_AddNumberToObject(j, "maxSdReadMicroseconds", metrics.max_read_us);
  cJSON_AddNumberToObject(j, "firstPcmMilliseconds", metrics.first_ms);
  cJSON_AddNumberToObject(j, "i2sWriteTimeouts", metrics.write_timeouts);
  cJSON_AddNumberToObject(j, "minimumEstimatedQueuedFrames",
                          metrics.min_queue_frames);
  cJSON_AddNumberToObject(j, "estimatedStarvedFrames", metrics.starved_frames);
  char *json = cJSON_PrintUnformatted(j);
  cJSON_Delete(j);
  if (!json)
    return ESP_ERR_NO_MEM;
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  esp_err_t rc = httpd_resp_sendstr(r, json);
  cJSON_free(json);
  return rc;
}
static esp_err_t sendfile(httpd_req_t *r, const char *path, const char *type) {
  bool is_log = strstr(path, "/logs/") != NULL;
  if (is_log)
    xSemaphoreTake(log_file_mutex, portMAX_DELAY);
  FILE *f = fopen(path, "rb");
  if (!f) {
    if (is_log)
      xSemaphoreGive(log_file_mutex);
    return fail(r, "404 Not Found", "File missing on microSD");
  }
  httpd_resp_set_type(r, type);
  if (!strcmp(type, "image/png"))
    httpd_resp_set_hdr(r, "Cache-Control", "public, max-age=86400");
  char buf[1536];
  size_t n;
  esp_err_t err = ESP_OK;
  while (!exclusive() && action != PLAY && action != PLAY_BACKUP &&
         (n = fread(buf, 1, sizeof(buf), f)) > 0)
    if ((err = httpd_resp_send_chunk(r, buf, n)) != ESP_OK)
      break;
  if (ferror(f) || exclusive() || action == PLAY || action == PLAY_BACKUP)
    err = ESP_FAIL;
  fclose(f);
  if (is_log)
    xSemaphoreGive(log_file_mutex);
  return err == ESP_OK ? httpd_resp_send_chunk(r, NULL, 0) : err;
}
static const char recovery_page[] =
    "<!doctype html><meta name=viewport "
    "content='width=device-width,initial-scale=1'><title>Cutty Sark "
    "setup</title>"
    "<h1>Cutty Sark setup</h1><p>Install the SD web assets for the full "
    "player. Enter the access key from the USB console.</p>"
    "<form id=f><label>Device key <input id=k type=password "
    "required></label><p><label>Wi-Fi SSID <input id=s maxlength=32 "
    "required></label></p>"
    "<label>Wi-Fi password <input id=p type=password "
    "maxlength=63></label><p><button>Save Wi-Fi</button></p></form><output "
    "id=o></output>"
    "<script>f.onsubmit=async e=>{e.preventDefault();try{let r=await "
    "fetch('/api/"
    "settings',{method:'POST',headers:{'X-Device-Key':k.value,'Content-Type':'"
    "application/json'},"
    "body:JSON.stringify({ssid:s.value,password:p.value})});o.textContent="
    "await r.text()}catch(e){o.textContent='Reconnect to your home "
    "network.'}}</script>";
static esp_err_t get(httpd_req_t *r) {
  const char *u = r->uri;
  if (!strcmp(u, "/api/status"))
    return status(r);
  if (!strcmp(u, "/api/log") || !strcmp(u, "/api/previous-log")) {
    if (!auth(r))
      return fail(r, "403 Forbidden", "Device key required");
    return sendfile(r,
                    !strcmp(u, "/api/log") ? ROOT "/logs/log0.txt"
                                           : ROOT "/logs/log1.txt",
                    "text/plain");
  }
  if (!strcmp(u, "/") || !strcmp(u, "/index.html")) {
    FILE *f = fopen(ROOT "/www/index.html", "r");
    if (!f) {
      httpd_resp_set_type(r, "text/html");
      return httpd_resp_sendstr(r, recovery_page);
    }
    fclose(f);
    return sendfile(r, ROOT "/www/index.html", "text/html");
  }
  if (!strcmp(u, "/map-credit.txt"))
    return sendfile(r, ROOT "/www/map-credit.txt", "text/plain");
  if (!strcmp(u, "/style.css"))
    return sendfile(r, ROOT "/www/style.css", "text/css");
  if (!strcmp(u, "/app.js"))
    return sendfile(r, ROOT "/www/app.js", "text/javascript");
  if (!strcmp(u, "/shipping-areas.png"))
    return sendfile(r, ROOT "/www/shipping-areas.png", "image/png");
  return fail(r, "404 Not Found", "Unknown resource");
}
static bool field(cJSON *j, const char *key, char *dst, size_t cap) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
  if (!v)
    return true;
  if (!cJSON_IsString(v) || strlen(v->valuestring) >= cap)
    return false;
  strcpy(dst, v->valuestring);
  return true;
}
static bool number(cJSON *j, const char *key, int *out, int lo, int hi) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
  if (!v)
    return true;
  if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint || v->valueint < lo ||
      v->valueint > hi)
    return false;
  *out = v->valueint;
  return true;
}
static bool configure(cJSON *j) {
  Config next = cfg;
  if (!field(j, "feed", next.feed, sizeof(next.feed)) ||
      !https_url(next.feed) ||
      !field(j, "ssid", next.ssid, sizeof(next.ssid)) ||
      !field(j, "password", next.pass, sizeof(next.pass)) ||
      !field(j, "timezone", next.tz, sizeof(next.tz)) ||
      !number(j, "brightness", &next.light, 0, 255) ||
      !number(j, "hours", &next.hours, 1, 168))
    return false;
  if (*next.pass && (strlen(next.pass) < 8 || strlen(next.pass) > 63))
    return false;
  if (strcmp(next.tz, "CET-1CEST,M3.5.0/2,M10.5.0/3") &&
      strcmp(next.tz, "UTC0") && strcmp(next.tz, "GMT0BST,M3.5.0/1,M10.5.0/2"))
    return false;
  return save_config(&next);
}
static esp_err_t post(httpd_req_t *r) {
  if (!auth(r))
    return fail(r, "403 Forbidden", "Incorrect device key");
  if (exclusive() || action != NONE)
    return fail(r, "409 Conflict", "Device busy");
  if (r->content_len < 1 || r->content_len > 1536)
    return fail(r, "400 Bad Request", "Invalid body size");
  char body[1537];
  size_t got = 0;
  int64_t deadline = ms() + 3000;
  while (got < r->content_len) {
    if (ms() > deadline || exclusive() || action != NONE)
      return ESP_FAIL;
    int n = httpd_req_recv(r, body + got, r->content_len - got);
    if (n <= 0)
      return ESP_FAIL;
    got += n;
  }
  body[got] = 0;
  cJSON *j = cJSON_ParseWithOpts(body, NULL, 1);
  if (!cJSON_IsObject(j)) {
    cJSON_Delete(j);
    return fail(r, "400 Bad Request", "Invalid JSON");
  }
  Action a = NONE;
  if (!strcmp(r->uri, "/api/settings") && configure(j))
    a = APPLY;
  if (!strcmp(r->uri, "/api/action")) {
    cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "action");
    static const struct {
      const char *key;
      Action act;
    } keys[] = {{"play", PLAY},       {"backup", PLAY_BACKUP},
                {"update", UPDATE},   {"sync", SYNC},
                {"setup", PROVISION}, {"restart", REBOOT},
                {"clear", CLEAR_LOG}, {"qr", SHOW_QR}};
    if (cJSON_IsString(v))
      for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (!strcmp(keys[i].key, v->valuestring))
          a = keys[i].act;
  }
  cJSON_Delete(j);
  if (a == NONE)
    return fail(r, "400 Bad Request", "Unsupported action or invalid settings");
  httpd_resp_set_status(r, "202 Accepted");
  esp_err_t rc =
      httpd_resp_sendstr(r, (a == PLAY || a == PLAY_BACKUP)
                                ? "Playback requested. Wi-Fi will disconnect."
                                : "Request accepted.");
  if (a == APPLY)
    settings_pending = true;
  else if (rc == ESP_OK)
    request(a);
  return rc;
}
void web_start(void) {
  if (server)
    return;
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.uri_match_fn = httpd_uri_match_wildcard;
  c.stack_size = 9216;
  c.max_open_sockets = 3;
  c.lru_purge_enable = true;
  c.send_wait_timeout = 1;
  c.recv_wait_timeout = 1;
  if (httpd_start(&server, &c) != ESP_OK) {
    server = NULL;
    note("HTTP startup failed");
    return;
  }
  httpd_uri_t a = {.uri = "/*", .method = HTTP_GET, .handler = get},
              b = {.uri = "/api/*", .method = HTTP_POST, .handler = post};
  if (httpd_register_uri_handler(server, &a) != ESP_OK ||
      httpd_register_uri_handler(server, &b) != ESP_OK)
    web_stop();
}
void web_stop(void) {
  if (server) {
    httpd_stop(server);
    server = NULL;
  }
}
