# Verification record and commissioning sheet

## Evidence from the development host

These are results from the current source on Linux, checked on 27 November 2026. None involved a connected ESP32. Run the portable regressions using **bash tests/run_host.sh** with a C compiler, Expat and zlib development headers, FFmpeg and Node. Run **python tests/qr_check.py** separately with Pillow and system ZBar. The exact host output is in **tests/host-results-current.txt**.

| Test executed | What passed | Limits |
|---|---|---|
| Production RSS parser linked to host Expat | Same newest episode at 128 chunk sizes, timezone offsets, entity decoding, misleading MIME, malformed XML and DTD rejection | Live third-party feed, C3 TLS and free heap remain unmeasured |
| Production catalogue code, host filesystem | Manual seed, incomplete incoming file, pre-publication reset, promotion, every 0–1023 byte prefix of a torn alternate manifest, known-bad current and file-size mismatch | Uses host CRC implementation and regular files. Physical SD cache and FAT corruption are bench tests |
| Production MP4 preflight | FFmpeg-generated fast-start AAC-LC M4A accepted; duration 1023 ms. Late-moov, truncated and non-audio input rejected | Structural test only. No production codec ran on the host |
| JavaScript and UI control logic | Syntax, available/unavailable recordings, duration, authenticated play request, offline status, reconnect message and navigation | Mock DOM and transport. Android, physical Wi-Fi reconnection and timing need testing |
| OLED QR bitmap | ZBar decoded the compiled bit pattern as http://cs.local | Enlarged digital raster. Glass contrast, focus and phone scanning need testing |

The normal ESP32-C3 target compiled and linked with ESP-IDF 5.4.2, GCC 14.2.0, esp_audio_codec 2.6.2, Expat 2.8.4 and mDNS 1.8.2. Exact target size reports and the offline build result are in **tests/build-results-current.txt**. Both use the native M4A/AACPlus decoder configuration; compilation does not establish realtime HE-AAC performance on hardware.

A real browser smoke test is supplied in **tests/web_smoke.py**. Chromium could not launch because this environment denies its process socket; no browser pass is claimed. **tests/browser-results-current.txt** records the limitation. Set `CHROMIUM_EXECUTABLE` to a working Chromium binary when rerunning the test elsewhere. The mock-transport JavaScript test did pass. The QR result is in **tests/qr-results-current.txt**.

## P0 · Gating experiment on the actual board

Record the PCB photographs/revision, measured supply voltages, confirmed GPIO mapping, IDF and dependency versions, SD make and capacity, amplifier jumper configuration and firmware version. Save **idf.py build**, **idf.py size** and monitor output. Record each test file's ffprobe output and SHA-256 using **tools/inspect_episode.py**.

1. Verify boot straps and the speaker connection with power removed. Flash the offline bench build, insert the seeded FAT32 card and reset with the button released.
2. Play at least two unmodified, full-length BBC HE-AAC recordings. Prefer one with embedded artwork. Listen from the first word through the final word. Measure press-release to first audible sound. Note gaps, distortion, premature ending, restarts and unexpected repeat.
3. Record sample rate, channels, frame count, accumulated decoder microseconds, maximum read time, first PCM latency, queue/starvation indicators, write timeouts and heap low-water mark. Compare frames/sample rate with the reference duration. Decoder throughput alone does not establish continuity.
4. Press stop during a later run. Try a tap and a long hold. Measure press to silence. Neither release should reopen QR, initiate update or provision Wi-Fi.
5. Repeat the tests using the ordinary firmware after configuring Wi-Fi. Verify the radio and server are shut down before the first transmitted sample. Measure both idle and downloading start latency.
6. If audio fails, retain serial summaries and the exact file hash. Compare the same file and hardware with OLED disconnected, then with a second known-good card, one change per run. Only propose hardware or format changes after identifying the limiting stage.

| Run | File hash / duration | Rate / frames | First audible / stop latency | Decoder µs / max SD µs | Starvation estimate / write timeouts | Minimum heap / audible result |
|---|---|---|---|---|---|---|
| Offline episode A | | | | | | |
| Offline episode B | | | | | | |
| Normal firmware | | | | | | |
| During download | | | | | | |

## Device acceptance matrix

All rows below are pending hardware verification.

| # | Exercise | Pass criterion |
|---|---|---|
| 1–2 | Full-length, offline HE-AAC in the P0 experiment | Correct speed, complete ending, no audible gaps, underruns or watchdog resets |
| 3 | Interrupt RSS, TLS connection, actual download and validation at different points | Old current starts, staging closes, update is deferred; capture worst start latency |
| 4 | Probe HTTP, association/AP and radio state while playing | HTTP and Wi-Fi are stopped throughout; SD writes and update requests wait |
| 5 | Tap during play; repeat with an 8+ second hold | Prompt silence, single stop, no gesture on release; clock, mDNS and HTTP return |
| 6 | Damage current header, later AAC frame or file length; repeat with both files damaged | One fallback attempt, B icon, no loop or reset; both bad gives error |
| 7 | Wrong Content-Length, abrupt EOF, corrupt box, low disk space, duplicate GUID, chunked valid transfer | Reject incomplete/corrupt input, publish valid input only, retain current and backup, manual retry available |
| 8 | On a sacrificial card, cut power during download, after incoming sync, before/after slot rename and during alternate-manifest write | Recover previous or next validated generation and a playable previous recording; no autoplay |
| 9 | Cold start without NTP, connect, then play across a minute; check Vienna winter/summer and DST transitions | --:-- until sync, correct 24-hour time and transitions; no NTP during playback |
| 10 | Phone scan OLED in normal room light | Correct cs.local URL, quiet zone visible, QR disappears after 30 s |
| 11 | Android and desktop UI, map, access protection and persisted settings | PNG loads and zooms; current/backup accurate; wrong key fails; saved settings survive reboot |
| 12 | Browser Play, leave page open, complete or physically stop | Acknowledgement before disconnect; automatic return after the player rejoins WLAN |
| 13 | Fresh NVS, wrong password, AP timeout, long-press recovery | Protected AP, valid credentials connect to LAN, setup AP shuts down, access recoverable |
| 14 | Repeat 50 play/stop/update cycles and 24-hour idle/active run | Stable idle free heap, no progressive leak, no stuck sockets, watchdog reset or lost backup |
| 15 | Boot without card, with invalid FAT, and with a failing card | No formatting, reboot loop or fabricated recording. Reinsert a good card and reboot to remount |

Also check that root-relative and absolute HTTPS redirects work, downgrade redirects fail, setup and settings are unavailable during playback, and both log generations can be downloaded after rotation. Verify GPIO9 does not interfere with normal boot and that the real OLED covers all 72 × 40 pixels without wrapping.
