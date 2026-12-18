#include "sd_storage.h"
#include "hardware_pins.h"
#include "esp_log.h"
#include "driver/spi_master.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include <sys/stat.h>
#include <string.h>
#include <stdio.h>
#include <dirent.h>

static const char *TAG = "sd_storage";

#define SD_MOUNT_POINT  "/sdcard"

static bool s_mounted = false;
static sdmmc_card_t *s_card = NULL;

esp_err_t sd_storage_init(void)
{
    esp_err_t err;

    /* Configure SPI bus */
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_SD_MOSI,
        .miso_io_num = PIN_SD_MISO,
        .sclk_io_num = PIN_SD_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };

    err = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Configure SD card slot */
    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .alignment = 512,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SPI2_HOST;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = PIN_SD_CS;
    slot_cfg.host_id = SPI2_HOST;

    err = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s", esp_err_to_name(err));
        return err;
    }

    s_mounted = true;

    /* Create directory structure if missing */
    sd_storage_mkdir_p(SD_PATH_AUDIO_DIR);
    sd_storage_mkdir_p(SD_PATH_WWW_DIR);
    sd_storage_mkdir_p(SD_PATH_LOGS_DIR);

    /* Build full paths with mount point */
    char path[64];
    snprintf(path, sizeof(path), "%s/audio", SD_MOUNT_POINT);
    sd_storage_mkdir_p(path);
    snprintf(path, sizeof(path), "%s/www", SD_MOUNT_POINT);
    sd_storage_mkdir_p(path);
    snprintf(path, sizeof(path), "%s/logs", SD_MOUNT_POINT);
    sd_storage_mkdir_p(path);

    ESP_LOGI(TAG, "SD card mounted at %s", SD_MOUNT_POINT);
    return ESP_OK;
}

void sd_storage_deinit(void)
{
    if (s_mounted) {
        esp_vfs_fat_sdcard_unmount(SD_MOUNT_POINT, s_card);
        spi_bus_free(SPI2_HOST);
        s_mounted = false;
        s_card = NULL;
        ESP_LOGI(TAG, "SD card unmounted");
    }
}

bool sd_storage_is_mounted(void)
{
    return s_mounted;
}

esp_err_t sd_storage_get_info(sd_info_t *info)
{
    if (!s_mounted) return ESP_ERR_INVALID_STATE;

    FATFS *fs;
    DWORD fre_clust;
    char full_path[64];
    snprintf(full_path, sizeof(full_path), "%s", SD_MOUNT_POINT);

    if (f_getfree(full_path, &fre_clust, &fs) != FR_OK) {
        return ESP_FAIL;
    }

    info->total_bytes = (uint64_t)(fs->n_fatent - 2) * fs->csize * fs->ssize;
    info->free_bytes = (uint64_t)fre_clust * fs->csize * fs->ssize;
    info->mounted = true;
    return ESP_OK;
}

static char *full_path(const char *path, char *buf, size_t buf_size)
{
    snprintf(buf, buf_size, "%s%s", SD_MOUNT_POINT, path);
    return buf;
}

esp_err_t sd_storage_mkdir_p(const char *path)
{
    char full[256];
    full_path(path, full, sizeof(full));

    /* Create each path component */
    char tmp[256];
    strncpy(tmp, full, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
    return ESP_OK;
}

bool sd_storage_file_exists(const char *path)
{
    char full[256];
    full_path(path, full, sizeof(full));
    struct stat st;
    return (stat(full, &st) == 0);
}

long sd_storage_file_size(const char *path)
{
    char full[256];
    full_path(path, full, sizeof(full));
    struct stat st;
    if (stat(full, &st) != 0) return -1;
    return (long)st.st_size;
}

esp_err_t sd_storage_rename(const char *old_path, const char *new_path)
{
    char old_full[256], new_full[256];
    full_path(old_path, old_full, sizeof(old_full));
    full_path(new_path, new_full, sizeof(new_full));

    if (rename(old_full, new_full) != 0) {
        ESP_LOGE(TAG, "Rename failed: %s → %s", old_full, new_full);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t sd_storage_remove(const char *path)
{
    char full[256];
    full_path(path, full, sizeof(full));

    if (remove(full) != 0) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

void *sd_storage_fopen_read(const char *path)
{
    char full[256];
    full_path(path, full, sizeof(full));
    return (void *)fopen(full, "rb");
}

void *sd_storage_fopen_write(const char *path)
{
    char full[256];
    full_path(path, full, sizeof(full));
    return (void *)fopen(full, "wb");
}

void sd_storage_fclose(void *handle)
{
    if (handle) fclose((FILE *)handle);
}
