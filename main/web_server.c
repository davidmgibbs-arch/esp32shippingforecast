#include "web_server.h"
#include "sd_storage.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_mac.h"
#include "nvs.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static const char *TAG = "web_server";

#define WEB_ROOT        "/www"
#define HTTPD_PORT      80
#define ADMIN_KEY_LEN   32

static httpd_handle_t s_server = NULL;
static bool s_running = false;
static char s_admin_key[ADMIN_KEY_LEN + 1] = {0};

/* ---- Authentication: constant-time comparison ---- */
static bool check_auth(httpd_req_t *req)
{
    if (s_admin_key[0] == '\0') return false;

    char buf[ADMIN_KEY_LEN + 1];
    if (httpd_req_get_hdr_value_str(req, "X-Device-Key", buf, sizeof(buf)) != ESP_OK) {
        return false;
    }
    if (strlen(buf) != ADMIN_KEY_LEN) return false;

    /* Constant-time comparison to prevent timing attacks */
    unsigned diff = 0;
    for (int i = 0; i < ADMIN_KEY_LEN; i++) {
        diff |= buf[i] ^ s_admin_key[i];
    }
    return diff == 0;
}

/* Generate or load admin key from NVS */
static esp_err_t load_admin_key(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open("cutty_sark", NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    size_t len = sizeof(s_admin_key);
    err = nvs_get_str(handle, "admin_key", s_admin_key, &len);
    if (err != ESP_OK || len != ADMIN_KEY_LEN + 1) {
        /* Generate new random key */
        uint8_t random[16];
        esp_fill_random(random, sizeof(random));
        for (int i = 0; i < 16; i++) {
            snprintf(s_admin_key + 2 * i, 3, "%02x", random[i]);
        }
        nvs_set_str(handle, "admin_key", s_admin_key);
        nvs_commit(handle);
        ESP_LOGW(TAG, "Generated new admin key. Check USB console for the key.");
        printf("\n=== Cutty Sark Device Key: %s ===\n\n", s_admin_key);
    }

    nvs_close(handle);
    return ESP_OK;
}

/* ---- Helper: serve a file from SD ---- */
static esp_err_t serve_file(httpd_req_t *req, const char *url_path,
                             const char *content_type)
{
    char sd_path[256];
    snprintf(sd_path, sizeof(sd_path), "%s%s", WEB_ROOT, url_path);

    FILE *f = (FILE *)sd_storage_fopen_read(sd_path);
    if (!f) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "File not found");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, content_type);
    if (strcmp(content_type, "image/png") == 0) {
        httpd_resp_set_hdr(req, "Cache-Control", "public, max-age=86400");
    }

    char buffer[1536];
    size_t read;
    while ((read = fread(buffer, 1, sizeof(buffer), f)) > 0) {
        if (httpd_resp_send_chunk(req, buffer, read) != ESP_OK) {
            fclose(f);
            return ESP_FAIL;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

/* ---- API handlers ---- */

static esp_err_t api_status_handler(httpd_req_t *req)
{
    const char *json =
        "{\n"
        "  \"status\": \"ok\",\n"
        "  \"device\": \"cutty-sark\"\n"
        "}\n";
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_play_handler(httpd_req_t *req)
{
    if (!check_auth(req)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Device key required");
        return ESP_FAIL;
    }

    extern esp_err_t player_play_current(void);
    player_play_current();

    httpd_resp_set_status(req, "202 Accepted");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"action\":\"play\",\"status\":\"ok\"}",
                    HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_stop_handler(httpd_req_t *req)
{
    if (!check_auth(req)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Device key required");
        return ESP_FAIL;
    }

    extern void player_stop(void);
    player_stop();

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"action\":\"stop\",\"status\":\"ok\"}",
                    HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_update_handler(httpd_req_t *req)
{
    if (!check_auth(req)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Device key required");
        return ESP_FAIL;
    }

    extern esp_err_t download_manager_start(const char *rss_url);
    download_manager_start("https://feeds.bbcsoundsrss.media/ShippingForecast.rss");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"action\":\"update\",\"status\":\"ok\"}",
                    HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_diag_handler(httpd_req_t *req)
{
    if (!check_auth(req)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Device key required");
        return ESP_FAIL;
    }

    extern esp_err_t diagnostics_format_text(char *buffer, size_t buffer_size);
    static char diag_buf[2048];
    diagnostics_format_text(diag_buf, sizeof(diag_buf));

    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, diag_buf, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t api_logs_handler(httpd_req_t *req)
{
    if (!check_auth(req)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Device key required");
        return ESP_FAIL;
    }

    extern esp_err_t event_log_read(char *buffer, size_t buffer_size, size_t *out_len);
    static char log_buf[8192];
    size_t len = 0;
    event_log_read(log_buf, sizeof(log_buf), &len);

    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, log_buf, len);
    return ESP_OK;
}

/* ---- URI handlers ---- */

static esp_err_t index_handler(httpd_req_t *req)
{
    return serve_file(req, "/index.html", "text/html");
}

static esp_err_t css_handler(httpd_req_t *req)
{
    return serve_file(req, "/style.css", "text/css");
}

static esp_err_t js_handler(httpd_req_t *req)
{
    return serve_file(req, "/app.js", "application/javascript");
}

static esp_err_t png_handler(httpd_req_t *req)
{
    return serve_file(req, "/shipping-areas.png", "image/png");
}

/* ---- Web server lifecycle ---- */

esp_err_t web_server_start(void)
{
    if (s_running) return ESP_OK;

    load_admin_key();

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = HTTPD_PORT;
    config.max_uri_handlers = 16;
    config.stack_size = 8192;
    config.lru_purge_enable = true;
    config.send_wait_timeout = 5;
    config.recv_wait_timeout = 5;

    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start web server: %s", esp_err_to_name(err));
        return err;
    }

    /* Register URI handlers */
    const httpd_uri_t uris[] = {
        {"/", HTTP_GET, index_handler, NULL},
        {"/index.html", HTTP_GET, index_handler, NULL},
        {"/style.css", HTTP_GET, css_handler, NULL},
        {"/app.js", HTTP_GET, js_handler, NULL},
        {"/shipping-areas.png", HTTP_GET, png_handler, NULL},
        {"/api/status", HTTP_GET, api_status_handler, NULL},
        {"/api/play", HTTP_POST, api_play_handler, NULL},
        {"/api/stop", HTTP_POST, api_stop_handler, NULL},
        {"/api/update", HTTP_POST, api_update_handler, NULL},
        {"/api/diag", HTTP_GET, api_diag_handler, NULL},
        {"/api/logs", HTTP_GET, api_logs_handler, NULL},
    };

    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(s_server, &uris[i]);
    }

    s_running = true;
    ESP_LOGI(TAG, "Web server started on port %d", HTTPD_PORT);
    return ESP_OK;
}

void web_server_stop(void)
{
    if (s_server) {
        httpd_stop(s_server);
        s_server = NULL;
        s_running = false;
        ESP_LOGI(TAG, "Web server stopped");
    }
}

bool web_server_is_running(void)
{
    return s_running;
}

void web_server_set_auth_token(const char *token)
{
    if (token && strlen(token) == ADMIN_KEY_LEN) {
        strncpy(s_admin_key, token, ADMIN_KEY_LEN);
        s_admin_key[ADMIN_KEY_LEN] = '\0';
    }
}

void web_server_deinit(void)
{
    web_server_stop();
}
