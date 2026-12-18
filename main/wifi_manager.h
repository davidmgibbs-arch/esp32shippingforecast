#pragma once

#include "esp_err.h"
#include <stdbool.h>

/*
 * wifi_manager.h — Wi-Fi connection and provisioning
 *
 * Manages:
 *   - Station mode connection to home Wi-Fi (credentials from NVS)
 *   - Temporary AP mode for provisioning when no credentials exist
 *   - mDNS hostname (cuttysark.local)
 *   - Complete Wi-Fi disable during audio playback (highest priority)
 */

typedef enum {
    WIFI_STATE_OFF = 0,
    WIFI_STATE_CONNECTING,
    WIFI_STATE_CONNECTED,
    WIFI_STATE_AP_SETUP,       /* temporary provisioning AP */
    WIFI_STATE_DISCONNECTING,
    WIFI_STATE_ERROR,
} wifi_state_t;

typedef void (*wifi_event_cb_t)(wifi_state_t new_state, void *user_data);

/* Initialise Wi-Fi manager. */
 esp_err_t wifi_manager_init(void);

/* Connect to configured Wi-Fi (credentials from app_config). */
 esp_err_t wifi_manager_connect(const char *ssid, const char *password);

/* Start temporary AP for provisioning (CuttySark-Setup-XXXX). */
 esp_err_t wifi_manager_start_setup_ap(void);

/* Stop AP and reconnect to home Wi-Fi. */
 esp_err_t wifi_manager_stop_setup_ap(const char *ssid, const char *password);

/* Fully disable Wi-Fi (during playback — highest priority).
 * Stops all network tasks, disconnects, and powers down the radio. */
void wifi_manager_disable(void);

/* Re-enable Wi-Fi after playback. */
 esp_err_t wifi_manager_enable(void);

/* Get current Wi-Fi state. */
wifi_state_t wifi_manager_get_state(void);

/* Check if connected to a Wi-Fi network. */
bool wifi_manager_is_connected(void);

/* Get IP address string (e.g. "192.168.1.50"). */
 esp_err_t wifi_manager_get_ip(char *out, size_t out_size);

/* Register callback for Wi-Fi state changes. */
void wifi_manager_set_event_callback(wifi_event_cb_t cb, void *user_data);

/* Start mDNS responder. */
 esp_err_t wifi_manager_start_mdns(const char *hostname);

/* Stop mDNS responder. */
void wifi_manager_stop_mdns(void);

/* Deinitialise. */
void wifi_manager_deinit(void);
