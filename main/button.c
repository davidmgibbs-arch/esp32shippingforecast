#include "button.h"
#include "hardware_pins.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "button";

#define DEBOUNCE_MS         30
#define SHORT_PRESS_MAX_MS  1500
#define MEDIUM_HOLD_MAX_MS  5000
#define LONG_HOLD_MAX_MS    8000

static button_gesture_cb_t s_gesture_cb = NULL;
static bool s_last_raw_state = false;       /* false = not pressed */
static bool s_debounced_state = false;
static int64_t s_press_start_us = 0;
static int64_t s_last_change_us = 0;
static button_gesture_t s_pending_gesture = BUTTON_GESTURE_NONE;
static bool s_playback_mode = false;

static int64_t now_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

esp_err_t button_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_BUTTON),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io_conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GPIO config failed: %s", esp_err_to_name(err));
        return err;
    }

    s_last_raw_state = (gpio_get_level(PIN_BUTTON) == 0);  /* active low */
    s_debounced_state = s_last_raw_state;
    s_last_change_us = now_us();

    ESP_LOGI(TAG, "Button initialised on GPIO %d", PIN_BUTTON);
    return ESP_OK;
}

void button_poll(void)
{
    bool raw = (gpio_get_level(PIN_BUTTON) == 0);
    int64_t now = now_us();

    /* Debounce: state must be stable for DEBOUNCE_MS */
    if (raw != s_last_raw_state) {
        s_last_raw_state = raw;
        s_last_change_us = now;
    }

    if (raw != s_debounced_state && (now - s_last_change_us) >= DEBOUNCE_MS * 1000) {
        s_debounced_state = raw;

        if (s_debounced_state) {
            /* Press detected */
            s_press_start_us = now;
            if (s_playback_mode) {
                /* During playback: immediate stop on debounced press */
                s_pending_gesture = BUTTON_GESTURE_SHORT;  /* signals stop */
                if (s_gesture_cb) s_gesture_cb(BUTTON_GESTURE_SHORT);
            }
        } else {
            /* Release detected — determine gesture if idle */
            if (!s_playback_mode) {
                int64_t held_ms = (now - s_press_start_us) / 1000;
                button_gesture_t g = BUTTON_GESTURE_NONE;

                if (held_ms < SHORT_PRESS_MAX_MS) {
                    g = BUTTON_GESTURE_SHORT;
                } else if (held_ms < MEDIUM_HOLD_MAX_MS) {
                    g = BUTTON_GESTURE_MEDIUM;
                } else if (held_ms < LONG_HOLD_MAX_MS) {
                    g = BUTTON_GESTURE_LONG;
                } else {
                    g = BUTTON_GESTURE_XLONG;
                }

                if (g != BUTTON_GESTURE_NONE) {
                    s_pending_gesture = g;
                    if (s_gesture_cb) s_gesture_cb(g);
                }
            }
        }
    }
}

button_gesture_t button_get_gesture(void)
{
    button_gesture_t g = s_pending_gesture;
    s_pending_gesture = BUTTON_GESTURE_NONE;
    return g;
}

bool button_is_pressed(void)
{
    return s_debounced_state;
}

void button_set_callback(button_gesture_cb_t cb)
{
    s_gesture_cb = cb;
}

void button_set_playback_mode(bool playing)
{
    s_playback_mode = playing;
}
