#include "oled.h"
#include "oled_icons.h"
#include "hardware_pins.h"
#include "esp_log.h"
#include "driver/i2c.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "oled";

/* SSD1306 commands */
#define SSD1306_DISPLAY_OFF         0xAE
#define SSD1306_DISPLAY_ON          0xAF
#define SSD1306_SET_CONTRAST        0x81
#define SSD1306_SET_SEGMENT_REMAP   0xA0
#define SSD1306_SET_COM_SCAN_DIR    0xC0
#define SSD1306_SET_DISPLAY_OFFSET  0xD3
#define SSD1306_SET_COM_PINS        0xDA
#define SSD1306_SET_CLOCK_DIV       0xD5
#define SSD1306_SET_PRECHARGE       0xD9
#define SSD1306_SET_VCOMH           0xDB
#define SSD1306_SET_CHARGE_PUMP     0x8D
#define SSD1306_SET_MEMORY_MODE     0x20
#define SSD1306_SET_COLUMN_ADDR     0x21
#define SSD1306_SET_PAGE_ADDR       0x22

/* Framebuffer: 72x40 pixels = 72/8 * 40/8 pages... actually 72 wide, 40 tall.
 * SSD1306 page = 8 rows. 40 rows = 5 pages. 72 columns = 72 bytes per page.
 * But with 28px horizontal offset, effective width is 72-28=44 visible? 
 * Common config: 72x40 with offset 28 means columns 28..71 are visible (44 px).
 * We'll use a 72-byte-wide framebuffer and rely on offset. */
#define FB_WIDTH_BYTES  72
#define FB_PAGE_COUNT   5   /* 40 / 8 */

static uint8_t s_fb[FB_PAGE_COUNT][FB_WIDTH_BYTES];
static bool s_initialised = false;
static bool s_qr_active = false;
static uint8_t s_current_contrast = 0x7F;

static esp_err_t i2c_master_write(uint8_t addr, const uint8_t *data, size_t len)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write(cmd, (uint8_t *)data, len, true);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(I2C_PORT_NUM, cmd, 1000 / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(cmd);
    return err;
}

static void ssd1306_command(uint8_t cmd)
{
    uint8_t buf[2] = {0x00, cmd};  /* control byte 0x00 = command */
    i2c_master_write(OLED_I2C_ADDR, buf, 2);
}

static void ssd1306_data(const uint8_t *data, size_t len)
{
    /* Control byte 0x40 = data */
    uint8_t buf[FB_WIDTH_BYTES + 1];
    buf[0] = 0x40;
    memcpy(&buf[1], data, len);
    i2c_master_write(OLED_I2C_ADDR, buf, len + 1);
}

esp_err_t oled_init(void)
{
    /* Configure I2C */
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = PIN_OLED_SDA,
        .scl_io_num = PIN_OLED_SCL,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = 400000,
    };
    esp_err_t err = i2c_param_config(I2C_PORT_NUM, &conf);
    if (err != ESP_OK) return err;

    err = i2c_driver_install(I2C_PORT_NUM, conf.mode, 0, 0, 0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    /* SSD1306 init sequence for 72x40 */
    ssd1306_command(SSD1306_DISPLAY_OFF);
    ssd1306_command(SSD1306_SET_CLOCK_DIV); ssd1306_command(0x80);
    ssd1306_command(SSD1306_SET_MEMORY_MODE); ssd1306_command(0x00); /* horizontal addressing */
    ssd1306_command(SSD1306_SET_SEGMENT_REMAP | 0x01);
    ssd1306_command(SSD1306_SET_COM_SCAN_DIR | 0x08);
    ssd1306_command(SSD1306_SET_DISPLAY_OFFSET); ssd1306_command(0x00);
    ssd1306_command(SSD1306_SET_COM_PINS); ssd1306_command(0x02);
    ssd1306_command(SSD1306_SET_CONTRAST); ssd1306_command(s_current_contrast);
    ssd1306_command(SSD1306_SET_PRECHARGE); ssd1306_command(0xF1);
    ssd1306_command(SSD1306_SET_VCOMH); ssd1306_command(0x40);
    ssd1306_command(SSD1306_SET_CHARGE_PUMP); ssd1306_command(0x14);
    ssd1306_command(SSD1306_DISPLAY_ON);

    oled_clear();
    oled_flush();

    s_initialised = true;
    ESP_LOGI(TAG, "OLED initialised (72x40, I2C 0x%02X)", OLED_I2C_ADDR);
    return ESP_OK;
}

void oled_clear(void)
{
    memset(s_fb, 0, sizeof(s_fb));
}

void oled_flush(void)
{
    if (!s_initialised) return;

    /* Set column address: start at offset, end at 71 */
    ssd1306_command(SSD1306_SET_COLUMN_ADDR);
    ssd1306_command(OLED_OFFSET_X);
    ssd1306_command(FB_WIDTH_BYTES - 1);

    /* Set page address: 0 to 4 */
    ssd1306_command(SSD1306_SET_PAGE_ADDR);
    ssd1306_command(0);
    ssd1306_command(FB_PAGE_COUNT - 1);

    /* Write all pages */
    for (int page = 0; page < FB_PAGE_COUNT; page++) {
        ssd1306_data(s_fb[page], FB_WIDTH_BYTES);
    }
}

/* --- Tiny 3x5 digit font for clock --- */
static const uint8_t font_3x5[][3] = {
    /* 0 */ {0b111, 0b101, 0b111},  /* simplified: we'll use a larger font below */
};

/* 3x5 pixel digits, each digit is 3 columns x 5 rows.
 * Stored as 5 bytes per digit (one per row), 3 bits used. */
static const uint8_t digit_font[10][5] = {
    {0b111, 0b101, 0b101, 0b101, 0b111}, /* 0 */
    {0b010, 0b110, 0b010, 0b010, 0b111}, /* 1 */
    {0b111, 0b001, 0b111, 0b100, 0b111}, /* 2 */
    {0b111, 0b001, 0b111, 0b001, 0b111}, /* 3 */
    {0b101, 0b101, 0b111, 0b001, 0b001}, /* 4 */
    {0b111, 0b100, 0b111, 0b001, 0b111}, /* 5 */
    {0b111, 0b100, 0b111, 0b101, 0b111}, /* 6 */
    {0b111, 0b001, 0b001, 0b001, 0b001}, /* 7 */
    {0b111, 0b101, 0b111, 0b101, 0b111}, /* 8 */
    {0b111, 0b101, 0b111, 0b001, 0b111}, /* 9 */
};

static void draw_pixel(int x, int y, bool on)
{
    if (x < 0 || x >= FB_WIDTH_BYTES * 8 || y < 0 || y >= FB_PAGE_COUNT * 8) return;
    int page = y / 8;
    int bit = y % 8;
    if (on) {
        s_fb[page][x] |= (1 << bit);
    } else {
        s_fb[page][x] &= ~(1 << bit);
    }
}

static void draw_digit(int x, int y, char c)
{
    if (c < '0' || c > '9') return;
    const uint8_t *glyph = digit_font[c - '0'];
    for (int row = 0; row < 5; row++) {
        for (int col = 0; col < 3; col++) {
            if (glyph[row] & (1 << (2 - col))) {
                draw_pixel(x + col, y + row, true);
            }
        }
    }
}

static void draw_colon(int x, int y)
{
    draw_pixel(x, y + 1, true);
    draw_pixel(x, y + 3, true);
}

void oled_draw_clock(const char *hhmm)
{
    if (!s_initialised || s_qr_active) return;

    oled_clear();

    /* Clock: 5 chars (HH:MM), each digit 3px wide + 1px spacing = 4px per char
     * Total: 4*4 + 2 (colon) = 18px wide. Scale 2x for larger display: 36px wide.
     * Center horizontally: (72 - 36) / 2 = 18. But with offset 28, visible area
     * starts at x=28. Visible width = 72-28 = 44. Center in visible: 28 + (44-36)/2 = 32 */
    int scale = 2;
    int char_w = 3 * scale + scale;  /* digit width + spacing */
    int total_w = char_w * 4 + 2 * scale;  /* 4 digits + colon */
    int start_x = OLED_OFFSET_X + ((FB_WIDTH_BYTES * 8 - OLED_OFFSET_X) - total_w) / 2;
    int start_y = 12;  /* vertically centered-ish in 40px */

    for (int i = 0; i < 5; i++) {
        char c = hhmm[i];
        int x = start_x + i * char_w;
        if (c == ':') {
            draw_pixel(x + scale, start_y + scale, true);
            draw_pixel(x + scale, start_y + 3 * scale, true);
        } else {
            const uint8_t *glyph = (c >= '0' && c <= '9') ? digit_font[c - '0'] : digit_font[0];
            for (int row = 0; row < 5; row++) {
                for (int col = 0; col < 3; col++) {
                    if (glyph[row] & (1 << (2 - col))) {
                        for (int sy = 0; sy < scale; sy++) {
                            for (int sx = 0; sx < scale; sx++) {
                                draw_pixel(x + col * scale + sx, start_y + row * scale + sy, true);
                            }
                        }
                    }
                }
            }
        }
    }

    oled_flush();
}

void oled_draw_icon(oled_icon_t icon)
{
    if (!s_initialised || s_qr_active) return;

    const uint8_t *icon_data = oled_icons_get(icon);
    if (icon_data == NULL) return;

    /* Draw 8x8 icon in top-right corner of visible area */
    int icon_x = FB_WIDTH_BYTES * 8 - 10;  /* 8px icon + 2px margin */
    int icon_y = 2;

    for (int row = 0; row < 8; row++) {
        uint8_t bits = icon_data[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (1 << (7 - col))) {
                draw_pixel(icon_x + col, icon_y + row, true);
            }
        }
    }

    oled_flush();
}

void oled_set_brightness(uint8_t brightness)
{
    s_current_contrast = brightness;
    if (s_initialised) {
        ssd1306_command(SSD1306_SET_CONTRAST);
        ssd1306_command(brightness);
    }
}

void oled_show_qr(const uint8_t *bitmap, int width, int height, int quiet_zone)
{
    if (!s_initialised) return;

    s_qr_active = true;
    oled_clear();

    /* Center the QR on the 72x40 display.
     * QR is typically 21x21 + quiet zone. We need to scale/crop to fit 72x40.
     * For a 21x21 QR with 4-module quiet zone = 29x29 total.
     * We can display it at 1:1 if it fits in 40px height (29 < 40 ✓).
     * Center horizontally in visible area. */
    int total_w = width + quiet_zone * 2;
    int total_h = height + quiet_zone * 2;
    int start_x = OLED_OFFSET_X + ((FB_WIDTH_BYTES * 8 - OLED_OFFSET_X) - total_w) / 2;
    int start_y = (FB_PAGE_COUNT * 8 - total_h) / 2;

    for (int row = 0; row < height; row++) {
        for (int col = 0; col < width; col++) {
            int byte_idx = row * ((width + 7) / 8) + col / 8;
            int bit_idx = 7 - (col % 8);
            if (bitmap[byte_idx] & (1 << bit_idx)) {
                draw_pixel(start_x + quiet_zone + col, start_y + quiet_zone + row, true);
            }
        }
    }

    oled_flush();
}

void oled_hide_qr(void)
{
    s_qr_active = false;
    oled_clear();
    oled_flush();
}

bool oled_qr_active(void)
{
    return s_qr_active;
}

void oled_sleep(void)
{
    if (s_initialised) ssd1306_command(SSD1306_DISPLAY_OFF);
}

void oled_wake(void)
{
    if (s_initialised) ssd1306_command(SSD1306_DISPLAY_ON);
}
