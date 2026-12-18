#include "app.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "mp4.h"
#include "rss.h"
#include <unistd.h>
#define MAX_AUDIO (64U * 1024 * 1024)
#define MAX_FEED (512U * 1024)
bool https_url(const char *s) { return https_url_impl(s); }
static int redirect_header(esp_http_client_event_t *e) {
  if (e->event_id == HTTP_EVENT_ON_HEADER &&
      !strcasecmp(e->header_key, "Location")) {
    char *dst = e->user_data;
    size_t n = strlen(e->header_value);
    if (n < 1024)
      memcpy(dst, e->header_value, n + 1);
  }
  return ESP_OK;
}
static bool receive(const char *url, Feed *feed, FILE *out, uint32_t limit,
                    int64_t expected, uint32_t *size) {
  char location[1024], address[1024];
  strlcpy(address, url, sizeof(address));
  for (int hops = 0; hops <= 4 && action == NONE; hops++) {
    location[0] = 0;
    esp_http_client_config_t conf = {.url = address,
                                     .crt_bundle_attach = esp_crt_bundle_attach,
                                     .timeout_ms = 2500,
                                     .disable_auto_redirect = true,
                                     .event_handler = redirect_header,
                                     .user_data = location};
    esp_http_client_handle_t h = esp_http_client_init(&conf);
    if (!h)
      return false;
    bool ok = false, again = false;
    int64_t length = -1;
    if (esp_http_client_open(h, 0) != ESP_OK)
      goto close;
    length = esp_http_client_fetch_headers(h);
    int status = esp_http_client_get_status_code(h);
    if (status == 301 || status == 302 || status == 303 || status == 307 ||
        status == 308) {
      if (location[0] == '/' && location[1] != '/') {
        char *end = strpbrk(address + 8, "/?");
        size_t hostlen = end ? (size_t)(end - address) : strlen(address);
        if (hostlen + strlen(location) < sizeof(address)) {
          strcpy(address + hostlen, location);
          again = https_url(address);
        }
      } else if (https_url(location)) {
        strcpy(address, location);
        again = true;
      }
      goto close;
    }
    if (status != 200 || length > (int64_t)limit ||
        (length > 0 && expected > 0 && length != expected))
      goto close;
    uint32_t total = 0;
    char data[2048];
    while (action == NONE) {
      int n = esp_http_client_read(h, data, sizeof(data));
      if (n < 0)
        break;
      if (!n) {
        bool framed = length > 0 || esp_http_client_is_chunked_response(h);
        ok = total > 0 &&
             (!framed || esp_http_client_is_complete_data_received(h)) &&
             (length <= 0 || length == total) &&
             (expected <= 0 || expected == total);
        if (feed && ok)
          ok = XML_Parse(feed->parser, "", 0, 1) == XML_STATUS_OK;
        if (ok)
          *size = total;
        break;
      }
      if ((uint32_t)n > limit - total)
        break;
      total += n;
      if (feed) {
        if (XML_Parse(feed->parser, data, n, 0) != XML_STATUS_OK ||
            (int64_t)total - XML_GetCurrentByteIndex(feed->parser) > 16384)
          break;
      } else if (fwrite(data, 1, n, out) != (size_t)n)
        break;
    }
  close:
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    if (!again)
      return ok;
  }
  return false;
}
static void reject(const char *id) {
  if (nvs_set_str(nv, "rejected", id) == ESP_OK)
    nvs_commit(nv);
}
bool update_feed(bool manual) {
  if (!sd_ok || !connected || time(NULL) < 1609459200)
    return false;
  mode = CHECK;
  draw(true);
  note("checking feed");
  Feed *feed = calloc(1, sizeof(*feed));
  uint32_t bytes = 0;
  bool ok = false;
  if (!feed)
    return false;
  if (!rss_init(feed) || !receive(cfg.feed, feed, NULL, MAX_FEED, 0, &bytes) ||
      !*feed->best.url)
    goto done;
  XML_ParserFree(feed->parser);
  feed->parser = NULL;
  last_check = time(NULL);
  nvs_set_u32(nv, "checked", last_check);
  nvs_commit(nv);
  Episode *e = &feed->best;
  if (!current_failed() && playable_record(catalog.current) &&
      (!strcmp(catalog.current.id, e->id) ||
       catalog.current.published > e->stamp)) {
    ok = true;
    goto done;
  }
  char rejected[256] = {0};
  size_t len = sizeof(rejected);
  nvs_get_str(nv, "rejected", rejected, &len);
  if (!manual && !strcmp(rejected, e->id)) {
    ok = true;
    goto done;
  }
  int slot = 0;
  while (slot == catalog.current.slot || slot == catalog.backup.slot)
    slot++;
  const char *path = slot_path(slot);
  if (!path || action != NONE)
    goto done;
  const char *incoming = ROOT "/audio/incoming.m4a";
  unlink(incoming);
  unlink(path);
  uint64_t space = sd_free();
  if (space <= 65536 || e->bytes > (int64_t)(space - 65536) ||
      e->bytes > MAX_AUDIO)
    goto done;
  mode = DOWNLOAD;
  draw(true);
  note("downloading to spare slot %d", slot);
  FILE *f = fopen(incoming, "wb");
  if (!f)
    goto done;
  uint32_t limit =
      space - 65536 < MAX_AUDIO ? (uint32_t)(space - 65536) : MAX_AUDIO;
  bool complete = receive(e->url, NULL, f, limit, e->bytes, &bytes) &&
                  !fflush(f) && !fsync(fileno(f));
  if (fclose(f) || !complete || action != NONE)
    goto done;
  mode = VALIDATE;
  draw(true);
  if (!play_file(incoming, true)) {
    if (action == NONE) {
      reject(e->id);
      note("rejected recording during validation");
    }
    goto done;
  }
  if (action != NONE)
    goto done;
  Record record = {.slot = slot, .size = bytes, .published = e->stamp};
  FILE *meta = fopen(incoming, "rb");
  if (!meta)
    goto done;
  bool valid = mp4_info(meta, &record.duration_ms);
  fclose(meta);
  if (!valid)
    goto done;
  strcpy(record.id, e->id);
  strcpy(record.date, e->date);
  strcpy(record.title, e->title);
  mode = PROMOTE;
  ok = rename(incoming, path) == 0 && publish(&record);
  if (ok) {
    last_update = time(NULL);
    nvs_set_u32(nv, "updated", last_update);
    nvs_commit(nv);
    note("published generation %lu", (unsigned long)catalog.gen);
  }
done:
  if (feed->parser)
    XML_ParserFree(feed->parser);
  free(feed);
  return ok;
}
