#include "wifi_manager.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_mac.h"
#include "mdns.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "wifi_manager";

static wifi_state_t s_state = WIFI_STATE_OFF;
static wifi_event_cb_t s_event_cb = NULL;
static void *s_event_user_data = NULL;
static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static bool s_wifi_initialised = false;
static bool s_mdns_started = false;
static char s_ip_str[16] = {0};

static void set_state(wifi_state_t new_state)
{
    s_state = new_state;
    if (s_event_cb) s_event_cb(new_state, s_event_user_data);
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                                int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT) {
        switch (event_id) {
            case WIFI_EVENT_STA_START:
                set_state(WIFI_STATE_CONNECTING);
                esp_wifi_connect();
                break;
            case WIFI_EVENT_STA_DISCONNECTED:
                ESP_LOGW(TAG, "Wi-Fi disconnected");
                if (s_state != WIFI_STATE_OFF && s_state != WIFI_STATE_AP_SETUP) {
                    set_state(WIFI_STATE_CONNECTING);
                    esp_wifi_connect();  /* retry */
                }
                break;
            default:
                break;
        }
    } else if (event_base == IP_EVENT) {
        if (event_id == IP_EVENT_STA_GOT_IP) {
            ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
            esp_netif_ip_info_t *ip_info = &event->ip_info;
            snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&ip_info->ip));
            ESP_LOGI(TAG, "Got IP: %s", s_ip_str);
            set_state(WIFI_STATE_CONNECTED);
        }
    }
}

esp_err_t wifi_manager_init(void)
{
    if (s_wifi_initialised) return ESP_OK;

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    s_sta_netif = esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();
    if (!s_sta_netif || !s_ap_netif) return ESP_ERR_NO_MEM;

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) return err;

    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                &wifi_event_handler, NULL, NULL);
    if (err != ESP_OK) return err;

    err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                &wifi_event_handler, NULL, NULL);
    if (err != ESP_OK) return err;

    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) return err;

    err = esp_wifi_start();
    if (err != ESP_OK) return err;

    s_wifi_initialised = true;
    set_state(WIFI_STATE_OFF);
    ESP_LOGI(TAG, "Wi-Fi manager initialised");
    return ESP_OK;
}

esp_err_t wifi_manager_connect(const char *ssid, const char *password)
{
    if (!s_wifi_initialised) return ESP_ERR_INVALID_STATE;
    if (ssid == NULL || ssid[0] == '\0') return ESP_ERR_INVALID_ARG;

    wifi_config_t wifi_config = {0};
    strncpy((char *)wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid) - 1);
    if (password && password[0]) {
        strncpy((char *)wifi_config.sta.password, password,
                sizeof(wifi_config.sta.password) - 1);
        wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) return err;

    err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    if (err != ESP_OK) return err;

    err = esp_wifi_start();
    if (err != ESP_OK && err != ESP_ERR_WIFI_CONN) return err;

    set_state(WIFI_STATE_CONNECTING);
    return esp_wifi_connect();
}

esp_err_t wifi_manager_start_setup_ap(void)
{
    if (!s_wifi_initialised) return ESP_ERR_INVALID_STATE;

    /* Generate AP name: CuttySark-Setup-XXXX (last 4 of MAC) */
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_AP, mac);

    char ap_name[32];
    snprintf(ap_name, sizeof(ap_name), "CuttySark-Setup-%02X%02X",
             mac[4], mac[5]);

    wifi_config_t ap_config = {0};
    strncpy((char *)ap_config.ap.ssid, ap_name, sizeof(ap_config.ap.ssid) - 1);
    ap_config.ap.ssid_len = strlen(ap_name);
    ap_config.ap.channel = 1;
    ap_config.ap.max_connection = 4;
    ap_config.ap.authmode = WIFI_AUTH_OPEN;  /* setup AP is open but captive */
    /* In production, use WPA2 with a known password or captive portal */

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err != ESP_OK) return err;

    err = esp_wifi_set_config(WIFI_IF_AP, &ap_config);
    if (err != ESP_OK) return err;

    err = esp_wifi_start();
    if (err != ESP_OK) return err;

    set_state(WIFI_STATE_AP_SETUP);
    ESP_LOGI(TAG, "Setup AP started: %s", ap_name);
    return ESP_OK;
}

esp_err_t wifi_manager_stop_setup_ap(const char *ssid, const char *password)
{
    esp_wifi_stop();
    return wifi_manager_connect(ssid, password);
}

void wifi_manager_disable(void)
{
    ESP_LOGI(TAG, "Disabling Wi-Fi for playback");
    esp_wifi_stop();
    esp_wifi_deinit();
    s_wifi_initialised = false;
    s_ip_str[0] = '\0';
    set_state(WIFI_STATE_OFF);
}

esp_err_t wifi_manager_enable(void)
{
    if (s_wifi_initialised) return ESP_OK;
    return wifi_manager_init();
}

wifi_state_t wifi_manager_get_state(void)
{
    return s_state;
}

bool wifi_manager_is_connected(void)
{
    return (s_state == WIFI_STATE_CONNECTED);
}

esp_err_t wifi_manager_get_ip(char *out, size_t out_size)
{
    if (s_ip_str[0] == '\0') return ESP_ERR_INVALID_STATE;
    strncpy(out, s_ip_str, out_size - 1);
    out[out_size - 1] = '\0';
    return ESP_OK;
}

void wifi_manager_set_event_callback(wifi_event_cb_t cb, void *user_data)
{
    s_event_cb = cb;
    s_event_user_data = user_data;
}

esp_err_t wifi_manager_start_mdns(const char *hostname)
{
    if (s_mdns_started) return ESP_OK;

    esp_err_t err = mdns_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    err = mdns_hostname_set(hostname);
    if (err != ESP_OK) return err;

    err = mdns_service_add("http", "_http", "_tcp", 80, NULL, 0);
    if (err != ESP_OK) return err;

    s_mdns_started = true;
    ESP_LOGI(TAG, "mDNS started: %s.local", hostname);
    return ESP_OK;
}

void wifi_manager_stop_mdns(void)
{
    if (s_mdns_started) {
        mdns_free();
        s_mdns_started = false;
    }
}

void wifi_manager_deinit(void)
{
    wifi_manager_stop_mdns();
    if (s_wifi_initialised) {
        esp_wifi_stop();
        esp_wifi_deinit();
        s_wifi_initialised = false;
    }
}
