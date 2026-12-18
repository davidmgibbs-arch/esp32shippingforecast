#include "oled_icons.h"
#include <stddef.h>

/*
 * 8x8 icon bitmaps. Each icon = 8 bytes, one byte per row.
 * MSB (bit 7) = leftmost pixel, LSB (bit 0) = rightmost pixel.
 *
 * Icons:
 *   0: (none — all zeros)
 *   1: play triangle ▶
 *   2: download arrow ↓
 *   3: refresh/circular arrow ↻
 *   4: error exclamation !
 *   5: backup "B"
 *   6: Wi-Fi signal
 *   7: tick/checkmark ✓
 */

static const uint8_t icon_none[8] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t icon_play[8] = {
    0b10000000,
    0b11000000,
    0b11100000,
    0b11110000,
    0b11100000,
    0b11000000,
    0b10000000,
    0b00000000,
};

static const uint8_t icon_download[8] = {
    0b00010000,
    0b00010000,
    0b00010000,
    0b00010000,
    0b10010000,
    0b01110000,
    0b00100000,
    0b00000000,
};

static const uint8_t icon_refresh[8] = {
    0b00111100,
    0b01000010,
    0b10000001,
    0b10000000,
    0b10000001,
    0b01000010,
    0b00111100,
    0b00000000,
};

static const uint8_t icon_error[8] = {
    0b00011000,
    0b00011000,
    0b00011000,
    0b00011000,
    0b00011000,
    0b00000000,
    0b00011000,
    0b00000000,
};

static const uint8_t icon_backup[8] = {
    0b11110000,
    0b10001000,
    0b10001000,
    0b11110000,
    0b10001000,
    0b10001000,
    0b11110000,
    0b00000000,
};

static const uint8_t icon_wifi[8] = {
    0b00000000,
    0b00111100,
    0b01000010,
    0b00100100,
    0b00011000,
    0b00011000,
    0b00000000,
    0b00011000,
};

static const uint8_t icon_tick[8] = {
    0b00000000,
    0b00000001,
    0b00000010,
    0b10000100,
    0b01001000,
    0b00110000,
    0b00000000,
    0b00000000,
};

static const uint8_t *all_icons[] = {
    icon_none,
    icon_play,
    icon_download,
    icon_refresh,
    icon_error,
    icon_backup,
    icon_wifi,
    icon_tick,
};

const uint8_t *oled_icons_get(oled_icon_t icon)
{
    if (icon < 0 || icon >= (int)(sizeof(all_icons) / sizeof(all_icons[0]))) {
        return NULL;
    }
    return all_icons[icon];
}

int oled_icons_count(void)
{
    return sizeof(all_icons) / sizeof(all_icons[0]);
}
