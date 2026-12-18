#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * qr_display.h — QR code generation and OLED display
 *
 * Generates a QR code for http://cs.local (or http://cuttysark.local / IP)
 * and displays it full-screen on the 72x40 OLED.
 * Prefers Version 1 (21x21 modules, 29x29 with quiet zone).
 * Precomputed bitmap — no runtime QR encoding needed if payload is fixed.
 */

#define QR_MAX_WIDTH    41      /* Version 6 max for our use case */
#define QR_MAX_HEIGHT   41

/* Generate QR bitmap for the given payload.
 * bitmap: output buffer (row-major, 1 bit per module, MSB first).
 * width/height: received dimensions (modules, without quiet zone).
 * Returns ESP_OK on success. */
 esp_err_t qr_display_generate(const char *payload,
                                uint8_t *bitmap, int *width, int *height);

/* Show QR on OLED for 30 seconds, then auto-hide.
 * Runs a timer; call qr_display_update() periodically. */
 esp_err_t qr_display_show(const char *payload);

/* Hide QR and return to clock. */
void qr_display_hide(void);

/* Check if QR is currently displayed. */
bool qr_display_is_active(void);

/* Update QR display timer (call every 100ms). */
void qr_display_update(void);

/* Get the URL displayed in the QR code. */
const char *qr_display_get_url(void);
