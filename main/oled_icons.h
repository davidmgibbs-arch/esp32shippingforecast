#pragma once

#include <stdint.h>
#include "oled.h"

/*
 * oled_icons.h — 8x8 1-bit bitmap icons for the OLED status area
 *
 * Icons are stored as 8 bytes each (one byte per row, MSB = leftmost pixel).
 * Design inspired by Lucide icon set, manually optimised for 8x8.
 */

/* Get icon bitmap data (8 bytes). Returns NULL if icon not found. */
const uint8_t *oled_icons_get(oled_icon_t icon);

/* Total number of available icons. */
int oled_icons_count(void);
