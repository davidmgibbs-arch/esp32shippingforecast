# Cutty Sark · Shipping Forecast receiver

ESP-IDF source for the ESP32-C3 SuperMini, 72 × 40 OLED, SPI microSD and MAX98357A. A short press plays the latest local recording. During playback the firmware stops its HTTP server and SNTP, releases mDNS, stops and deinitialises the Wi-Fi driver, then opens the audio pipeline. The physical button remains available to stop playback.

**Build and bench status (27 November 2026).** The ESP32-C3 target compiles and links with ESP-IDF 5.4.2. Host tests pass for storage recovery, RSS/MP4 parsing, web control logic and the compiled QR bitmap. Prebuilt firmware and exact build configurations are in **firmware/**. Full-length BBC HE-AAC playback, amplifier output and the physical pinout still require testing on the actual board. Start with the offline bench firmware before assembling the plinth. See **TESTING.md** for the evidence and limitations.

## 1 · Verify the hardware

These are proposed connections from the specification. Check the silkscreen, schematic, converter voltages and board revision first. Boot behaviour on C3 is affected by GPIO2, 8 and 9. GPIO9 held low on reset selects download mode. Leave the play button released when powering on normally. Verify that the amplifier input circuitry and external SD adapter do not change the boot strap levels. Use a common ground and 3.3 V logic at the ESP32 pins.

| Source | Destination | Check on the actual module |
|---|---|---|
| GPIO5 / GPIO6 | OLED SDA / SCL | Integrated glass, controller type, I²C pull-ups, address 0x3C |
| GPIO4 / GPIO7 | SD CLK / MOSI (DI) | SPI adapter with C3-compatible signal levels |
| GPIO3 / GPIO10 | SD MISO (DO) / CS | 4 GB card, FAT32, initially 10 MHz SPI |
| GPIO0 / GPIO1 / GPIO2 | MAX98357A BCLK / LRC / DIN | GPIO2 strap and module SD/EN configuration |
| GPIO9 | Normally open momentary button to ground | Internal pull-up, board BOOT button may share it |
| USB 5 V and ground | Board USB-C and amplifier supply per module documentation | Confirm power rail capacity and each breakout's permitted supply |
| Amplifier SPK+ / SPK− | Opposite terminals of the 4 Ω speaker | Differential output. Keep both speaker terminals isolated from ground |

Edit **main/hardware_pins.h** before flashing if anything differs. The OLED driver assumes SSD1306 horizontal addressing, 28-column offset, 0-line vertical offset and 40 active rows. A dark OLED leaves the local player available. The firmware never formats a card.

## 2 · Prepare the card on Windows

Unzip this project into a short local path, for example C:\CuttySark. Identify the SD drive by capacity and label. From PowerShell in the project directory run the following with the correct drive letter.

~~~powershell
.\tools\install_sd.ps1 -CardRoot 'E:\'
~~~

The installer copies the self-contained web interface, including a 1500 × 1460 schematic sea-area locator. For a detailed historical boundary map, add **-DetailedMap** to download Emoscopes' map on the PC. For your own PNG, supply **-MapPath 'C:\Maps\shipping-areas.png'**. Installation preserves audio and log files. Alternatively copy the contents of **sd/** onto the card, and create **audio/**. Keep the attribution file with an installed detailed map.

For the first bench session copy an unmodified, complete BBC HE-AAC episode to **E:\audio\current.m4a**; place a second known-good episode in **backup.m4a**. These seed names apply before the first successful update. Safely eject the card. The firmware also supports an empty card and downloads the first recording after Wi-Fi setup and clock sync.

To identify a real test fixture on a PC with Python 3.11+ and ffprobe:

~~~powershell
python .\tools\inspect_episode.py 'E:\audio\current.m4a'
~~~

Save its JSON output with the bench results. It reports the hash, audio profile, channels, sample rate, duration and top-level box order. A short AAC-LC sample is useful for parser checks only. Recordings are not included in this archive.

## 3 · Build and flash on Windows

1. Install Espressif's Windows ESP-IDF tools and **ESP-IDF v5.4.2**, including the RISC-V toolchain. Open the **ESP-IDF PowerShell** environment for that version.
2. Change to the directory containing the top-level CMakeLists.txt. Connect the C3 directly using a USB data cable. Find its port in Device Manager.
3. Run the commands below. The first build needs Internet access for managed components. Check that the application fits the partition. The project selects a large single application partition for a 4 MB board.
4. For the first test, in menuconfig enable **Cutty Sark → Offline bench build (never start Wi-Fi)**. Save. To build the everyday firmware, uncheck this option, build and flash again. Flashing the app preserves NVS unless you explicitly erase flash.

~~~powershell
idf.py --version
idf.py set-target esp32c3
idf.py menuconfig
idf.py build
idf.py size
idf.py -p COM7 flash monitor
~~~

Replace COM7 with the actual port. Exit the monitor with Ctrl+]. The default console uses the C3 USB Serial/JTAG interface. If your board uses a USB–UART bridge instead, select its UART console in menuconfig. For a stuck bootloader, release GPIO9 and reset. The included GitHub Actions workflow runs an equivalent target build in Espressif's pinned image if you place the project at the root of your own repository. The included binaries were built locally; the hosted workflow has not been run.

### Prebuilt firmware

After confirming the hardware, use **firmware/README.md** to flash the supplied offline bench or normal images from the ESP-IDF PowerShell environment. The source and prebuilt images use identical pinned dependencies in **dependencies.lock**. These images target a 4 MB ESP32-C3 with native USB Serial/JTAG and the proposed GPIO mapping above.

## 4 · First playback and commissioning

In the offline build, press and release the button and listen to the entire episode. Check both speaker output and the serial summary. Stop manually on a second run. Leave the normal build and Wi-Fi provisioning until those work. See **TESTING.md** for a run sheet and acceptance criteria.

On the normal build, read the 32-character local access key from the private USB console. It is generated on first boot, persists in NVS, and is excluded from SD logs. Join **CuttySark-Setup-XXXX** using that key as the WPA2 password. Open **http://192.168.4.1/**. Under Settings enter the home SSID and password; use the same device key when prompted. The local page can provision Wi-Fi even if the SD web assets are missing. Setup expires after ten minutes. If the home password was mistyped, hold the button for eight seconds and release to reopen setup.

Reconnect your phone to the home network and open **http://cs.local/**. If multicast name resolution is unavailable, use the IP printed in the USB console or listed by the router. The fixed hostname keeps the OLED QR valid. The QR quiet zone and symbol occupy 29 × 29 physical pixels. Time defaults to Europe/Vienna with DST. A cold device displays --:-- until SNTP supplies time. The clock continues advancing while Wi-Fi is off.

| Gesture, measured at release while idle | Action |
|---|---|
| Under 1.5 s | Play current, then try backup once if current fails |
| 1.5 s to under 5 s | Show QR for 30 seconds |
| 5 s to under 8 s | Manually check, including retry of the last rejected episode |
| 8 s or more | Start protected setup AP |
| Debounced press during playback | Stop immediately on press; releasing a held button triggers no further action |

Web Play and Play Backup acknowledge the request before Wi-Fi teardown. While disconnected the browser polls for the device. A physical press is necessary to stop an active recording early. The current implementation supports one device named cs per multicast domain. Credentials are sent over local HTTP on the selected network. Use a trusted private WLAN and do not forward the device's HTTP port.

## 5 · Recording integrity and recovery

The default feed is https://feeds.bbcsoundsrss.media/ShippingForecast.rss. An incremental Expat parser compares dated enclosures and GUIDs. It decodes XML entities and handles a misleading audio/mpeg enclosure type. Only HTTPS URLs and redirects are followed. Absolute URLs and root-relative redirect targets are supported. A redirect, parse, DNS or certificate failure keeps the active pair available. Limits are 512 KiB per feed, 64 MiB per episode, 32 XML nesting levels and a 16 KiB unfinished-token budget. Enclosures need a valid RSS publication date in GMT/UTC or numeric offset. A stable short URL can stand in for a missing GUID.

The controller checks HTTP status, announced length when supplied, remaining card space, on-disk MP4 box extents, a sound track with an mp4a entry, moov-before-mdat order and initial decoded PCM. EOF-delimited transfers are accepted only if the file passes structural checks. Open-ended MP4 boxes and fragmented/late-moov media are outside this release's supported subset. The complete file stays on SD; no recording is streamed over the network. Transient errors back off from 30 s to 30 min; normal checks default to every three hours. A structurally invalid episode ID is remembered in NVS. A manual check retries it.

**Three fixed audio slots and two checksummed indices.** Download into incoming.m4a, flush, sync, close and probe. Rename it into the unused slot. Write, sync and read back the alternate index. Only the higher valid generation becomes active. The old index survives a torn publication. Slots named current.m4a, backup.m4a and third.m4a rotate roles; consult the web page for the current logical episode. During download the unused slot can be removed, but the current pair are untouched. After an interrupted download the next attempt replaces incoming.m4a. Seed files can be adopted on first boot. Never manually replace slot files while retaining an index.

Initial decoding validates only the beginning; the playback path also catches runtime decoder/I²S errors, size mismatches and significantly short decoded duration when known. It tries the backup at most once and records a failing current generation so the following promotion can preserve an older working backup. FAT32 and the card controller still require real power-cut testing. A change to the native manifest structure requires a migration or fresh seed card.

## 6 · Resource limits and diagnostics

One controller owns downloads, promotions and playback. The HTTP server only serves whitelisted paths and authenticates changes with a request header. A short physical press takes priority over queued idle work. Cancellation is cooperative between I/O operations; DNS, TLS handshake, an SD operation or server teardown can affect worst-case start latency. The HTTP I/O timeout is 2.5 s. There is no hard end-to-end latency guarantee.

Playback uses a 4 KiB input window, 16 KiB decoded block, short mono-mix blocks and eight 256-frame stereo I²S DMA descriptors. Arithmetic averages the two channels in 32 bits and places the result on both output slots so either amplifier channel selection carries the full programme. The vendor decoder has additional internal allocations. SD logs are deferred during playback and rotate at approximately 64 KiB per file. The RAM queue holds 24 entries and counts overflow. The clock redraws only on minute/state/brightness changes.

The diagnostic page includes heap and low-water mark, storage, available recordings, network, last update/check, decode time, maximum SD read time, peak decoded block, first PCM latency, I²S timeouts, and software estimates of queued and starved frames. The estimates use DMA completion callbacks. They cannot certify audible continuity. The device serialises a playback summary after restoring access to logs. Compare the delivered audio duration with frame count / sample rate. Record heap at the same idle point for repeated-cycle tests.

### Reference material

- Espressif codec v2.6.2 and supported formats: https://components.espressif.com/components/espressif/esp_audio_codec/versions/2.6.2
- Vendor decoder example: https://github.com/espressif/esp-adf-libs/blob/master/esp_audio_codec/test_apps/audio_codec_test/main/simple_decoder_test.c
- ESP-IDF v5.4.2 C3 guide: https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32c3/
- C3 boot straps: https://docs.espressif.com/projects/esptool/en/latest/esp32c3/advanced-topics/boot-mode-selection.html
- Optional detailed map and licence: see **sd/www/map-credit.txt**.
