#pragma once

#include "esp_err.h"
#include <stdbool.h>

/*
 * button.h — One-button gesture detection with debounce and monotonic timing
 *
 * Gestures (while idle):
 *   Short press <1.5s          → play current recording
 *   Hold 1.5–5s                → show QR code for 30s
 *   Hold 5–8s                  → manual RSS check/download
 *   Hold 8+s                   → Wi-Fi configuration mode
 *
 * During playback: any debounced press stops immediately.
 */

typedef enum {
    BUTTON_GESTURE_NONE = 0,
    BUTTON_GESTURE_SHORT,
    BUTTON_GESTURE_MEDIUM,
    BUTTON_GESTURE_LONG,
    BUTTON_GESTURE_XLONG,
} button_gesture_t;

/* Initialise the button driver (GPIO, debounce timer). */
 esp_err_t button_init(void);

/* Poll button state. Call periodically (e.g. every 10ms from a timer or task). */
void button_poll(void);

/* Get the last detected gesture and clear it. */
button_gesture_t button_get_gesture(void);

/* Check if button is currently pressed (raw, after debounce). */
bool button_is_pressed(void);

/* Set a callback for gesture events (called from button_poll context). */
typedef void (*button_gesture_cb_t)(button_gesture_t gesture);
void button_set_callback(button_gesture_cb_t cb);
