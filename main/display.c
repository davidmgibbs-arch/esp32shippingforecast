#include "app.h"
#include "driver/i2c_master.h"
#include "hardware_pins.h"
#include "qr.h"
#include <string.h>
static i2c_master_dev_handle_t oled;
static uint8_t frame[361];
static int last_mode = -1, last_min = -2, last_light = -1;
static int64_t next_clock_check;
static const uint8_t digits[10][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7},
    {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1},
    {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}};
static const uint8_t icons[][8] = {
    [PLAYING] = {0, 32, 48, 56, 60, 56, 48, 32},
    [BACKUP] = {0, 120, 68, 68, 120, 68, 68, 120},
    [DOWNLOAD] = {16, 16, 16, 84, 56, 16, 0, 124},
    [CHECK] = {56, 68, 2, 14, 0, 64, 68, 56},
    [SETUP] = {0, 60, 66, 0, 60, 0, 16, 0},
    [ERROR_STATE] = {24, 24, 24, 24, 16, 0, 24, 24},
    [UPDATED] = {0, 0, 2, 4, 72, 48, 0, 0}};
static void dot(int x, int y) { frame[1 + x + 72 * (y / 8)] |= 1 << (y % 8); }
static bool cmd(const uint8_t *p, size_t n) {
  uint8_t msg[32] = {0};
  memcpy(msg + 1, p, n);
  return i2c_master_transmit(oled, msg, n + 1, 25) == ESP_OK;
}
void display_init(void) {
  i2c_master_bus_handle_t bus;
  i2c_master_bus_config_t b = {.i2c_port = 0,
                               .sda_io_num = OLED_SDA,
                               .scl_io_num = OLED_SCL,
                               .clk_source = I2C_CLK_SRC_DEFAULT,
                               .glitch_ignore_cnt = 7,
                               .flags.enable_internal_pullup = true};
  i2c_device_config_t d = {.dev_addr_length = I2C_ADDR_BIT_LEN_7,
                           .device_address = OLED_ADDR,
                           .scl_speed_hz = 400000};
  if (i2c_new_master_bus(&b, &bus) != ESP_OK ||
      i2c_master_bus_add_device(bus, &d, &oled) != ESP_OK)
    return;
  uint8_t seq[] = {0xae, 0xd5, 0x80, 0xa8, 39,   0xd3, OLED_Y_OFFSET, 0x40,
                   0x8d, 0x14, 0x20, 0,    0xa1, 0xc8, 0xda,          0x12,
                   0xd9, 0xf1, 0xdb, 0x40, 0xa4, 0xa6, 0xaf};
  if (!cmd(seq, sizeof(seq)))
    oled = NULL;
}
void draw(bool force) {
  if (!oled)
    return;
  int64_t now_ms = ms();
  if (!force && mode == last_mode && now_ms < next_clock_check &&
      cfg.light == last_light)
    return;
  next_clock_check = now_ms + 1000;
  time_t now = time(NULL);
  int minute = now > 1609459200 ? now / 60 : -1;
  int state = mode;
  if (!force && state == last_mode && minute == last_min &&
      cfg.light == last_light)
    return;
  last_min = minute;
  last_mode = state;
  if (last_light != cfg.light) {
    uint8_t c[] = {0x81, cfg.light};
    cmd(c, 2);
    last_light = cfg.light;
  }
  memset(frame, 0, sizeof(frame));
  frame[0] = 0x40;
  if (state == QR) {
    for (int y = 0; y < 29; y++)
      for (int x = 0; x < 29; x++) {
        bool dark = x >= 4 && x < 25 && y >= 4 && y < 25 &&
                    (qr_rows[y - 4] & (1u << (x - 4)));
        if (!dark)
          dot(21 + x, 5 + y);
      }
  } else {
    struct tm t;
    localtime_r(&now, &t);
    int val[] = {t.tm_hour / 10, t.tm_hour % 10, t.tm_min / 10, t.tm_min % 10};
    int xs[] = {2, 18, 39, 55};
    for (int d = 0; d < 4; d++)
      for (int r = 0; r < 5; r++)
        for (int c = 0; c < 3; c++) {
          int bits = minute == -1 ? (r == 2 ? 7 : 0) : digits[val[d]][r];
          if (bits & (4 >> c))
            for (int j = 0; j < 4; j++)
              for (int i = 0; i < 4; i++)
                dot(xs[d] + c * 4 + i, 5 + r * 4 + j);
        }
    for (int j = 0; j < 3; j++)
      for (int i = 0; i < 3; i++) {
        dot(33 + i, 10 + j);
        dot(33 + i, 18 + j);
      }
    if (state >= 0 && state < sizeof(icons) / 8)
      for (int j = 0; j < 8; j++)
        for (int i = 0; i < 8; i++)
          if (icons[state][j] & (128 >> i))
            dot(32 + i, 30 + j);
  }
  uint8_t addr[] = {0x21, OLED_X_OFFSET, OLED_X_OFFSET + 71, 0x22, 0, 4};
  if (!cmd(addr, sizeof(addr)) ||
      i2c_master_transmit(oled, frame, sizeof(frame), 25) != ESP_OK)
    oled = NULL;
}
