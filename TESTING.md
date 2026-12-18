# Testing — Cutty Sark Firmware

This document describes the test plan, evidence, and known limitations for the
Cutty Sark BBC Shipping Forecast Player firmware.

## Test Environment

- **Target**: ESP32-C3 SuperMini (160 MHz RISC-V, ~400 KB SRAM, 4 MB flash)
- **IDE**: ESP-IDF v5.4.2
- **Display**: 0.42" 72×40 OLED (SSD1306, I2C 0x3C, 28-column offset)
- **Storage**: SPI microSD, 4 GB FAT32
- **Audio**: MAX98357A I²S amplifier + 4-ohm 3W speaker
- **Audio format**: HE-AAC (AAC-Plus), 48 kHz stereo, ~96 kbps, 11–14 min

## Acceptance Tests

### 1. Offline full-length playback with no Wi-Fi

**Status**: Requires on-hardware testing.

**Procedure**:
1. Flash firmware with `CONFIG_CUTTY_BENCH=y` (offline bench mode)
2. Copy a complete BBC HE-AAC episode to `/audio/current.m4a` on SD
3. Power on device (no Wi-Fi credentials configured)
4. Press button briefly (<1.5s)
5. Verify audio plays continuously without gaps

**Expected**: Continuous HE-AAC playback from SD, no Wi-Fi activity.

### 2. Continuous HE-AAC playback with no audible gaps, underruns or watchdog resets

**Status**: Requires on-hardware testing with real BBC recordings.

**Procedure**:
1. Play a full-length (11–14 min) BBC HE-AAC episode
2. Monitor serial console for decoder errors, I2S write timeouts, watchdog resets
3. Listen for audible gaps or crackles

**Metrics to collect**:
- Decoder CPU time per frame
- SD read latency (max)
- I2S DMA underruns (should be 0)
- Peak and minimum heap
- First PCM latency (time from button press to first audio)

### 3. Start download then press button: abort download safely and begin local playback

**Status**: Requires on-hardware testing.

**Procedure**:
1. Trigger manual update (hold button 5–8s or via web)
2. While download is in progress, press button briefly
3. Verify download aborts cleanly and playback starts

**Expected**: Download stops, partial file deleted, playback begins from current recording.

### 4. Confirm Wi-Fi and HTTP server are disabled during playback

**Status**: Requires on-hardware testing.

**Procedure**:
1. Start playback
2. From another device on the same network, attempt to connect to the web interface
3. Verify connection is refused

**Expected**: Wi-Fi driver stopped, HTTP server stopped, mDNS stopped during playback.

### 5. Stop promptly on physical button press; restore services afterward

**Status**: Requires on-hardware testing.

**Procedure**:
1. Start playback
2. Press button (any duration — debounced press stops immediately)
3. Verify audio stops within ~100ms
4. Verify Wi-Fi reconnects and web server restarts

**Expected**: Immediate stop, services restored within a few seconds.

### 6. Corrupt current file triggers automatic backup playback

**Status**: Requires on-hardware testing.

**Procedure**:
1. Ensure both `/audio/current.m4a` and `/audio/backup.m4a` exist and are valid
2. Corrupt `current.m4a` (truncate or overwrite with garbage)
3. Press button to play
4. Verify decoder fails on current, then automatically plays backup
5. Verify OLED shows "B" icon during backup playback

**Expected**: Automatic fallback to backup, no retry loop.

### 7. Truncated download preserves current and backup

**Status**: Requires on-hardware testing.

**Procedure**:
1. Trigger download
2. Power off device mid-download (or simulate network failure)
3. Power on and verify current and backup recordings are intact
4. Verify startup recovery cleans up partial `incoming.m4a`

**Expected**: Current and backup preserved, partial download cleaned up.

### 8. Power failure during download/promotion recovers safely

**Status**: Requires on-hardware testing.

**Procedure**:
1. Trigger download and promotion
2. Cut power at various points during the promotion transaction
3. Power on and verify catalog recovery
4. Verify the device boots to a consistent state

**Expected**: Catalog CRC check detects inconsistency, recovers from backup index.

### 9. Clock shows correct Europe/Vienna time and DST

**Status**: Requires on-hardware testing with NTP.

**Procedure**:
1. Connect to Wi-Fi
2. Wait for NTP sync (pool.ntp.org)
3. Verify OLED clock shows correct CET/CEST time
4. Verify DST transitions are handled correctly

**Expected**: Correct time display, --:-- until first sync.

### 10. QR display can be scanned with a suitable phone

**Status**: Requires on-hardware testing.

**Procedure**:
1. Hold button 1.5–5s to show QR
2. Scan with phone camera
3. Verify QR contains `http://cs.local` or device IP
4. Verify QR screen times out after 30s

**Expected**: Scannable QR code, correct URL.

### 11. Web controls, settings, diagnostics and PNG map work

**Status**: Requires on-hardware testing.

**Procedure**:
1. Connect to device web interface (http://cs.local or IP)
2. Test Player page: Play/Stop, Manual Update, Play Backup
3. Test Settings page: change RSS URL, Wi-Fi, brightness, timezone
4. Test Diagnostics page: view system stats, download logs
5. Test Shipping Areas page: view PNG map

**Expected**: All pages functional, settings persist across reboot.

### 12. Browser reconnects after playback-triggered disconnection

**Status**: Requires on-hardware testing.

**Procedure**:
1. Open web interface in browser
2. Click Play button
3. Browser should disconnect (Wi-Fi disabled during playback)
4. After playback ends, browser should automatically reconnect

**Expected**: Browser shows reconnection notice, page reloads after playback.

### 13. Wi-Fi provisioning succeeds from unconfigured state

**Status**: Requires on-hardware testing.

**Procedure**:
1. Erase NVS (no Wi-Fi credentials)
2. Power on device
3. Verify setup AP `CuttySark-Setup-XXXX` appears
4. Connect to AP, enter Wi-Fi credentials via captive portal
5. Verify device connects to home Wi-Fi and disables setup AP

**Expected**: Provisioning works, credentials saved to NVS.

### 14. Repeated update/play cycles show no progressive memory leak

**Status**: Requires on-hardware testing.

**Procedure**:
1. Run 20+ update/play cycles
2. Monitor free heap before and after each cycle
3. Verify no progressive decrease in free heap

**Expected**: Heap returns to baseline after each cycle, no leak.

### 15. SD missing/failure handled without uncontrolled reset

**Status**: Requires on-hardware testing.

**Procedure**:
1. Boot device without SD card inserted
2. Verify device boots to error state (OLED shows ! icon)
3. Insert SD card and reboot
4. Verify SD mounts and device operates normally
5. Remove SD card during operation
6. Verify graceful error handling, no reset loop

**Expected**: Graceful degradation, no uncontrolled reboots.

## Known Limitations

1. **HE-AAC decoding**: Requires `esp_audio_codec` >= 2.6.0 with SBR support.
   The decoder integrates `esp_audio_simple_dec` with M4A type and
   `aac_plus_enable=true`. Full-length playback must be benchmarked on actual
   ESP32-C3 hardware.

2. **Pin assignments**: All GPIO assignments are provisional. Verify against
   the actual ESP32-C3 SuperMini board and PCB revision before soldering.
   GPIO2, GPIO8, GPIO9 are strapping-sensitive.

3. **OLED offset**: The 28-pixel horizontal offset for 72x40 OLED modules
   is commonly needed but may vary by board revision.

4. **Web assets**: The `shipping-areas.png` file must be provided by the user
   (BBC shipping areas map). A placeholder is included.

5. **TLS certificates**: Uses ESP-IDF's certificate bundle (`esp_crt_bundle_attach`).
   Ensure the bundle is properly configured in `sdkconfig`.

6. **Admin key**: Generated randomly on first boot and printed to USB console.
   Store this key securely — it's required for all state-changing web endpoints.

## Build Configurations

### Normal build (with Wi-Fi)

```
idf.py set-target esp32c3
idf.py build
```

### Offline bench build (never starts Wi-Fi)

1. Open `idf.py menuconfig`
2. Navigate to **Cutty Sark → Offline bench build (never start Wi-Fi)**
3. Enable it and save
4. Build and flash

This is useful for testing the audio pipeline without network complications.

## CI Build

The repository includes a GitHub Actions workflow (`.github/workflows/build.yml`)
that builds the firmware on push. The workflow uses Espressif's pinned Docker
image with ESP-IDF v5.4.2.
