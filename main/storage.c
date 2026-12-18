#include "app.h"
#include "driver/sdspi_host.h"
#include "esp_rom_crc.h"
#include "esp_vfs_fat.h"
#include "hardware_pins.h"
#include "sdmmc_cmd.h"
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
bool sd_ok;
bool mount_card(void) {
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.max_freq_khz = 10000;
  spi_bus_config_t bus = {.mosi_io_num = SD_MOSI,
                          .miso_io_num = SD_MISO,
                          .sclk_io_num = SD_CLK,
                          .quadwp_io_num = -1,
                          .quadhd_io_num = -1,
                          .max_transfer_sz = 4096};
  if (spi_bus_initialize(host.slot, &bus, SPI_DMA_CH_AUTO) != ESP_OK)
    return false;
  sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
  dev.gpio_cs = SD_CS;
  dev.host_id = host.slot;
  esp_vfs_fat_sdmmc_mount_config_t mc = {.max_files = 7,
                                         .allocation_unit_size = 16384};
  sdmmc_card_t *card = NULL;
  if (esp_vfs_fat_sdspi_mount(ROOT, &host, &dev, &mc, &card) != ESP_OK) {
    spi_bus_free(host.slot);
    return false;
  }
  mkdir(ROOT "/audio", 0777);
  mkdir(ROOT "/logs", 0777);
  return true;
}
uint64_t sd_free(void) {
  uint64_t total = 0, free_bytes = 0;
  if (sd_ok)
    esp_vfs_fat_info(ROOT, &total, &free_bytes);
  return free_bytes;
}
