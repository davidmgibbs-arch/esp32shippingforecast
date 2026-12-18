#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * rss_client.h — BBC Shipping Forecast RSS feed parser
 *
 * Default feed: https://feeds.bbcsoundsrss.media/ShippingForecast.rss
 * Enclosures are direct .m4a URLs (MIME type may misleadingly say audio/mpeg).
 *
 * Parses bounded RSS content, selects latest appropriate enclosure using
 * stable episode identifier and date.
 */

#define RSS_URL_MAX_LEN     256
#define RSS_TITLE_MAX_LEN   128
#define RSS_EID_MAX_LEN     64
#define RSS_DATE_MAX_LEN    32
#define RSS_URL_FIELD_MAX   512

typedef struct {
    char episode_id[RSS_EID_MAX_LEN];       /* guid or stable identifier */
    char title[RSS_TITLE_MAX_LEN];
    char pub_date[RSS_DATE_MAX_LEN];
    char enclosure_url[RSS_URL_FIELD_MAX];  /* direct .m4a URL */
    uint64_t enclosure_length;              /* from enclosure length attr, 0 if unknown */
    bool has_enclosure;
} rss_item_t;

typedef void (*rss_progress_cb_t)(int bytes_received, int total_bytes, void *user_data);

/* Fetch and parse the RSS feed. Returns the latest item.
 * feed_url: RSS feed URL (from config).
 * out_item: receives the parsed latest episode.
 * timeout_ms: HTTP timeout. */
 esp_err_t rss_client_fetch_latest(const char *feed_url, rss_item_t *out_item, int timeout_ms);

/* Download a file from a URL to the given local path.
 * Uses incremental writes to SD (never loads whole file into RAM).
 * progress_cb: optional progress callback. */
 esp_err_t rss_client_download(const char *url, const char *local_path,
                                rss_progress_cb_t progress_cb, void *user_data,
                                int timeout_ms);

/* Validate an M4A file structure (moov before mdat, correct codec).
 * Does a short initial decode test. */
 bool rss_client_validate_m4a(const char *file_path);

/* Compare two episode IDs for equality. */
bool rss_client_episode_id_equal(const char *a, const char *b);
