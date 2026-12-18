# Cutty Sark — BBC Shipping Forecast Player

ESP-IDF firmware for a mains-powered BBC Shipping Forecast player housed in a
3D-printed plinth beneath a decorative Cutty Sark model.

## Overview

The device downloads the latest BBC Shipping Forecast from an RSS feed, stores
it on a microSD card, and plays it through a speaker on a physical button press.
It also has a tiny OLED clock and a local web interface.

**Absolute priority: uninterrupted local audio playback.** During playback,
Wi-Fi and all nonessential tasks are disabled.

## Hardware

| Component | Details |
|-----------|---------|
| MCU | ESP32-C3 SuperMini (160 MHz RISC-V, ~400 KB SRAM, 4 MB flash) |
| Display | 0.42" 72×40 monochrome OLED (SSD1306, I2C 0x3C) |
| Storage | SPI microSD adapter, 4 GB FAT32 card |
| Audio | MAX98357A I²S amplifier + 4-ohm 3W speaker |
| Input | One momentary button (active low) |
| Power | USB-C 5V permanent |

### Pin mapping (PROVISIONAL — verify before soldering)

| Device | Signal | GPIO |
|--------|--------|------|
| OLED | SDA / SCL | 5 / 6 |
| microSD | CLK / MOSI / MISO / CS | 4 / 7 / 3 / 10 |
| MAX98357A | BCLK / LRC / DIN | 0 / 1 / 2 |
| Button | Active low | 9 |

⚠️ **Warning:** All pins are provisional. GPIO2 and GPIO9 are strapping-sensitive;
the BOOT button may use GPIO9. Verify exact board pinout before soldering.
Pin assignments are centralised in `main/hardware_pins.h`.

## Building

### Prerequisites

- ESP-IDF v5.1 or later
- Python 3.8+

### Build steps (Windows / Linux / macOS)

```bash
# Clone this repository
git clone https://github.com/davidmgibbs-arch/esp32shippingforecast.git
cd esp32shippingforecast

# Set up ESP-IDF (one time)
# Windows (PowerShell):
#   cd $env:IDF_PATH\..\..  # or your ESP-IDF install path
#   .\export.bat
# Linux/macOS:
#   . $IDF_PATH/export.sh

# Install dependencies
idf.py reconfigure

# Build
idf.py build

# Flash (connect ESP32-C3 via USB-C)
idf.py -p COM3 flash monitor    # Windows
# idf.py -p /dev/ttyUSB0 flash monitor  # Linux
```

### SD card setup

1. Format a 4 GB card as FAT32
2. Create the directory structure:
   ```
   /audio/
   /www/
     index.html
     style.css
     app.js
     shipping-areas.png
   /logs/
   ```
3. Copy web assets from `web/` to `/www/`
4. Insert card into the SPI microSD adapter

## Usage

### Button gestures (idle)

| Gesture | Action |
|---------|--------|
| Short press (<1.5s) | Play current recording |
| Hold 1.5–5s | Show QR code for 30s |
| Hold 5–8s | Manual RSS check/download |
| Hold 8+s | Wi-Fi configuration mode |

During playback, any press stops immediately.

### Web interface

Navigate to `http://cuttysark.local` (or the device IP) from a browser on the
same network. Pages:

- **Player** — Play/Stop, Manual Update, Play Backup
- **Shipping Areas** — View the BBC shipping areas map
- **Settings** — RSS URL, Wi-Fi credentials, OLED brightness, timezone
- **Diagnostics** — System stats, logs download/clear

## Project structure

```
├── CMakeLists.txt          # Project build file
├── sdkconfig.defaults      # Default ESP-IDF configuration
├── idf_component.yml       # Component dependencies
├── main/                   # Firmware source
│   ├── main.c              # Entry point
│   ├── hardware_pins.h     # Centralised pin mapping
│   ├── app_config.*        # NVS configuration
│   ├── app_state.*         # Finite state machine
│   ├── button.*            # Button gesture detection
│   ├── oled.*              # OLED display driver
│   ├── oled_icons.*        # 8x8 icon bitmaps
│   ├── qr_display.*        # QR code generation/display
│   ├── audio_player.*      # Playback controller
│   ├── audio_decoder.*     # HE-AAC/M4A decoder interface
│   ├── audio_output.*      # I2S output driver
│   ├── sd_storage.*        # microSD/FATFS management
│   ├── recording_manager.* # Recording lifecycle + transactions
│   ├── rss_client.*        # RSS feed parsing + downloads
│   ├── download_manager.*  # Download pipeline
│   ├── wifi_manager.*      # Wi-Fi + provisioning AP + mDNS
│   ├── time_manager.*      # SNTP + timezone
│   ├── web_server.*        # HTTP server
│   ├── diagnostics.*       # System diagnostics
│   └── event_log.*         # Rotating log files
├── web/                    # Web interface assets
│   ├── index.html
│   ├── style.css
│   └── app.js
├── tools/                  # Developer tools
│   ├── generate_icons.py   # OLED icon generator
│   └── generate_qr.py      # QR bitmap generator
└── README.md
```

## Implementation status

### P0 — Audio playback proof (highest priority)
- [x] I2S output driver (MAX98357A)
- [x] Audio player task with exclusive mode
- [ ] HE-AAC decoder integration (requires esp_audio_codec + SBR)
- [ ] Benchmark on actual ESP32-C3 hardware

### P1 — Local player
- [x] Button gesture detection
- [x] OLED clock and icons
- [x] State machine
- [x] Watchdog configuration

### P2 — RSS and downloads
- [x] RSS client (fetch + parse)
- [x] Download manager (retry/backoff)
- [x] Recording manager (transactional promotion)
- [x] Power-loss recovery

### P3 — Network services
- [x] Wi-Fi manager + provisioning AP
- [x] SNTP time sync
- [x] mDNS
- [x] Web server

### P4 — Polish
- [x] Web interface (HTML/CSS/JS)
- [x] QR display
- [ ] Shipping areas PNG (user-provided)
- [ ] OLED icon bitmaps (generated)

### P5 — Diagnostics
- [x] Diagnostics module
- [x] Event log rotation
- [ ] On-hardware testing

## Known limitations / unverified items

1. **HE-AAC decoding**: The decoder interface is defined but actual HE-AAC
   decoding requires integration with Espressif's `esp_audio_codec` component
   with SBR (Spectral Band Replication) support. This must be benchmarked on
   actual ESP32-C3 hardware with real BBC recordings.

2. **Pin assignments**: All GPIO assignments are provisional. Verify against
   the actual ESP32-C3 SuperMini board before soldering.

3. **OLED offset**: The 28-pixel horizontal offset for 72x40 OLED modules
   is commonly needed but may vary by board revision.

4. **Web assets**: The `shipping-areas.png` file must be provided by the user
   (BBC shipping areas map).

5. **TLS certificates**: Uses ESP-IDF's certificate bundle. Ensure the bundle
   is properly configured in `sdkconfig`.

## Security notes

- No credentials are hardcoded in source
- TLS certificate validation is enabled (not bypassed)
- Web interface is local-only (not exposed to internet)
- State-changing endpoints should be protected with authentication

## License

See repository license.

## References

- [ESP-IDF Documentation](https://docs.espressif.com/projects/esp-idf/)
- [esp_audio_codec](https://components.espressif.com/components/espressif/esp_audio_codec)
- [ESP32-C3 Technical Reference](https://www.espressif.com/sites/default/files/documentation/esp32-c3_technical_reference_en.pdf)
- [BBC Shipping Forecast RSS](https://feeds.bbcsoundsrss.media/ShippingForecast.rss)
