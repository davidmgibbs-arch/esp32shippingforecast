#pragma once

/*
 * hardware_pins.h — Centralised GPIO pin mapping for Cutty Sark
 *
 * WARNING: All pins are PROVISIONAL. Verify exact board pinout before soldering.
 * GPIO2 and GPIO9 are strapping-sensitive on ESP32-C3; the BOOT button may use GPIO9.
 */

/* ---- OLED (SSD1306-compatible, I2C 0x3C) ---- */
#define PIN_OLED_SDA        5
#define PIN_OLED_SCL        6
#define OLED_I2C_ADDR       0x3C
#define OLED_WIDTH          72
#define OLED_HEIGHT         40
#define OLED_PAGE_COUNT     (OLED_HEIGHT / 8)
/* Horizontal offset commonly needed on 0.42" 72x40 modules */
#define OLED_OFFSET_X       28

/* ---- microSD (SPI) ---- */
#define PIN_SD_CLK          4
#define PIN_SD_MOSI         7
#define PIN_SD_MISO         3
#define PIN_SD_CS           10

/* ---- MAX98357A I2S amplifier ---- */
#define PIN_I2S_BCLK        0
#define PIN_I2S_LRC         1
#define PIN_I2S_DIN         2
#define I2S_PORT            0

/* ---- Button (active low) ---- */
#define PIN_BUTTON          9
#define BUTTON_ACTIVE_LOW   1

/* ---- I2C port for OLED ---- */
#define I2C_PORT_NUM        0
