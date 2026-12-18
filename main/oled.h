#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>

/*
 * oled.h — SSD1306-compatible 72x40 monochrome OLED driver (I2C)
 *
 * Normal display: large 24-hour HH:MM clock + one small 8x8 status symbol.
 * States: idle, playing, downloading, RSS checking, error, backup playback,
 *         Wi-Fi setup, QR display.
 */

typedef enum {
    OLED_ICON_NONE = 0,
    OLED_ICON_PLAY,
    OLED_ICON_DOWNLOAD,
    OLED_ICON_REFRESH,
    OLED_ICON_ERROR,
    OLED_ICON_BACKUP,
    OLED_ICON_WIFI,
    OLED_ICON_TICK,
} oled_icon_t;

/* Initialise I2C and OLED display. */
 esp_err_t oled_init(void);

/* Clear the display. */
void oled_clear(void);

/* Refresh the display buffer to hardware. */
void oled_flush(void);

/* Draw the HH:MM clock (24-hour). Pass "--:--" if time is invalid. */
void oled_draw_clock(const char *hhmm);

/* Draw an 8x8 status icon in the top-right corner. */
void oled_draw_icon(oled_icon_t icon);

/* Set OLED contrast/brightness (0-255). */
void oled_set_brightness(uint8_t brightness);

/* Show a full-screen QR code bitmap (21x21 or larger, 1-bit).
 * bitmap: row-major, each row is ceil(width/8) bytes.
 * quiet_zone: modules of quiet zone to add on each side. */
void oled_show_qr(const uint8_t *bitmap, int width, int height, int quiet_zone);

/* Hide QR and return to clock view. */
void oled_hide_qr(void);

/* Check if QR display is currently active. */
bool oled_qr_active(void);

/* Turn display off (sleep). */
void oled_sleep(void);

/* Turn display on. */
void oled_wake(void);
