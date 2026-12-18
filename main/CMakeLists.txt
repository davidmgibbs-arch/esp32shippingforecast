idf_component_register(SRCS "main.c" "storage.c" "catalog.c" "mp4.c" "audio.c" "display.c" "feed.c" "services.c" "web.c"
 INCLUDE_DIRS "." REQUIRES driver fatfs sdmmc nvs_flash esp_wifi esp_http_server esp_http_client esp_timer esp_event esp_netif mbedtls lwip json esp_system esp_app_format bootloader_support)
