#include "rss_client.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_tls.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static const char *TAG = "rss_client";

#define RSS_BUFFER_SIZE     4096
#define HTTP_TIMEOUT_MS     15000

typedef struct {
    char *buffer;
    size_t size;
    size_t capacity;
} http_response_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    http_response_t *resp = (http_response_t *)evt->user_data;

    switch (evt->event_id) {
        case HTTP_EVENT_ON_DATA:
            if (resp->size + evt->data_len > resp->capacity) {
                size_t new_cap = resp->capacity * 2;
                while (new_cap < resp->size + evt->data_len) new_cap *= 2;
                if (new_cap > 64 * 1024) {
                    /* RSS feeds are small; cap at 64KB */
                    return ESP_ERR_NO_MEM;
                }
                char *new_buf = realloc(resp->buffer, new_cap);
                if (!new_buf) return ESP_ERR_NO_MEM;
                resp->buffer = new_buf;
                resp->capacity = new_cap;
            }
            memcpy(resp->buffer + resp->size, evt->data, evt->data_len);
            resp->size += evt->data_len;
            break;
        default:
            break;
    }
    return ESP_OK;
}

/* Extract XML attribute value */
static bool xml_get_attr(const char *xml, const char *tag, const char *attr,
                         char *out, size_t out_size)
{
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "%s", attr);

    const char *p = strstr(xml, tag);
    if (!p) return false;

    const char *attr_p = strstr(p, pattern);
    if (!attr_p) return false;
    attr_p += strlen(pattern);

    /* Skip = and quote */
    while (*attr_p && (*attr_p == '=' || *attr_p == ' ' || *attr_p == '"' || *attr_p == '\'')) {
        attr_p++;
    }

    const char *end = attr_p;
    while (*end && *end != '"' && *end != '\'' && *end != '>') end++;

    size_t len = end - attr_p;
    if (len >= out_size) len = out_size - 1;
    memcpy(out, attr_p, len);
    out[len] = '\0';
    return true;
}

/* Extract XML element text content */
static bool xml_get_text(const char *xml, const char *tag, char *out, size_t out_size)
{
    char open_tag[64], close_tag[64];
    snprintf(open_tag, sizeof(open_tag), "<%s>", tag);
    snprintf(close_tag, sizeof(close_tag), "</%s>", tag);

    const char *start = strstr(xml, open_tag);
    if (!start) return false;
    start += strlen(open_tag);

    const char *end = strstr(start, close_tag);
    if (!end) return false;

    size_t len = end - start;
    if (len >= out_size) len = out_size - 1;
    memcpy(out, start, len);
    out[len] = '\0';
    return true;
}

esp_err_t rss_client_fetch_latest(const char *feed_url, rss_item_t *out_item, int timeout_ms)
{
    esp_http_client_config_t config = {
        .url = feed_url,
        .event_handler = http_event_handler,
        .timeout_ms = timeout_ms > 0 ? timeout_ms : HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_tls_init_crt_bundle,  /* proper TLS validation */
        .buffer_size = RSS_BUFFER_SIZE,
        .buffer_size_tx = 1024,
    };

    http_response_t resp = {0};
    resp.capacity = RSS_BUFFER_SIZE;
    resp.buffer = malloc(resp.capacity);
    if (!resp.buffer) return ESP_ERR_NO_MEM;
    config.user_data = &resp;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        free(resp.buffer);
        return ESP_FAIL;
    }

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK || status != 200) {
        ESP_LOGE(TAG, "RSS fetch failed: err=%s status=%d", esp_err_to_name(err), status);
        free(resp.buffer);
        return ESP_FAIL;
    }

    resp.buffer[resp.size] = '\0';

    /* Parse RSS: find the first <item> and extract enclosure */
    memset(out_item, 0, sizeof(rss_item_t));

    const char *item_start = strstr(resp.buffer, "<item>");
    if (!item_start) item_start = strstr(resp.buffer, "<item ");
    if (!item_start) {
        ESP_LOGE(TAG, "No <item> found in RSS");
        free(resp.buffer);
        return ESP_ERR_NOT_FOUND;
    }

    /* Extract guid (episode ID) */
    if (!xml_get_text(item_start, "guid", out_item->episode_id, sizeof(out_item->episode_id))) {
        /* Fallback: use title as ID */
        xml_get_text(item_start, "title", out_item->episode_id, sizeof(out_item->episode_id));
    }

    xml_get_text(item_start, "title", out_item->title, sizeof(out_item->title));
    xml_get_text(item_start, "pubDate", out_item->pub_date, sizeof(out_item->pub_date));

    /* Extract enclosure URL */
    const char *enc_start = strstr(item_start, "<enclosure");
    if (enc_start) {
        if (xml_get_attr(enc_start, "enclosure", "url",
                         out_item->enclosure_url, sizeof(out_item->enclosure_url))) {
            out_item->has_enclosure = true;
        }
        /* Try to get length attribute */
        char len_str[32];
        if (xml_get_attr(enc_start, "enclosure", "length", len_str, sizeof(len_str))) {
            out_item->enclosure_length = strtoull(len_str, NULL, 10);
        }
    }

    free(resp.buffer);

    if (!out_item->has_enclosure) {
        ESP_LOGE(TAG, "No enclosure found in latest item");
        return ESP_ERR_NOT_FOUND;
    }

    ESP_LOGI(TAG, "RSS latest: %s (%s)", out_item->title, out_item->enclosure_url);
    return ESP_OK;
}

typedef struct {
    void *file_handle;
    rss_progress_cb_t cb;
    void *user_data;
    uint64_t total_received;
    int total_expected;
} download_ctx_t;

static esp_err_t download_event_handler(esp_http_client_event_t *evt)
{
    download_ctx_t *ctx = (download_ctx_t *)evt->user_data;

    switch (evt->event_id) {
        case HTTP_EVENT_ON_DATA:
            if (ctx->file_handle && evt->data_len > 0) {
                /* Write directly to file — incremental, bounded memory */
                size_t written = fwrite(evt->data, 1, evt->data_len, (FILE *)ctx->file_handle);
                if (written != (size_t)evt->data_len) {
                    ESP_LOGE(TAG, "SD write failed (%d/%d bytes)", written, evt->data_len);
                    return ESP_FAIL;
                }
                ctx->total_received += written;
                if (ctx->cb) {
                    ctx->cb(ctx->total_received, ctx->total_expected, ctx->user_data);
                }
            }
            break;
        case HTTP_EVENT_ON_FINISH:
            break;
        default:
            break;
    }
    return ESP_OK;
}

esp_err_t rss_client_download(const char *url, const char *local_path,
                                rss_progress_cb_t progress_cb, void *user_data,
                                int timeout_ms)
{
    /* Open local file for writing */
    extern void *sd_storage_fopen_write(const char *path);
    void *fh = sd_storage_fopen_write(local_path);
    if (!fh) {
        ESP_LOGE(TAG, "Cannot open local file for writing: %s", local_path);
        return ESP_FAIL;
    }

    download_ctx_t ctx = {
        .file_handle = fh,
        .cb = progress_cb,
        .user_data = user_data,
        .total_received = 0,
        .total_expected = 0,
    };

    esp_http_client_config_t config = {
        .url = url,
        .event_handler = download_event_handler,
        .timeout_ms = timeout_ms > 0 ? timeout_ms : 60000,  /* longer for large files */
        .crt_bundle_attach = esp_tls_init_crt_bundle,
        .buffer_size = 4096,
        .buffer_size_tx = 1024,
        .user_data = &ctx,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        sd_storage_fclose(fh);
        return ESP_FAIL;
    }

    /* Get expected content length */
    esp_http_client_fetch_headers(client);
    int content_len = esp_http_client_get_content_length(client);
    ctx.total_expected = content_len;

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    sd_storage_fclose(fh);

    if (err != ESP_OK || status != 200) {
        ESP_LOGE(TAG, "Download failed: err=%s status=%d", esp_err_to_name(err), status);
        /* Delete partial file */
        extern esp_err_t sd_storage_remove(const char *path);
        sd_storage_remove(local_path);
        return ESP_FAIL;
    }

    /* Verify transfer completeness if Content-Length was provided */
    if (content_len > 0 && ctx.total_received != (uint64_t)content_len) {
        ESP_LOGE(TAG, "Incomplete transfer: got %llu of %d bytes",
                 (unsigned long long)ctx.total_received, content_len);
        extern esp_err_t sd_storage_remove(const char *path);
        sd_storage_remove(local_path);
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Download complete: %llu bytes", (unsigned long long)ctx.total_received);
    return ESP_OK;
}

bool rss_client_validate_m4a(const char *file_path)
{
    /* Validate M4A structure:
     * 1. Check ftyp box at start
     * 2. Check moov box exists before mdat
     * 3. Check esds box for AAC codec
     *
     * Full validation would parse the MP4 box structure.
     * This is a basic structural check. */

    extern void *sd_storage_fopen_read(const char *path);
    FILE *f = (FILE *)sd_storage_fopen_read(file_path);
    if (!f) return false;

    uint8_t header[32];
    size_t read = fread(header, 1, sizeof(header), f);
    fclose(f);

    if (read < 12) return false;

    /* Check for ftyp box (bytes 4-7 should be "ftyp") */
    if (memcmp(&header[4], "ftyp", 4) != 0) {
        ESP_LOGW(TAG, "Not an MP4/M4A file (no ftyp box)");
        return false;
    }

    /* TODO: Full moov/mdat box parsing and initial decode test.
     * For P0, structural check of ftyp is sufficient. */
    return true;
}

bool rss_client_episode_id_equal(const char *a, const char *b)
{
    if (!a || !b) return false;
    return strcmp(a, b) == 0;
}
