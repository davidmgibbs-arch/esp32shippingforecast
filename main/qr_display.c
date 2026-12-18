#include "qr_display.h"
#include "oled.h"
#include "esp_log.h"
#include "qrcode.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "qr_display";

#define QR_TIMEOUT_MS   30000

static bool s_qr_active = false;
static int64_t s_qr_start_ms = 0;
static char s_url[128] = {0};
static uint8_t s_qr_bitmap[QR_MAX_WIDTH * QR_MAX_HEIGHT / 8 + 16];
static int s_qr_width = 0;
static int s_qr_height = 0;

static int64_t now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

esp_err_t qr_display_generate(const char *payload,
                                uint8_t *bitmap, int *width, int *height)
{
    if (!payload || !bitmap || !width || !height) return ESP_ERR_INVALID_ARG;

    /* Use Espressif qrcode component */
    qrcode_context_t *ctx = qrcode_create();
    if (!ctx) return ESP_ERR_NO_MEM;

    /* Try Version 1 first (21x21), fall back to higher versions if needed */
    int version = 1;
    esp_err_t err = qrcode_encode_text(ctx, payload, version);
    if (err != ESP_OK) {
        /* Payload too long for Version 1, try Version 2-4 */
        for (version = 2; version <= 4; version++) {
            err = qrcode_encode_text(ctx, payload, version);
            if (err == ESP_OK) break;
        }
    }

    if (err != ESP_OK) {
        qrcode_destroy(ctx);
        return ESP_FAIL;
    }

    int qrw = qrcode_get_width(ctx);
    int qrh = qrcode_get_height(ctx);

    /* Copy QR bitmap to output (row-major, 1 bit per module) */
    int bytes_per_row = (qrw + 7) / 8;
    memset(bitmap, 0, bytes_per_row * qrh);

    for (int row = 0; row < qrh; row++) {
        for (int col = 0; col < qrw; col++) {
            if (qrcode_get_module(ctx, col, row)) {
                int byte_idx = row * bytes_per_row + col / 8;
                int bit_idx = 7 - (col % 8);
                bitmap[byte_idx] |= (1 << bit_idx);
            }
        }
    }

    *width = qrw;
    *height = qrh;
    qrcode_destroy(ctx);
    return ESP_OK;
}

esp_err_t qr_display_show(const char *payload)
{
    if (s_qr_active) return ESP_ERR_INVALID_STATE;

    strncpy(s_url, payload, sizeof(s_url) - 1);

    esp_err_t err = qr_display_generate(payload, s_qr_bitmap,
                                          &s_qr_width, &s_qr_height);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "QR generation failed");
        return err;
    }

    /* Show on OLED with 4-module quiet zone */
    oled_show_qr(s_qr_bitmap, s_qr_width, s_qr_height, 4);

    s_qr_active = true;
    s_qr_start_ms = now_ms();
    ESP_LOGI(TAG, "QR displayed: %s (%dx%d)", s_url, s_qr_width, s_qr_height);
    return ESP_OK;
}

void qr_display_hide(void)
{
    if (!s_qr_active) return;
    oled_hide_qr();
    s_qr_active = false;
    ESP_LOGI(TAG, "QR hidden");
}

bool qr_display_is_active(void)
{
    return s_qr_active;
}

void qr_display_update(void)
{
    if (!s_qr_active) return;

    if (now_ms() - s_qr_start_ms >= QR_TIMEOUT_MS) {
        qr_display_hide();
    }
}

const char *qr_display_get_url(void)
{
    return s_url;
}
