#pragma once

#include "esp_err.h"
#include <stddef.h>

/*
 * web_server.h — Lightweight local web interface
 *
 * Hosts a responsive static HTML/CSS/JS interface directly on the ESP32,
 * stored on microSD (/www/). No React/Vue, CDN, cloud account, external
 * fonts or analytics.
 *
 * Pages:
 *   /          — Player page (title, date, size, Play/Stop, Manual Update, Play Backup)
 *   /areas     — Shipping Areas page (serves shipping-areas.png)
 *   /settings  — Settings page (RSS URL, interval, Wi-Fi, OLED, timezone, reboot)
 *   /diag      — Diagnostics page (chip, heap, SD, logs download/clear, restart)
 *
 * State-changing endpoints are protected with local authentication.
 * Does not reveal Wi-Fi credentials or expose server to public internet.
 */

/* Initialise and start the web server. Serves files from /www on microSD. */
 esp_err_t web_server_start(void);

/* Stop the web server. */
void web_server_stop(void);

/* Check if web server is running. */
bool web_server_is_running(void);

/* Set the authentication token for state-changing endpoints.
 * Clients must provide this token (e.g. via Basic Auth or custom header). */
void web_server_set_auth_token(const char *token);

/* Deinitialise. */
void web_server_deinit(void);
