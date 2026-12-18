#pragma once

/*
 * hardware_pins.h — Centralised GPIO pin mapping for Cutty Sark
 *
 * WARNING: All pins are PROVISIONAL. Verify exact board pinout, PCB revision,
 * strapped inputs and OLED glass orientation before soldering.
 * GPIO2, GPIO8 and GPIO9 are strapping-sensitive on ESP32-C3.
 * GPIO9 held low on reset selects download mode — keep the play button
 * released when powering on normally.
 */

/* ---- OLED (SSD1306-compatible, I2C 0x3C, 72x40) ---- */
#define OLED_SDA            5
#define OLED_SCL            6
#define OLED_ADDR           0x3C
#define OLED_X_OFFSET       28
#define OLED_Y_OFFSET       0
#define OLED_WIDTH          72
#define OLED_HEIGHT         40

/* ---- microSD (SPI) ---- */
#define SD_CLK              4
#define SD_MOSI             7
#define SD_MISO             3
#define SD_CS               10

/* ---- MAX98357A I2S amplifier ---- */
#define AMP_BCLK            0
#define AMP_LRCLK           1
#define AMP_DIN             2
#define I2S_PORT            0

/* ---- Play button (active low, to ground) ---- */
#define PLAY_KEY            9
#define BUTTON_ACTIVE_LOW   1

/* ---- I2C port for OLED ---- */
#define I2C_PORT_NUM        0

/* Backward-compatible aliases */
#define PIN_OLED_SDA        OLED_SDA
#define PIN_OLED_SCL        OLED_SCL
#define OLED_I2C_ADDR       OLED_ADDR
#define PIN_SD_CLK          SD_CLK
#define PIN_SD_MOSI         SD_MOSI
#define PIN_SD_MISO         SD_MISO
#define PIN_SD_CS           SD_CS
#define PIN_I2S_BCLK        AMP_BCLK
#define PIN_I2S_LRC         AMP_LRCLK
#define PIN_I2S_DIN         AMP_DIN
#define PIN_BUTTON          PLAY_KEY
